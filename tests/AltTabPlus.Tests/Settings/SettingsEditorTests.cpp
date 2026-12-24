#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>

#include "AltTabPlus.Common/Assert.h"
#include "AltTabPlus.Settings/SettingsEditor.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Settings;
using AltTabPlus::Tests::TempDirectory;

namespace
{
    SettingsRegistry Core()
    {
        SettingsRegistry registry;
        RegisterCoreSettings(registry);
        return registry;
    }

    ConfigFile::Options FileIn(const TempDirectory& folder, const SettingsRegistry& registry)
    {
        ConfigFile::Options options;
        options.path     = folder.Path() / "settings.json";
        options.validate = [&registry](const Json& document) { return registry.Validate(document); };
        return options;
    }

    Json Reload(const TempDirectory& folder, const SettingsRegistry& registry)
    {
        ConfigFile file(FileIn(folder, registry));
        return SettingsValues(registry, file.Load().document).ChangedValues();
    }

    const SettingsPage* Subpage(const std::vector<SettingsPage>& pages, std::string_view page, std::string_view name)
    {
        for (const auto& candidate : pages)
        {
            if (candidate.title != page)
                continue;
            for (const auto& subpage : candidate.subpages)
            {
                if (subpage.title == name)
                    return &subpage;
            }
        }
        return nullptr;
    }
}

TEST(SettingsPages, FollowThePlanOrderWithAdvancedUnderMoreOptions)
{
    const auto registry = Core();
    const auto pages    = BuildPages(registry);
    ASSERT_FALSE(pages.empty());
    std::vector<std::string> titles;
    for (const auto& page : pages)
        titles.push_back(page.title);
    EXPECT_EQ(titles, (std::vector<std::string>{"Switching", "Appearance", "Keyboard & mouse", "Search & tabs",
                                                "Apps & games", "Profiles", "System"}));
    std::size_t everyday = 0, advanced = 0, nested = 0;
    std::vector<const SettingsPage*> all;
    for (const auto& page : pages)
    {
        all.push_back(&page);
        for (const auto& subpage : page.subpages)
            all.push_back(&subpage);
    }
    for (const auto* pointer : all)
    {
        const auto& page = *pointer;
        for (const auto* setting : page.settings)
            EXPECT_FALSE(setting->advanced) << setting->key;
        for (const auto* setting : page.advanced)
            EXPECT_TRUE(setting->advanced) << setting->key;
        for (const auto* setting : page.nested)
            EXPECT_FALSE(setting->parent.empty()) << setting->key;
        everyday += page.settings.size();
        advanced += page.advanced.size();
        nested += page.nested.size();
    }
    EXPECT_EQ(everyday + advanced + nested, registry.All().size()) << "every setting is on some page";
    EXPECT_GT(advanced, 0u);
    EXPECT_GT(nested, 0u);
}

TEST(SettingsPages, NestedSettingsAreFoundUnderTheirParent)
{
    const auto registry = Core();
    const auto pages    = BuildPages(registry);
    const auto mouse =
        std::find_if(pages.begin(), pages.end(), [](const auto& p) { return p.title == "Keyboard & mouse"; });
    ASSERT_NE(mouse, pages.end());
    const auto children = mouse->ChildrenOf("mouse.hoverSelect");
    ASSERT_EQ(children.size(), 1u);
    EXPECT_EQ(children[0]->key, "mouse.hoverDelayMs");
    for (const auto* setting : mouse->settings)
        EXPECT_NE(setting->key, "mouse.hoverDelayMs") << "shown once, inside its parent";
    // Search still finds it.
    const auto found = SearchSettings(registry, "mouse.hoverDelay");
    EXPECT_NE(std::find(found.begin(), found.end(), children[0]), found.end());
}

