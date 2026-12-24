#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

#include "AltTabPlus.Settings/ConfigFile.h"
#include "AltTabPlus.Settings/FileWatcher.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Settings;
using AltTabPlus::Tests::ReadFile;
using AltTabPlus::Tests::TempDirectory;
using namespace std::chrono_literals;
using Source = ConfigFile::LoadResult::Source;

namespace
{
    // v1 -> v2 renames "colour" to "color"; v2 -> v3 moves it under "appearance".
    std::vector<Migration> Migrations()
    {
        return {
            {1, "rename colour to color",
             [](Json& d)
             {
                 if (d.contains("colour"))
                 {
                     d["color"] = d["colour"];
                     d.erase("colour");
                 }
             }},
            {2, "move color under appearance",
             [](Json& d)
             {
                 if (d.contains("color"))
                 {
                     d["appearance"]["color"] = d["color"];
                     d.erase("color");
                 }
             }},
        };
    }

    void Write(const std::filesystem::path& path, const std::string& text)
    {
        ASSERT_TRUE(WriteTextFileAtomic(path, text));
    }

    ConfigFile MakeFile(const std::filesystem::path& path)
    {
        return ConfigFile({path, 3, Migrations(), nullptr});
    }
}

// ---- Migrate ------------------------------------------------------------------------------

TEST(Migrate, RunsEveryStepInOrder)
{
    const auto result = Migrate(Json{{"version", 1}, {"colour", "red"}}, 3, Migrations());
    ASSERT_FALSE(result.error.has_value());
    EXPECT_EQ(result.fromVersion, 1);
    EXPECT_EQ(result.toVersion, 3);
    EXPECT_EQ(result.applied.size(), 2u);
    EXPECT_EQ(result.document["appearance"]["color"], "red");
    EXPECT_EQ(result.document["version"], 3);
}

TEST(Migrate, MissingVersionMeansOne)
{
    const auto result = Migrate(Json{{"colour", "blue"}}, 3, Migrations());
    EXPECT_EQ(result.fromVersion, 1);
    EXPECT_EQ(result.document["appearance"]["color"], "blue");
}

TEST(Migrate, CurrentVersionIsUntouched)
{
    const auto result = Migrate(Json{{"version", 3}, {"x", 1}}, 3, Migrations());
    EXPECT_TRUE(result.applied.empty());
    EXPECT_EQ(result.document["x"], 1);
}

TEST(Migrate, NewerVersionIsFlaggedAndLeftAlone)
{
    const auto result = Migrate(Json{{"version", 9}, {"x", 1}}, 3, Migrations());
    EXPECT_TRUE(result.newerVersion);
    EXPECT_FALSE(result.error.has_value());
    EXPECT_EQ(result.document["version"], 9);
}

TEST(Migrate, MissingStepOrThrowingStepIsAnError)
{
    EXPECT_TRUE(Migrate(Json{{"version", 1}}, 5, Migrations()).error.has_value()) << "no 3 -> 4";
    std::vector<Migration> throwing = {{1, "boom", [](Json&) { throw std::runtime_error("bad data"); }}};
    const auto result               = Migrate(Json{{"version", 1}}, 2, throwing);
    ASSERT_TRUE(result.error.has_value());
    EXPECT_NE(result.error->find("bad data"), std::string::npos);
    EXPECT_TRUE(Migrate(Json{{"version", "two"}}, 2, {}).error.has_value());
}

// ---- ConfigFile ---------------------------------------------------------------------------

TEST(ConfigFile, MissingFileMeansDefaults)
{
    TempDirectory temp;
    auto file   = MakeFile(temp.Path() / "settings.json");
    auto result = file.Load();
    EXPECT_EQ(result.source, Source::Empty);
    EXPECT_FALSE(result.error.has_value());
    EXPECT_TRUE(result.document.empty());
}

TEST(ConfigFile, LoadsAndValidates)
{
    TempDirectory temp;
    const auto path = temp.Path() / "settings.json";
    Write(path, R"({"version": 3, "appearance": {"color": "red"}})");
    ConfigFile file({path,
                     3,
                     {},
                     [](const Json&)
                     { return std::vector<ValidationIssue>{{ValidationIssue::Severity::Warning, "/x", "hi"}}; }});
    auto result = file.Load();
    EXPECT_EQ(result.source, Source::File);
    EXPECT_EQ(result.document["appearance"]["color"], "red");
    EXPECT_EQ(result.issues.size(), 1u);
}

TEST(ConfigFile, BrokenFileIsBackedUpAndLastGoodIsUsed)
{
    TempDirectory temp;
    const auto path = temp.Path() / "settings.json";
    auto file       = MakeFile(path);
    Write(path, R"({"version": 3, "appearance": {"color": "red"}})");
    ASSERT_EQ(file.Load().source, Source::File);

    Write(path, R"({"version": 3, "appearance": {"color": )"); // cut off mid-edit
    auto result = file.Load();
    EXPECT_EQ(result.source, Source::LastGood);
    ASSERT_TRUE(result.error.has_value());
    EXPECT_NE(result.error->find("Line 1"), std::string::npos) << *result.error;
    EXPECT_EQ(result.document["appearance"]["color"], "red");
    EXPECT_EQ(result.backupPath.filename(), L"settings.invalid.json");
    EXPECT_EQ(ReadFile(result.backupPath), R"({"version": 3, "appearance": {"color": )");
}

