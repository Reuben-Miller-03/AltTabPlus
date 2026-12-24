#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>

#include "AltTabPlus.Customization/Catalog.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Customization;
using AltTabPlus::Tests::TempDirectory;
using Severity = ValidationIssue::Severity;

namespace
{
    void WriteUserFile(const TempDirectory& folder, CatalogKind kind, const char* name, const char* json)
    {
        const auto directory = folder.Path() / Catalog::FolderName(kind);
        std::filesystem::create_directories(directory);
        std::ofstream(directory / (std::string(name) + ".json"), std::ios::binary) << json;
    }

    bool Mentions(const std::vector<ValidationIssue>& issues, Severity severity, const char* text)
    {
        return std::any_of(issues.begin(), issues.end(), [&](const ValidationIssue& issue)
                           { return issue.severity == severity && issue.message.find(text) != std::string::npos; });
    }
}

TEST(Catalog, ListsBuiltInsThenUserFiles)
{
    TempDirectory folder;
    WriteUserFile(folder, CatalogKind::Theme, "zebra", "{}");
    WriteUserFile(folder, CatalogKind::Theme, "aqua", "{}");
    WriteUserFile(folder, CatalogKind::Theme, "dark", "{}"); // shadows a built-in: not listed twice

    const auto names = Catalog(folder.Path()).Names(CatalogKind::Theme);
    ASSERT_GE(names.size(), 3u);
    EXPECT_EQ(names.front(), "windows-default");
    EXPECT_EQ(names[names.size() - 2], "aqua");
    EXPECT_EQ(names.back(), "zebra");
    EXPECT_EQ(std::count(names.begin(), names.end(), "dark"), 1);
    EXPECT_TRUE(Catalog(folder.Path()).Exists(CatalogKind::Theme, "aqua"));
    EXPECT_FALSE(Catalog().Exists(CatalogKind::Theme, "aqua"));
}

TEST(Catalog, UserThemeInheritsFromABuiltIn)
{
    TempDirectory folder;
    WriteUserFile(folder, CatalogKind::Theme, "mine", R"({
        // comments are fine
        "version": 1, "name": "mine", "basedOn": "dark",
        "colors": {"selectedOutline": "#FF8800"}
    })");

    std::vector<ValidationIssue> issues;
    const ThemeDocument theme = Catalog(folder.Path()).LoadTheme("mine", &issues);
    EXPECT_TRUE(issues.empty());
    EXPECT_EQ(theme.name, "mine");
    EXPECT_EQ(theme.mode, "dark");                      // from "dark"
    EXPECT_EQ(theme.backdrop.type, BackdropType::Mica); // from "windows-default", two levels up
    EXPECT_EQ(theme.colors.at("selectedOutline"), "#FF8800");
}

TEST(Catalog, UserFilesCantReplaceBuiltIns)
{
    TempDirectory folder;
    WriteUserFile(folder, CatalogKind::Theme, "dark", R"({"mode": "light"})");

    std::vector<ValidationIssue> issues;
    const ThemeDocument theme = Catalog(folder.Path()).LoadTheme("dark", &issues);
    EXPECT_EQ(theme.mode, "dark");
    EXPECT_TRUE(Mentions(issues, Severity::Warning, "is ignored"));
}

TEST(Catalog, MissingNamesFallBackToTheDefault)
{
    std::vector<ValidationIssue> issues;
    const LayoutDefinition layout = Catalog().LoadLayout("does-not-exist", &issues);
    EXPECT_EQ(layout.name, "grid");
    EXPECT_TRUE(Mentions(issues, Severity::Warning, "no layout called"));
    EXPECT_FALSE(Mentions(issues, Severity::Error, ""));
}

