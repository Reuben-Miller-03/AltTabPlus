#include <gtest/gtest.h>

#include <Windows.h>

#include <filesystem>
#include <string>
#include <vector>

#include "AltTabPlus.Common/CrashHandler.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Common;
using AltTabPlus::Tests::TempDirectory;

namespace
{
    std::vector<std::filesystem::path> DumpsIn(const std::filesystem::path& folder)
    {
        std::vector<std::filesystem::path> dumps;
        for (const auto& entry : std::filesystem::directory_iterator(folder))
        {
            if (entry.path().extension() == L".dmp")
            {
                dumps.push_back(entry.path());
            }
        }
        return dumps;
    }

    // Runs this test exe in --crash-child mode and returns its exit code.
    DWORD RunCrashChild(const std::filesystem::path& folder, const char* kind)
    {
        wchar_t exe[MAX_PATH * 2] = {};
        GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
        std::wstring commandLine =
            L"\"" + std::wstring(exe) + L"\" --crash-child \"" + folder.wstring() + L"\" " + ToUtf16(kind);

        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                            &startup, &process))
        {
            ADD_FAILURE() << "CreateProcess failed: " << GetLastError();
            return 0;
        }
        EXPECT_EQ(WaitForSingleObject(process.hProcess, 60'000), WAIT_OBJECT_0);
        DWORD exitCode = 0;
        GetExitCodeProcess(process.hProcess, &exitCode);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return exitCode;
    }

    int g_cleanupCalls = 0;
    void CountCleanup(void* context) noexcept
    {
        ++g_cleanupCalls;
        ++*static_cast<int*>(context);
    }

    class CrashHandlerTest : public ::testing::Test
    {
    protected:
        void SetUp() override { g_cleanupCalls = 0; }
        void TearDown() override { Crash::Uninstall(); }
        TempDirectory temp;
    };
}

TEST_F(CrashHandlerTest, DefaultDirectoryIsUnderLocalAppData)
{
    const auto folder = Crash::DefaultDirectory();
    EXPECT_EQ(folder.filename(), L"crashes");
    EXPECT_EQ(folder.parent_path().filename(), L"AltTabPlus");
}

TEST_F(CrashHandlerTest, WriteDumpCreatesAFile)
{
    Crash::Install({temp.Path()});
    const auto dump = Crash::WriteDump();
    ASSERT_FALSE(dump.empty());
    EXPECT_TRUE(std::filesystem::exists(dump));
    EXPECT_GT(std::filesystem::file_size(dump), 1024u);
    EXPECT_EQ(dump.parent_path(), temp.Path());
}

TEST_F(CrashHandlerTest, InstallPrunesOldDumps)
{
    for (int i = 0; i < 5; ++i)
    {
        std::ofstream(temp.Path() / ("old-" + std::to_string(i) + ".dmp")) << "x";
    }
    Crash::Config config;
    config.directory = temp.Path();
    config.maxDumps  = 2;
    Crash::Install(config);
    EXPECT_EQ(DumpsIn(temp.Path()).size(), 2u);
}

TEST_F(CrashHandlerTest, EmergencyCleanupsRunWithTheirContext)
{
    int first = 0, second = 0;
    const int a = Crash::AddEmergencyCleanup(&CountCleanup, &first);
    const int b = Crash::AddEmergencyCleanup(&CountCleanup, &second);
    ASSERT_GE(a, 0);
    ASSERT_GE(b, 0);
    Crash::RunEmergencyCleanup();
    EXPECT_EQ(first, 1);
    EXPECT_EQ(second, 1);

    Crash::RemoveEmergencyCleanup(a);
    Crash::RunEmergencyCleanup();
    EXPECT_EQ(first, 1) << "removed cleanup no longer runs";
    EXPECT_EQ(second, 2);
    Crash::RemoveEmergencyCleanup(b);
}

TEST_F(CrashHandlerTest, CleanupSlotsAreLimitedAndReusable)
{
    int counter = 0;
    std::vector<int> ids;
    for (;;)
    {
        const int id = Crash::AddEmergencyCleanup(&CountCleanup, &counter);
        if (id < 0)
        {
            break;
        }
        ids.push_back(id);
    }
    EXPECT_EQ(ids.size(), 16u);
    Crash::RemoveEmergencyCleanup(ids.back());
    EXPECT_GE(Crash::AddEmergencyCleanup(&CountCleanup, &counter), 0) << "freed slot is reused";
    for (int id = 0; id < 16; ++id)
    {
        Crash::RemoveEmergencyCleanup(id);
    }
    EXPECT_EQ(Crash::AddEmergencyCleanup(nullptr, nullptr), -1);
}

TEST_F(CrashHandlerTest, UninstallRestoresThePreviousFilter)
{
    auto sentinel = [](EXCEPTION_POINTERS*) -> LONG { return EXCEPTION_CONTINUE_SEARCH; };
    SetUnhandledExceptionFilter(sentinel);
    Crash::Install({temp.Path()});
    Crash::Uninstall();
    EXPECT_EQ(SetUnhandledExceptionFilter(nullptr), static_cast<LPTOP_LEVEL_EXCEPTION_FILTER>(sentinel));
}

// End-to-end: crash a child process and check cleanup ran and a dump was written.
class CrashChildTest : public ::testing::TestWithParam<const char*>
{
};

TEST_P(CrashChildTest, RunsCleanupAndWritesDump)
{
    TempDirectory temp;
    const DWORD exitCode = RunCrashChild(temp.Path(), GetParam());
    EXPECT_NE(exitCode, 0u);
    EXPECT_TRUE(std::filesystem::exists(temp.Path() / "cleanup-ran.txt")) << "emergency cleanup ran";
    const auto dumps = DumpsIn(temp.Path());
    ASSERT_EQ(dumps.size(), 1u);
    EXPECT_GT(std::filesystem::file_size(dumps[0]), 1024u);
}

INSTANTIATE_TEST_SUITE_P(CrashKinds, CrashChildTest, ::testing::Values("access", "terminate", "abort"));
