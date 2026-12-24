#include <gtest/gtest.h>

#include <Windows.h>

#include <fstream>

#include "AltTabPlus.Engine/Uninstall.h"
#include "AltTabPlus.Engine/UserFiles.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Engine;
using AltTabPlus::Tests::TempDirectory;

namespace
{
    void Touch(const std::filesystem::path& path)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path) << "x";
    }

    class UninstallTest : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            ASSERT_TRUE(plan.startup.Enable(L"C:\\AltTabPlus\\AltTabPlus_UI.exe"));
            Touch(local.Path() / "logs" / "AltTabPlus.log");
            Touch(local.Path() / "crashes" / "a.dmp");
        }
        void TearDown() override { RegDeleteTreeW(HKEY_CURRENT_USER, kKey.c_str()); }

        const std::wstring kKey = L"Software\\AltTabPlusTests\\Uninstall" + std::to_wstring(GetCurrentProcessId());
        TempDirectory local, synced;
        UninstallPlan plan{local.Path(), local.Path(), false, StartupRegistration{kKey, L"AltTabPlus"}};
    };
}

TEST_F(UninstallTest, KeepsSettingsUnlessAsked)
{
    Touch(local.Path() / "settings.json");
    Touch(local.Path() / "themes" / "mine.json");
    const auto result = Uninstall(plan);
    EXPECT_TRUE(result.ok);
    EXPECT_FALSE(plan.startup.IsEnabled());
    EXPECT_FALSE(std::filesystem::exists(local.Path() / "logs"));
    EXPECT_FALSE(std::filesystem::exists(local.Path() / "crashes"));
    EXPECT_TRUE(std::filesystem::exists(local.Path() / "settings.json"));
    EXPECT_TRUE(std::filesystem::exists(local.Path() / "themes" / "mine.json"));
}

TEST_F(UninstallTest, RemovesEverythingWhenAsked)
{
    Touch(local.Path() / "settings.json");
    plan.removeSettings = true;
    EXPECT_TRUE(Uninstall(plan).ok);
    EXPECT_FALSE(std::filesystem::exists(local.Path()));
}

TEST_F(UninstallTest, ASyncedSettingsFolderKeepsOtherPeoplesFiles)
{
    plan.settingsFolder = synced.Path();
    Touch(synced.Path() / "settings.json");
    Touch(synced.Path() / "layouts" / "mine.json");
    Touch(synced.Path() / "Holiday photos" / "beach.jpg"); // not ours

    EXPECT_TRUE(Uninstall(plan).ok);
    EXPECT_TRUE(std::filesystem::exists(synced.Path() / "settings.json")) << "settings kept unless asked";
    EXPECT_FALSE(std::filesystem::exists(local.Path())) << "the local folder only had logs and dumps";

    plan.removeSettings = true;
    EXPECT_TRUE(Uninstall(plan).ok);
    EXPECT_FALSE(std::filesystem::exists(synced.Path() / "settings.json"));
    EXPECT_FALSE(std::filesystem::exists(synced.Path() / "layouts"));
    EXPECT_TRUE(std::filesystem::exists(synced.Path() / "Holiday photos" / "beach.jpg"));
}

TEST_F(UninstallTest, KeepingSettingsStillRemovesWhatHoldsWindowTitles)
{
    Touch(local.Path() / "settings.json");
    Touch(local.Path() / "search-history.json");
    Touch(local.Path() / "history.json");
    EXPECT_TRUE(Uninstall(plan).ok);
    EXPECT_FALSE(std::filesystem::exists(local.Path() / "search-history.json"));
    EXPECT_FALSE(std::filesystem::exists(local.Path() / "history.json"));
    EXPECT_TRUE(std::filesystem::exists(local.Path() / "settings.json"));
}

TEST_F(UninstallTest, RemovesEveryUserFileFromASyncedFolder)
{
    plan.settingsFolder = synced.Path();
    plan.removeSettings = true;
    for (const auto& file : kUserFiles)
        Touch(synced.Path() / file.name);
    for (const auto folder : kUserFolders)
    {
        if (folder != L"packages")
            Touch(synced.Path() / folder / "mine.json");
    }
    Touch(synced.Path() / "rules.invalid.json");
    Touch(synced.Path() / "rules.schema.json");
    Touch(synced.Path() / "rules of the house.json"); // not ours
    EXPECT_TRUE(Uninstall(plan).ok);
    std::vector<std::wstring> left;
    for (const auto& entry : std::filesystem::directory_iterator(synced.Path()))
        left.push_back(entry.path().filename().wstring());
    EXPECT_EQ(left, (std::vector<std::wstring>{L"rules of the house.json"}));
}

TEST_F(UninstallTest, OnlyInstalledPackagesGoFromASharedPackagesFolder)
{
    plan.settingsFolder = synced.Path();
    plan.removeSettings = true;
    Touch(synced.Path() / "packages" / "their-project" / "package.json");
    std::filesystem::create_directories(synced.Path() / "packages" / "example.look");
    std::ofstream(synced.Path() / "packages" / "example.look" / "package.json")
        << R"({"formatVersion": 1, "id": "example.look", "name": "Look", "version": "1.0.0"})";
    EXPECT_TRUE(Uninstall(plan).ok);
    EXPECT_FALSE(std::filesystem::exists(synced.Path() / "packages" / "example.look"));
    EXPECT_TRUE(std::filesystem::exists(synced.Path() / "packages" / "their-project" / "package.json"));
}

TEST(UserFiles, WatchesFilesTheUserEditsAndNothingElse)
{
    const std::filesystem::path folder = L"C:\\Users\\me\\themes\\AltTabPlus"; // "themes" in its own path
    for (const auto& file : kUserFiles)
        EXPECT_EQ(IsWatchedUserFile(folder, folder / file.name), file.watched);
    for (const auto name : kUserFolders)
        EXPECT_TRUE(IsWatchedUserFile(folder, folder / name / L"mine.json"));
    EXPECT_FALSE(IsWatchedUserFile(folder, folder / L"logs" / L"AltTabPlus.log")) << "would reload for ever";
    EXPECT_FALSE(IsWatchedUserFile(folder, folder / L"history.json"));
    EXPECT_FALSE(IsWatchedUserFile(folder, folder / L"backups" / L"settings.json"));
}
