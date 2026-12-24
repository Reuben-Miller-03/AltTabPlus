#include <gtest/gtest.h>

#include <Windows.h>

#include <fstream>

#include "../../../AltTabPlus.Setup/Installer.h"
#include "../../../AltTabPlus.Setup/Payload.h"
#include "AltTabPlus.Common/Elevation.h"
#include "AltTabPlus.Common/StartupTask.h"
#include "TestHelpers.h"

using namespace AltTabPlus;
using namespace AltTabPlus::Setup;
using AltTabPlus::Tests::ReadFile;
using AltTabPlus::Tests::TempDirectory;
namespace fs = std::filesystem;

namespace
{
    std::vector<std::uint8_t> Bytes(std::string_view text)
    {
        return {text.begin(), text.end()};
    }

    void Put(const fs::path& path, std::string_view text)
    {
        fs::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
    }

    Payload NewVersion()
    {
        return {{L"AltTabPlus_UI.exe", Bytes("new app")}, {L"strings\\en-US.json", Bytes("{}")}};
    }

    // How many files are left, whatever they're called: no leftovers from moving things aside.
    std::size_t Files(const fs::path& folder)
    {
        std::size_t count = 0;
        for (const auto& entry : fs::recursive_directory_iterator(folder))
            count += entry.is_regular_file();
        return count;
    }
}

TEST(SetupPayload, ComesBackAsItWent)
{
    Payload files = NewVersion();
    files.push_back({L"empty.txt", {}});
    files.push_back({L"Ünïcode.bin", std::vector<std::uint8_t>(300'000, 7)});
    const auto packed = PackPayload(files);
    ASSERT_FALSE(packed.empty());
    EXPECT_LT(packed.size(), 10'000u); // compressed
    const auto back = UnpackPayload(packed);
    ASSERT_TRUE(back);
    ASSERT_EQ(back->size(), files.size());
    for (std::size_t i = 0; i < files.size(); ++i)
    {
        EXPECT_EQ((*back)[i].name, files[i].name);
        EXPECT_EQ((*back)[i].data, files[i].data);
    }
}

TEST(SetupPayload, RefusesDamagedOrCutOffData)
{
    auto packed = PackPayload(NewVersion());
    EXPECT_FALSE(UnpackPayload({}));
    EXPECT_FALSE(UnpackPayload(std::span(packed).first(packed.size() / 2)));
    EXPECT_FALSE(UnpackPayload(std::span(packed).first(10)));
    packed[20] ^= 0xFF; // the checksum
    EXPECT_FALSE(UnpackPayload(packed));
}

TEST(SetupPayload, RefusesNamesThatLeaveTheFolder)
{
    for (const auto* name : {L"..\\evil.dll", L"C:\\Windows\\evil.dll", L"a\\..\\..\\b", L"file.txt:stream",
                             L"\\\\server\\share\\x", L"\\rooted", L""})
    {
        EXPECT_FALSE(IsSafeRelativePath(name)) << fs::path(name);
        EXPECT_FALSE(UnpackPayload(PackPayload({{name, Bytes("x")}}))) << fs::path(name);
    }
    EXPECT_TRUE(IsSafeRelativePath(L"strings\\en-US.json"));
}

TEST(SetupFiles, ReplacesAnOlderVersionCompletely)
{
    TempDirectory temp;
    Put(temp.Path() / L"AltTabPlus_UI.exe", "old app");
    Put(temp.Path() / L"gone\\old.dll", "old");
    Put(temp.Path() / L".old-1\\left.dll", "from an earlier update");
    int last = 0;
    ASSERT_TRUE(InstallFiles(NewVersion(), temp.Path(), [&](int percent) { last = percent; }));
    EXPECT_EQ(last, 100);
    EXPECT_EQ(ReadFile(temp.Path() / L"AltTabPlus_UI.exe"), "new app");
    EXPECT_EQ(Files(temp.Path()), 2u);
}

TEST(SetupFiles, AFailureLeavesTheOldVersionWorking)
{
    TempDirectory temp;
    Put(temp.Path() / L"AltTabPlus_UI.exe", "old app");
    Put(temp.Path() / L"data.dll", "old data");
    // A file can't be written where a file is needed as a folder.
    const Payload broken = {{L"AltTabPlus_UI.exe", Bytes("new app")}, {L"AltTabPlus_UI.exe\\x", Bytes("no")}};
    EXPECT_FALSE(InstallFiles(broken, temp.Path()));
    EXPECT_EQ(ReadFile(temp.Path() / L"AltTabPlus_UI.exe"), "old app");
    EXPECT_EQ(ReadFile(temp.Path() / L"data.dll"), "old data");
    EXPECT_EQ(Files(temp.Path()), 2u);
}

TEST(SetupFiles, AFileInUseStopsTheUpdateAndNothingChanges)
{
    TempDirectory temp;
    Put(temp.Path() / L"a.dll", "old a");
    Put(temp.Path() / L"b.dll", "old b");
    const HANDLE held = CreateFileW((temp.Path() / L"b.dll").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                    OPEN_EXISTING, 0, nullptr);
    ASSERT_NE(held, INVALID_HANDLE_VALUE);
    EXPECT_FALSE(InstallFiles(NewVersion(), temp.Path()));
    CloseHandle(held);
    EXPECT_EQ(ReadFile(temp.Path() / L"a.dll"), "old a");
    EXPECT_EQ(ReadFile(temp.Path() / L"b.dll"), "old b");
    EXPECT_EQ(Files(temp.Path()), 2u);
}

TEST(SetupEntry, IsReadBackFromTheRegistry)
{
    const std::wstring key = L"Software\\AltTabPlus.Tests\\Uninstall";
    TempDirectory temp;
    Put(temp.Path() / L"x.bin", std::string(4096, 'x'));
    EXPECT_TRUE(InstalledFolder(HKEY_CURRENT_USER, key).empty());
    ASSERT_TRUE(WriteUninstallEntry(HKEY_CURRENT_USER, key, {L"1.2.3", temp.Path()}));
    EXPECT_EQ(InstalledFolder(HKEY_CURRENT_USER, key), temp.Path());
    EXPECT_EQ(InstalledVersion(HKEY_CURRENT_USER, key), L"1.2.3");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\AltTabPlus.Tests\\Uninstall");
}

TEST(InstallKind, ComesFromTheMarkerFile)
{
    TempDirectory temp;
    EXPECT_EQ(Common::InstallKindOf(temp.Path()), Common::InstallKind::Loose);
    Put(temp.Path() / L"portable", "");
    EXPECT_EQ(Common::InstallKindOf(temp.Path()), Common::InstallKind::Portable);
    Put(temp.Path() / L"installed", "");
    EXPECT_EQ(Common::InstallKindOf(temp.Path()), Common::InstallKind::Installed);
}

TEST(Elevation, KnowsItsOwnProcess)
{
    EXPECT_EQ(Common::IsProcessElevated(GetCurrentProcessId()), Common::IsElevated());
    EXPECT_FALSE(Common::IsProcessElevated(0xFFFFFFF0)); // no such process
}

// Reads Task Scheduler only: registering a task needs administrator rights.
TEST(StartupTask, AMissingTaskIsJustMissing)
{
    const Common::StartupTask task(L"NoSuchPc\\no.such.user");
    EXPECT_EQ(task.Name(), L"NoSuchPc-no.such.user");
    EXPECT_FALSE(task.Exists());
    EXPECT_FALSE(task.StartsAtSignIn());
    EXPECT_FALSE(task.Run());
    EXPECT_FALSE(Common::StartupTask::SessionUser().empty());
}