TEST(ConfigFile, BrokenFileWithNothingToFallBackOnMeansDefaults)
{
    TempDirectory temp;
    const auto path = temp.Path() / "settings.json";
    Write(path, "[1, 2, 3]");
    auto file   = MakeFile(path);
    auto result = file.Load();
    EXPECT_EQ(result.source, Source::Empty);
    EXPECT_TRUE(result.error.has_value()) << "an array isn't a settings object";
}

TEST(ConfigFile, MigratedFileIsBackedUpAndWrittenBack)
{
    TempDirectory temp;
    const auto path = temp.Path() / "settings.json";
    Write(path, R"({"colour": "green"})");
    auto file   = MakeFile(path);
    auto result = file.Load();
    EXPECT_EQ(result.source, Source::File);
    EXPECT_EQ(result.migrations.size(), 2u);
    EXPECT_EQ(result.document["appearance"]["color"], "green");
    EXPECT_EQ(result.backupPath.filename(), L"settings.v1.json");
    EXPECT_EQ(ReadFile(result.backupPath), R"({"colour": "green"})");

    const auto saved = ParseJson(ReadFile(path));
    ASSERT_TRUE(saved);
    EXPECT_EQ((*saved.value)["version"], 3);
    EXPECT_EQ((*saved.value)["appearance"]["color"], "green");
}

TEST(ConfigFile, NewerFileIsReadOnly)
{
    TempDirectory temp;
    const auto path = temp.Path() / "settings.json";
    Write(path, R"({"version": 99, "x": 1})");
    auto file   = MakeFile(path);
    auto result = file.Load();
    EXPECT_TRUE(result.readOnly);
    EXPECT_EQ(result.document["x"], 1);
    std::string error;
    EXPECT_FALSE(file.Save(Json{{"x", 2}}, &error));
    EXPECT_FALSE(error.empty());
    EXPECT_EQ(ReadFile(path), R"({"version": 99, "x": 1})") << "untouched";
}

TEST(ConfigFile, SaveStampsVersionFirstAndTracksOwnWrites)
{
    TempDirectory temp;
    const auto path = temp.Path() / "settings.json";
    auto file       = MakeFile(path);
    file.Load();
    ASSERT_TRUE(file.Save(Json{{"appearance", {{"color", "blue"}}}, {"version", 1}}));
    const std::string text = ReadFile(path);
    EXPECT_EQ(text.find("\"version\": 3"), 4u) << text;
    EXPECT_FALSE(file.ChangedOnDisk()) << "our own write";
    Write(path, R"({"version": 3})");
    EXPECT_TRUE(file.ChangedOnDisk()) << "someone else's edit";
}

// ---- FileWatcher --------------------------------------------------------------------------

namespace
{
    struct Collector
    {
        std::mutex mutex;
        std::vector<std::vector<std::filesystem::path>> batches;

        void Add(const std::vector<std::filesystem::path>& changed)
        {
            std::lock_guard lock(mutex);
            batches.push_back(changed);
        }
        std::size_t Count()
        {
            std::lock_guard lock(mutex);
            return batches.size();
        }
        bool WaitFor(std::size_t count, std::chrono::milliseconds timeout = 3s)
        {
            const auto deadline = std::chrono::steady_clock::now() + timeout;
            while (Count() < count && std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::sleep_for(10ms);
            }
            return Count() >= count;
        }
    };
}

TEST(FileWatcher, ReportsChangedFiles)
{
    TempDirectory temp;
    Collector collector;
    FileWatcher watcher;
    ASSERT_TRUE(watcher.Start(temp.Path(), [&](const auto& changed) { collector.Add(changed); }, 100ms));
    Write(temp.Path() / "themes" / "dark.json", "{}"); // atomic write: .tmp + rename
    ASSERT_TRUE(collector.WaitFor(1));
    std::lock_guard lock(collector.mutex);
    bool sawTheme = false;
    for (const auto& path : collector.batches[0])
    {
        EXPECT_NE(path.extension(), L".tmp") << "temporary files are never reported";
        sawTheme |= path.filename() == L"dark.json";
    }
    EXPECT_TRUE(sawTheme);
}

TEST(FileWatcher, BurstsAreReportedOnce)
{
    TempDirectory temp;
    Collector collector;
    FileWatcher watcher;
    ASSERT_TRUE(watcher.Start(temp.Path(), [&](const auto& changed) { collector.Add(changed); }, 300ms));
    for (int i = 0; i < 5; ++i)
    {
        Write(temp.Path() / "settings.json", "{\"n\": " + std::to_string(i) + "}");
        std::this_thread::sleep_for(20ms);
    }
    ASSERT_TRUE(collector.WaitFor(1));
    std::this_thread::sleep_for(600ms);
    EXPECT_EQ(collector.Count(), 1u);
}

TEST(FileWatcher, StopsCleanlyAndFailsForMissingFolders)
{
    TempDirectory temp;
    FileWatcher watcher;
    ASSERT_TRUE(watcher.Start(temp.Path(), [](const auto&) {}));
    EXPECT_TRUE(watcher.IsRunning());
    watcher.Stop();
    EXPECT_FALSE(watcher.IsRunning());
    EXPECT_FALSE(watcher.Start(temp.Path() / "missing", [](const auto&) {}));
}
