#include <gtest/gtest.h>

#include "AltTabPlus.Customization/Library.h"
#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Engine/Backup.h"
#include "AltTabPlus.Engine/UserFiles.h"
#include "TestHelpers.h"

using namespace AltTabPlus;
using namespace AltTabPlus::Engine;
using Customization::Catalog;
using Customization::CatalogKind;
using Settings::Json;
using Tests::TempDirectory;

namespace
{
    void Write(const std::filesystem::path& path, const Json& json)
    {
        std::filesystem::create_directories(path.parent_path());
        ASSERT_TRUE(Settings::WriteTextFileAtomic(path, Settings::DumpJson(json)));
    }

    Json Read(const std::filesystem::path& path)
    {
        const auto text = Settings::ReadTextFile(path);
        if (!text)
            return Json();
        auto parsed = Settings::ParseJson(*text);
        return parsed ? *parsed.value : Json();
    }

    // A settings folder with a bit of everything.
    void Populate(const std::filesystem::path& folder)
    {
        Write(folder / L"settings.json",
              Json{{"$schema", "./settings.schema.json"}, {"appearance", {{"theme", "sea"}}}});
        Write(folder / L"canvas.json", Json{{"positions", Json::object()}});
        const Catalog catalog(folder);
        ASSERT_TRUE(Customization::SaveUserFile(catalog, CatalogKind::Theme, "sea", Json{{"basedOn", "dark"}}));
        ASSERT_TRUE(Customization::SaveUserFile(catalog, CatalogKind::Keymap, "keys", Json{{"basedOn", "windows"}}));
    }
}

TEST(Backup, ContainsSettingsCanvasAndUserFiles)
{
    TempDirectory folder;
    Populate(folder.Path());
    Write(folder.Path() / L"themes" / L"broken.json", Json::array()); // not an object: skipped

    const Json backup = CreateBackup(folder.Path());
    EXPECT_EQ(backup["format"], "alttabplus-backup");
    EXPECT_EQ(backup["version"], 1);
    EXPECT_EQ(backup["settings"]["appearance"]["theme"], "sea");
    EXPECT_FALSE(backup["settings"].contains("$schema"));
    EXPECT_TRUE(backup["canvas"].contains("positions"));
    EXPECT_EQ(backup["themes"].size(), 1u);
    EXPECT_EQ(backup["themes"]["sea"]["basedOn"], "dark");
    EXPECT_TRUE(backup["keymaps"].contains("keys"));
    EXPECT_TRUE(backup["layouts"].empty());
}

TEST(Backup, RestoreIntoAnEmptyFolderRecreatesEverything)
{
    TempDirectory from, to;
    Populate(from.Path());
    const auto file = from.Path() / L"all.alttabplus";
    ASSERT_TRUE(WriteBackup(from.Path(), file));

    const RestoreResult result = RestoreBackupFile(to.Path(), file);
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.files, 4);
    EXPECT_TRUE(std::filesystem::exists(result.safetyCopy));
    EXPECT_EQ(Read(to.Path() / L"settings.json")["appearance"]["theme"], "sea");
    const Catalog catalog(to.Path());
    EXPECT_TRUE(catalog.IsUserFile(CatalogKind::Theme, "sea"));
    EXPECT_TRUE(catalog.IsUserFile(CatalogKind::Keymap, "keys"));
}

TEST(Backup, RestoreKeepsOtherFilesAndCanBeUndone)
{
    TempDirectory folder;
    Populate(folder.Path());
    const Json before = CreateBackup(folder.Path());
    const Catalog catalog(folder.Path());
    ASSERT_TRUE(Customization::SaveUserFile(catalog, CatalogKind::Layout, "extra", Json{{"basedOn", "grid"}}));

    Json backup                               = before;
    backup["settings"]["appearance"]["theme"] = "light";
    backup["themes"]["sea"]["basedOn"]        = "light";
    const RestoreResult result                = RestoreBackup(folder.Path(), backup);
    ASSERT_TRUE(result.ok);
    EXPECT_EQ(Read(folder.Path() / L"settings.json")["appearance"]["theme"], "light");
    EXPECT_TRUE(catalog.IsUserFile(CatalogKind::Layout, "extra")) << "files not in the backup are kept";

    const Json safety = Read(result.safetyCopy);
    EXPECT_EQ(safety["settings"]["appearance"]["theme"], "sea") << "the state before restoring";
    ASSERT_TRUE(RestoreBackup(folder.Path(), safety).ok);
    EXPECT_EQ(Read(folder.Path() / L"settings.json")["appearance"]["theme"], "sea");
}

TEST(Backup, RefusesOtherFilesNewerVersionsAndUnsafeNames)
{
    TempDirectory folder;
    EXPECT_FALSE(RestoreBackup(folder.Path(), Json{{"appearance", Json::object()}}).ok);
    EXPECT_FALSE(RestoreBackup(folder.Path(), Json{{"format", "alttabplus-backup"}, {"version", 99}}).ok);

    const Json hostile = {
        {"format", "alttabplus-backup"},
        {"version", 1},
        {"themes", {{"../../escaped", Json::object()}, {"dark", Json::object()}, {"ok", Json::object()}}}};
    const RestoreResult result = RestoreBackup(folder.Path(), hostile);
    ASSERT_TRUE(result.ok);
    EXPECT_EQ(result.files, 1);
    EXPECT_FALSE(std::filesystem::exists(folder.Path().parent_path() / L"escaped.json"));
    EXPECT_FALSE(std::filesystem::exists(folder.Path() / L"themes" / L"dark.json")) << "built-in name";
}