TEST(SettingsPages, SubpagesHoldTheirSettings)
{
    const auto registry = Core();
    const auto pages    = BuildPages(registry);
    for (const auto& page : pages)
    {
        EXPECT_FALSE(page.settings.empty()) << page.title << " is more than a list of links";
        for (const auto& subpage : page.subpages)
        {
            EXPECT_TRUE(subpage.after.empty() || registry.Find(subpage.after)) << subpage.title;
            EXPECT_FALSE(subpage.description.empty()) << subpage.title;
            EXPECT_NE(SettingIconGlyph(subpage.icon), 0) << subpage.title;
            EXPECT_TRUE(subpage.subpages.empty()) << "one level only";
        }
    }
    // A section the window builds itself still gets its page.
    EXPECT_NE(Subpage(pages, "Keyboard & mouse", "All shortcuts"), nullptr);

    const auto* scripts = registry.Find("automation.enabled");
    ASSERT_NE(scripts, nullptr);
    const auto [page, subpage] = FindPageOf(pages, *scripts);
    ASSERT_LT(page, pages.size());
    EXPECT_EQ(pages[page].title, "System");
    ASSERT_TRUE(subpage.has_value());
    EXPECT_EQ(pages[page].subpages[*subpage].title, "Advanced");
    const auto [general, none] = FindPageOf(pages, *registry.Find("switcher.sort"));
    EXPECT_EQ(pages[general].title, "Switching");
    EXPECT_FALSE(none.has_value());
    // Search finds a setting by its sub-page's name too.
    const auto found = SearchSettings(registry, "ranking");
    EXPECT_NE(std::find(found.begin(), found.end(), registry.Find("search.ranking.frequency")), found.end());
}

TEST(SettingsPages, AreFewAndEachSectionIsInOnePiece)
{
    const auto registry = Core();
    const auto pages    = BuildPages(registry);
    EXPECT_LE(pages.size(), 7u) << "the settings window stays short";
    std::vector<const SettingsPage*> all;
    for (const auto& page : pages)
    {
        all.push_back(&page);
        for (const auto& subpage : page.subpages)
            all.push_back(&subpage);
    }
    for (const auto* pointer : all)
    {
        const auto& page = *pointer;
        // Sections are declared together, so each heading is shown once per page.
        std::vector<std::string> seen;
        std::string last = "";
        for (const auto* setting : page.settings)
        {
            if (setting->section == last)
                continue;
            EXPECT_EQ(std::find(seen.begin(), seen.end(), setting->section), seen.end())
                << page.title << ": section \"" << setting->section << "\" is split";
            seen.push_back(setting->section);
            last = setting->section;
        }
    }
}

TEST(SettingsPages, ChoicesHavePlainLabels)
{
    const auto registry = Core();
    const auto* tabs    = registry.Find("tabs.mode");
    ASSERT_NE(tabs, nullptr);
    EXPECT_EQ(EnumLabel(*tabs, 0), "Use Windows setting");
    const auto* level = registry.Find("logging.level");
    ASSERT_NE(level, nullptr);
    EXPECT_EQ(EnumLabel(*level, 2), "Normal");
    SettingDefinition corner{.key = "x", .type = SettingType::Enum, .enumValues = {"bottomLeft"}};
    EXPECT_EQ(EnumLabel(corner, 0), "Bottom left");
    EXPECT_EQ(EnumLabel(corner, 5), "");

    SettingsRegistry bad;
    SettingDefinition mismatched{.key          = "a.b",
                                 .type         = SettingType::Enum,
                                 .defaultValue = "one",
                                 .enumValues   = {"one", "two"},
                                 .enumLabels   = {"One"},
                                 .displayName  = "A",
                                 .category     = "General"};
    const auto previous = AltTabPlus::Common::SetAssertionHandler([](const AltTabPlus::Common::AssertionFailure&) {});
    EXPECT_FALSE(bad.Add(mismatched)) << "one label per value";
    AltTabPlus::Common::SetAssertionHandler(previous);
}

TEST(SettingsSearch, FindsByNameDescriptionOrKeyIncludingAdvanced)
{
    const auto registry = Core();
    const auto byName   = SearchSettings(registry, "wait before SELECTING");
    ASSERT_EQ(byName.size(), 1u);
    EXPECT_EQ(byName[0]->key, "mouse.hoverDelayMs");
    EXPECT_FALSE(byName[0]->parent.empty()) << "search reaches settings inside another's card";
    const auto advanced = SearchSettings(registry, "been left open");
    ASSERT_EQ(advanced.size(), 1u);
    EXPECT_TRUE(advanced[0]->advanced) << "search reaches advanced settings";
    EXPECT_EQ(SearchSettings(registry, "hover").size(), 2u) << "words match names and keys";
    EXPECT_FALSE(SearchSettings(registry, "switcher.showDelayMs").empty());
    EXPECT_TRUE(SearchSettings(registry, "no such thing").empty());
    EXPECT_TRUE(SearchSettings(registry, "   ").empty());
    const auto byLabel = SearchSettings(registry, "all tabs, by app");
    ASSERT_EQ(byLabel.size(), 1u) << "choices are searched too";
    EXPECT_EQ(byLabel[0]->key, "tabs.mode");
}