TEST(Catalog, BrokenFilesAndBadNamesFallBack)
{
    TempDirectory folder;
    WriteUserFile(folder, CatalogKind::Layout, "broken", "{ not json");

    std::vector<ValidationIssue> issues;
    EXPECT_EQ(Catalog(folder.Path()).LoadLayout("broken", &issues).name, "grid");
    EXPECT_TRUE(Mentions(issues, Severity::Error, "layouts/broken.json"));

    issues.clear();
    EXPECT_EQ(Catalog(folder.Path()).LoadTheme("../secrets", &issues).name, "windows-default");
    EXPECT_TRUE(Mentions(issues, Severity::Error, "isn't a valid theme name"));
}

TEST(Catalog, BasedOnLoopsAreReported)
{
    TempDirectory folder;
    WriteUserFile(folder, CatalogKind::Layout, "a", R"({"name": "a", "basedOn": "b", "arrangement": "list"})");
    WriteUserFile(folder, CatalogKind::Layout, "b", R"({"name": "b", "basedOn": "a", "arrangement": "row"})");

    std::vector<ValidationIssue> issues;
    const LayoutDefinition layout = Catalog(folder.Path()).LoadLayout("a", &issues);
    EXPECT_EQ(layout.name, "a");
    EXPECT_EQ(layout.arrangement, Arrangement::List);
    EXPECT_TRUE(Mentions(issues, Severity::Error, "leads back to itself"));
}

TEST(Catalog, MissingBaseIsReportedAndSkipped)
{
    TempDirectory folder;
    WriteUserFile(folder, CatalogKind::Layout, "orphan",
                  R"({"name": "orphan", "basedOn": "nope", "arrangement": "row"})");

    std::vector<ValidationIssue> issues;
    const LayoutDefinition layout = Catalog(folder.Path()).LoadLayout("orphan", &issues);
    EXPECT_EQ(layout.name, "orphan");
    EXPECT_EQ(layout.arrangement, Arrangement::Row);
    EXPECT_TRUE(Mentions(issues, Severity::Warning, "no layout called \"nope\""));
}

TEST(Catalog, UserKeymapChainsThroughBuiltIns)
{
    TempDirectory folder;
    WriteUserFile(folder, CatalogKind::Keymap, "mine", R"({
        "name": "mine", "basedOn": "vim",
        "bindings": [{"keys": "Q", "command": "switcher.cancel"}],
        "remove": ["Ctrl+W"]
    })");

    std::vector<ValidationIssue> issues;
    const auto keymap = Catalog(folder.Path()).LoadKeymap("mine", &issues);
    EXPECT_TRUE(issues.empty());
    EXPECT_EQ(keymap.name, "mine");
    auto has = [&](const char* keys, const char* command)
    {
        const auto chord = AltTabPlus::Input::ParseChord(keys).chord.value();
        return std::any_of(keymap.bindings.begin(), keymap.bindings.end(),
                           [&](const auto& binding) { return binding.chord == chord && binding.command == command; });
    };
    EXPECT_TRUE(has("Q", "switcher.cancel"));     // its own
    EXPECT_TRUE(has("J", "nav.down"));            // from vim
    EXPECT_TRUE(has("Alt+Tab", "switcher.open")); // from windows
    EXPECT_FALSE(has("Ctrl+W", "window.close"));  // removed
}

TEST(Catalog, NamesAreReadable)
{
    TempDirectory folder;
    WriteUserFile(folder, CatalogKind::Theme, "late-night", "{}");
    WriteUserFile(folder, CatalogKind::Theme, "x1", R"({"displayName": "Kingfisher"})");
    const Catalog catalog(folder.Path());
    EXPECT_EQ(catalog.DisplayName(CatalogKind::Theme, "windows-default"), "Windows");
    EXPECT_EQ(catalog.DisplayName(CatalogKind::Theme, "oled-black"), "OLED black");
    EXPECT_EQ(catalog.DisplayName(CatalogKind::Layout, "search-list"), "Search list");
    EXPECT_EQ(catalog.DisplayName(CatalogKind::Theme, "late-night"), "Late night");
    EXPECT_EQ(catalog.DisplayName(CatalogKind::Theme, "x1"), "Kingfisher");
    EXPECT_EQ(catalog.DisplayName(CatalogKind::Theme, "gone-away"), "Gone away") << "even when the file is gone";
}