TEST(SettingsFolder, DefaultsToTheLocalFolder)
{
    TempDirectory local;
    EXPECT_EQ(ResolveSettingsFolder(local.Path()), local.Path());
}

TEST(SettingsFolder, MovingCopiesSettingsAndPointsThere)
{
    TempDirectory local, synced;
    Populate(local.Path());
    const auto target = synced.Path() / L"AltTabPlus";

    const MoveSettingsResult moved = MoveSettingsFolder(local.Path(), target);
    ASSERT_TRUE(moved.ok) << moved.error;
    EXPECT_FALSE(moved.adoptedExisting);
    EXPECT_EQ(ResolveSettingsFolder(local.Path()), target);
    EXPECT_EQ(Read(target / L"settings.json")["appearance"]["theme"], "sea");
    EXPECT_TRUE(std::filesystem::exists(target / L"themes" / L"sea.json"));
    EXPECT_TRUE(std::filesystem::exists(local.Path() / L"settings.json")) << "nothing is deleted";

    const MoveSettingsResult back = MoveSettingsFolder(local.Path(), {});
    ASSERT_TRUE(back.ok) << back.error;
    EXPECT_EQ(ResolveSettingsFolder(local.Path()), local.Path());
    EXPECT_FALSE(std::filesystem::exists(local.Path() / L"location.json"));
}

TEST(SettingsFolder, JoiningAFolderWithSettingsUsesThem)
{
    TempDirectory local, synced;
    Populate(local.Path());
    Write(synced.Path() / L"settings.json", Json{{"appearance", {{"theme", "nord"}}}});

    const MoveSettingsResult moved = MoveSettingsFolder(local.Path(), synced.Path());
    ASSERT_TRUE(moved.ok) << moved.error;
    EXPECT_TRUE(moved.adoptedExisting);
    EXPECT_EQ(Read(synced.Path() / L"settings.json")["appearance"]["theme"], "nord") << "not overwritten";
    EXPECT_FALSE(std::filesystem::exists(synced.Path() / L"themes")) << "nothing copied over theirs";
}

TEST(SettingsFolder, UnavailableOrBadTargetsFallBack)
{
    TempDirectory local;
    EXPECT_FALSE(MoveSettingsFolder(local.Path(), L"relative\\path").ok);

    Write(local.Path() / L"location.json", Json{{"settingsFolder", "Z:\\does\\not\\exist\\AltTabPlus"}});
    EXPECT_EQ(ResolveSettingsFolder(local.Path()), local.Path()) << "e.g. a drive that isn't connected";
    Write(local.Path() / L"location.json", Json{{"settingsFolder", 5}});
    EXPECT_EQ(ResolveSettingsFolder(local.Path()), local.Path());
}

// Everything in the shared list of user files (UserFiles.h) goes along: rules, profiles, presets,
// workspaces, card parts and packages used to be left behind.
TEST(Backup, CoversEveryUserFile)
{
    TempDirectory from, to;
    for (const auto& file : kUserFiles)
        Write(from.Path() / file.name, Json{{"marker", file.backupKey}});
    Write(from.Path() / L"components" / L"badge.json", Json{{"marker", "badge"}});

    const RestoreResult result = RestoreBackup(to.Path(), CreateBackup(from.Path()));
    ASSERT_TRUE(result.ok) << result.error;
    EXPECT_EQ(result.files, static_cast<int>(std::size(kUserFiles)) + 1);
    for (const auto& file : kUserFiles)
        EXPECT_EQ(Read(to.Path() / file.name)["marker"].get<std::string>(), file.backupKey);
    EXPECT_EQ(Read(to.Path() / L"components" / L"badge.json")["marker"], "badge");
}

TEST(Backup, LeavesOutWhatHoldsWindowTitles)
{
    TempDirectory folder;
    for (const auto file : kPrivateFiles)
        Write(folder.Path() / file, Json{{"marker", "secret title"}});
    EXPECT_EQ(Settings::DumpJson(CreateBackup(folder.Path())).find("secret title"), std::string::npos);
}

TEST(SettingsFolder, MovingCopiesEveryUserFileButNotTheHistory)
{
    TempDirectory local, synced;
    for (const auto& file : kUserFiles)
        Write(local.Path() / file.name, Json::object());
    for (const auto name : kUserFolders)
        Write(local.Path() / name / L"sub" / L"mine.json", Json::object());
    for (const auto file : kPrivateFiles)
        Write(local.Path() / file, Json::object());
    const auto target = synced.Path() / L"AltTabPlus";
    ASSERT_TRUE(MoveSettingsFolder(local.Path(), target).ok);
    for (const auto& file : kUserFiles)
        EXPECT_TRUE(std::filesystem::exists(target / file.name));
    for (const auto name : kUserFolders)
        EXPECT_TRUE(std::filesystem::exists(target / name / L"sub" / L"mine.json"));
    for (const auto file : kPrivateFiles)
        EXPECT_FALSE(std::filesystem::exists(target / file)) << "titles stay on this PC";
}