TEST(SettingsEditor, ChangesAreValidatedAndSavedAtOnce)
{
    TempDirectory folder;
    const auto registry = Core();
    ConfigFile file(FileIn(folder, registry));
    SettingsEditor editor(registry, file);

    EXPECT_TRUE(editor.Set("switcher.showDelayMs", 99999).has_value()) << "out of range: an error message";
    EXPECT_EQ(editor.Values().GetInt("switcher.showDelayMs"), 100);
    EXPECT_FALSE(editor.Set("switcher.showDelayMs", 50).has_value());
    EXPECT_EQ(Reload(folder, registry)["switcher"]["showDelayMs"], 50) << "saved straight away";
    EXPECT_TRUE(editor.Modified());
}

TEST(SettingsEditor, UndoAndRevertToSaved)
{
    TempDirectory folder;
    std::ofstream(folder.Path() / "settings.json") << R"({"version": 1, "appearance": {"theme": "nord"}})";
    const auto registry = Core();
    ConfigFile file(FileIn(folder, registry));
    SettingsEditor editor(registry, file);
    EXPECT_FALSE(editor.CanUndo());

    editor.Set("appearance.theme", "dark");
    editor.Set("appearance.layout", "compact");
    editor.Undo();
    EXPECT_EQ(editor.Values().GetString("appearance.layout"), "grid");
    EXPECT_EQ(editor.Values().GetString("appearance.theme"), "dark");

    editor.RevertToSaved();
    EXPECT_FALSE(editor.Modified());
    EXPECT_EQ(Reload(folder, registry)["appearance"]["theme"], "nord");
    editor.Undo(); // reverting can be undone too
    EXPECT_EQ(editor.Values().GetString("appearance.theme"), "dark");
}

TEST(SettingsEditor, ResetOnePageOrEverything)
{
    TempDirectory folder;
    const auto registry = Core();
    ConfigFile file(FileIn(folder, registry));
    SettingsEditor editor(registry, file);
    editor.Set("mouse.hoverSelect", true);
    editor.Set("mouse.hoverDelayMs", 900); // inside Select by hovering's card
    editor.Set("appearance.theme", "nord");

    const auto pages = BuildPages(registry);
    const auto mouse =
        std::find_if(pages.begin(), pages.end(), [](const auto& p) { return p.title == "Keyboard & mouse"; });
    ASSERT_NE(mouse, pages.end());
    editor.ResetPage(*mouse);
    EXPECT_FALSE(editor.Values().GetBool("mouse.hoverSelect"));
    EXPECT_EQ(editor.Values().GetInt("mouse.hoverDelayMs"), 250);
    EXPECT_EQ(editor.Values().GetString("appearance.theme"), "nord");

    editor.ResetAll();
    EXPECT_TRUE(editor.Values().ChangedValues().empty() || editor.Values().ChangedValues() == Json::object());
}

TEST(SettingsPages, TextIsShortAndPlain)
{
    const auto registry = Core();
    for (const auto& d : registry.All())
    {
        EXPECT_LE(d.displayName.size(), 48u) << d.key;
        EXPECT_LE(d.description.size(), 78u) << d.key << ": one line";
        EXPECT_EQ(d.displayName.find("(ms)"), std::string::npos) << d.key;
        EXPECT_EQ(d.description.find(".json"), std::string::npos) << d.key;
        EXPECT_EQ(d.displayName.find("not checked"), std::string::npos) << d.key;
        // Every card has an icon; what's inside one, or a tick box, has none.
        EXPECT_EQ(d.icon.empty(), !d.parent.empty() || !d.group.empty()) << d.key;
        if (d.control == SettingControl::Duration)
        {
            EXPECT_TRUE(std::any_of(d.presets.begin(), d.presets.end(),
                                    [&](const auto& p) { return p.value == d.defaultValue.get<int>(); }))
                << d.key << ": its default has a name";
            for (const auto& preset : d.presets)
                EXPECT_FALSE(registry.CheckValue(d, preset.value).has_value()) << d.key << " " << preset.label;
        }
    }
}

