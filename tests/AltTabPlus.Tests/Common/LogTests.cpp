#include <gtest/gtest.h>

#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Common;
using AltTabPlus::Tests::ReadFile;
using AltTabPlus::Tests::TempDirectory;

namespace
{
    Log::Config FileOnly(const std::filesystem::path& directory, bool async)
    {
        Log::Config config;
        config.directory      = directory;
        config.debuggerOutput = false;
        config.console        = false;
        config.async          = async;
        config.level          = Log::Level::Trace;
        return config;
    }

    // Each test leaves the process with no logger, as other tests expect.
    class LogTest : public ::testing::Test
    {
    protected:
        void TearDown() override { Log::Shutdown(); }
        TempDirectory temp;
    };
}

TEST_F(LogTest, LoggingBeforeInitializeIsSafe)
{
    Log::Shutdown();
    EXPECT_FALSE(Log::IsInitialized());
    ATP_LOG_INFO("discarded {}", 42);
    SUCCEED();
}

TEST_F(LogTest, WritesMessagesToFile)
{
    ASSERT_TRUE(Log::Initialize(FileOnly(temp.Path(), /*async*/ false)));
    EXPECT_TRUE(Log::IsInitialized());
    ATP_LOG_INFO("Found {} windows", 7);
    const auto file = Log::CurrentFile();
    Log::Shutdown();

    const std::string contents = ReadFile(file);
    EXPECT_NE(contents.find("Found 7 windows"), std::string::npos);
    EXPECT_NE(contents.find("[info]"), std::string::npos);
    EXPECT_NE(contents.find("LogTests.cpp"), std::string::npos) << "source location is recorded";
}

TEST_F(LogTest, AsyncLoggerWritesEverythingByShutdown)
{
    ASSERT_TRUE(Log::Initialize(FileOnly(temp.Path(), /*async*/ true)));
    for (int i = 0; i < 500; ++i)
    {
        ATP_LOG_DEBUG("message {}", i);
    }
    const auto file = Log::CurrentFile();
    Log::Shutdown();

    const std::string contents = ReadFile(file);
    EXPECT_NE(contents.find("message 0"), std::string::npos);
    EXPECT_NE(contents.find("message 499"), std::string::npos);
}

TEST_F(LogTest, LevelFiltersMessages)
{
    auto config  = FileOnly(temp.Path(), false);
    config.level = Log::Level::Warn;
    ASSERT_TRUE(Log::Initialize(config));
    ATP_LOG_INFO("hidden-info");
    ATP_LOG_WARN("shown-warning");
    Log::SetLevel(Log::Level::Info);
    EXPECT_EQ(Log::GetLevel(), Log::Level::Info);
    ATP_LOG_INFO("shown-info");
    const auto file = Log::CurrentFile();
    Log::Shutdown();

    const std::string contents = ReadFile(file);
    EXPECT_EQ(contents.find("hidden-info"), std::string::npos);
    EXPECT_NE(contents.find("shown-warning"), std::string::npos);
    EXPECT_NE(contents.find("shown-info"), std::string::npos);
}

TEST_F(LogTest, WideStringsAreLoggedAsUtf8)
{
    ASSERT_TRUE(Log::Initialize(FileOnly(temp.Path(), false)));
    ATP_LOG_INFO("title: {}", ToUtf8(L"Café"));
    const auto file = Log::CurrentFile();
    Log::Shutdown();
    EXPECT_NE(ReadFile(file).find("title: Caf\xc3\xa9"), std::string::npos);
}

TEST_F(LogTest, ReinitializeSwitchesFiles)
{
    TempDirectory second;
    ASSERT_TRUE(Log::Initialize(FileOnly(temp.Path(), false)));
    ATP_LOG_INFO("first");
    ASSERT_TRUE(Log::Initialize(FileOnly(second.Path(), false)));
    ATP_LOG_INFO("second");
    Log::Shutdown();

    EXPECT_NE(ReadFile(temp.Path() / "AltTabPlus.log").find("first"), std::string::npos);
    EXPECT_EQ(ReadFile(temp.Path() / "AltTabPlus.log").find("second"), std::string::npos);
    EXPECT_NE(ReadFile(second.Path() / "AltTabPlus.log").find("second"), std::string::npos);
}

TEST_F(LogTest, UnwritableDirectoryFallsBackWithoutThrowing)
{
    // A file where the directory should be makes create_directories fail.
    const auto blocker = temp.Path() / "not-a-folder";
    std::ofstream(blocker) << "x";
    EXPECT_FALSE(Log::Initialize(FileOnly(blocker / "logs", false)));
    EXPECT_TRUE(Log::IsInitialized());
    EXPECT_TRUE(Log::CurrentFile().empty());
    ATP_LOG_ERROR("still safe");
}

TEST(LogLevel, ParseAndPrint)
{
    EXPECT_EQ(Log::ParseLevel("TRACE"), Log::Level::Trace);
    EXPECT_EQ(Log::ParseLevel("warning"), Log::Level::Warn);
    EXPECT_EQ(Log::ParseLevel("Off"), Log::Level::Off);
    EXPECT_FALSE(Log::ParseLevel("loud").has_value());
    for (auto level : {Log::Level::Trace, Log::Level::Debug, Log::Level::Info, Log::Level::Warn, Log::Level::Error,
                       Log::Level::Critical, Log::Level::Off})
    {
        EXPECT_EQ(Log::ParseLevel(Log::ToString(level)), level);
    }
}

TEST(LogDirectory, DefaultIsUnderLocalAppData)
{
    const auto directory = Log::DefaultDirectory();
    EXPECT_EQ(directory.filename(), L"logs");
    EXPECT_EQ(directory.parent_path().filename(), L"AltTabPlus");
}