TEST(SettingsPages, GroupsAreInOnePiece)
{
    const auto registry = Core();
    ASSERT_EQ(registry.Groups().size(), 2u);
    for (const auto& group : registry.Groups())
    {
        std::vector<std::size_t> places;
        for (std::size_t i = 0; i < registry.All().size(); ++i)
        {
            if (registry.All()[i].group == group.name)
                places.push_back(i);
        }
        ASSERT_GE(places.size(), 2u) << group.name;
        EXPECT_EQ(places.back() - places.front() + 1, places.size()) << group.name << " is split";
    }
}

TEST(SettingsPages, SettingsThatDoNothingNowAreUnavailable)
{
    const auto registry = Core();
    SettingsValues values(registry, Json::object());
    const auto available = [&](const char* key) { return IsAvailable(registry, *registry.Find(key), values); };
    EXPECT_FALSE(available("mouse.hoverDelayMs")) << "its switch is off";
    values.Set("mouse.hoverSelect", true);
    EXPECT_TRUE(available("mouse.hoverDelayMs"));
    values.Set("tabs.mode", "grouped");
    EXPECT_TRUE(available("tabs.springLoadMs"));
    EXPECT_FALSE(available("tabs.recentCount")) << "for another choice";
    EXPECT_TRUE(available("windows.appIdentity")) << "also counts with one entry per app off";
    EXPECT_TRUE(available("switcher.sort"));
}

TEST(SettingsPages, FullscreenIsOneChoiceOverTwoSwitches)
{
    const auto registry = Core();
    SettingsValues values(registry, Json::object());
    EXPECT_EQ(FullscreenChoiceOf(values), FullscreenChoice::Windows) << "the default";
    for (const auto choice : {FullscreenChoice::LastWindow, FullscreenChoice::Switcher, FullscreenChoice::Windows})
    {
        for (const auto& [key, value] : FullscreenSettings(choice))
            EXPECT_FALSE(values.Set(key, value).has_value());
        EXPECT_EQ(FullscreenChoiceOf(values), choice);
    }
    EXPECT_TRUE(values.ChangedValues().empty()) << "back at the defaults";
    // Files from before the choice, with both on: game mode always won.
    values.Set("switcher.gameMode", true);
    values.Set("input.passThroughFullscreen", false);
    EXPECT_EQ(FullscreenChoiceOf(values), FullscreenChoice::LastWindow);
}

TEST(SettingsEditor, SeveralSettingsAreOneChange)
{
    TempDirectory folder;
    const auto registry = Core();
    ConfigFile file(FileIn(folder, registry));
    SettingsEditor editor(registry, file);
    EXPECT_FALSE(editor.SetMany(FullscreenSettings(FullscreenChoice::Windows)).has_value());
    EXPECT_FALSE(editor.CanUndo()) << "nothing changed";
    EXPECT_TRUE(editor.SetMany({{"switcher.gameMode", true}, {"switcher.showDelayMs", -5}}).has_value());
    EXPECT_FALSE(editor.Values().GetBool("switcher.gameMode")) << "all or nothing";
    EXPECT_FALSE(editor.SetMany(FullscreenSettings(FullscreenChoice::Switcher)).has_value());
    editor.SetMany({{"appearance.theme", "nord"}, {"appearance.layout", "compact"}});
    editor.Undo();
    EXPECT_EQ(editor.Values().GetString("appearance.theme"), "windows-default");
    EXPECT_EQ(editor.Values().GetString("appearance.layout"), "grid");
    EXPECT_EQ(FullscreenChoiceOf(editor.Values()), FullscreenChoice::Switcher);
}

TEST(SettingsEditor, RetiredSettingsAreDroppedQuietly)
{
    TempDirectory folder;
    std::ofstream(folder.Path() / "settings.json")
        << R"({"version": 1, "general": {"showAllSettings": true, "somethingNewer": 1}})";
    const auto registry = Core();
    ConfigFile file(FileIn(folder, registry));
    SettingsEditor editor(registry, file);
    ASSERT_EQ(editor.LoadIssues().size(), 1u) << "only the unknown one";
    editor.Set("appearance.theme", "nord");
    std::ifstream in(folder.Path() / "settings.json");
    const std::string text((std::istreambuf_iterator<char>(in)), {});
    EXPECT_EQ(text.find("showAllSettings"), std::string::npos);
    EXPECT_NE(text.find("somethingNewer"), std::string::npos) << "a newer version's setting is kept";
}
