#include <gtest/gtest.h>

#include "AltTabPlus.Customization/Presets.h"

using namespace AltTabPlus::Customization;
using AltTabPlus::Settings::Json;
using AltTabPlus::Settings::ValidationIssue;

TEST(Presets, ReadsEveryField)
{
    const auto json = Json::parse(R"({
        "version": 1,
        "presets": [
            {"name": "tabs", "displayName": "Browser tabs", "layout": "search-list", "theme": "nord",
             "scope": "tabs", "filter": {"currentMonitor": true, "currentDesktop": true, "currentApp": true,
             "ruleGroup": "Work"}, "sort": "title"},
            {"name": "plain"}
        ]})");
    std::vector<ValidationIssue> issues;
    const auto document = ParsePresets(json, &issues);
    EXPECT_TRUE(issues.empty());
    ASSERT_EQ(document.presets.size(), 2u);
    const auto& tabs = document.presets[0];
    EXPECT_EQ(tabs.displayName, "Browser tabs");
    EXPECT_EQ(tabs.layout, "search-list");
    EXPECT_EQ(tabs.theme, "nord");
    EXPECT_EQ(tabs.scope, PresetScope::Tabs);
    EXPECT_TRUE(tabs.currentMonitor && tabs.currentDesktop && tabs.currentApp);
    EXPECT_EQ(tabs.ruleGroup, "Work");
    EXPECT_EQ(tabs.sort, "title");
    EXPECT_EQ(document.presets[1].scope, PresetScope::WindowsAndTabs);
    EXPECT_EQ(document.Find("plain"), &document.presets[1]);
    EXPECT_EQ(document.Find("nope"), nullptr);
}

TEST(Presets, SkipsBadNamesAndDuplicates)
{
    const auto json = Json::parse(R"({"presets": [
        {"name": "ok"}, {"name": "has space"}, {}, {"name": "ok"}, 4, {"name": "x", "scope": "everything"}]})");
    std::vector<ValidationIssue> issues;
    const auto document = ParsePresets(json, &issues);
    ASSERT_EQ(document.presets.size(), 2u);
    EXPECT_EQ(document.presets[0].name, "ok");
    EXPECT_EQ(document.presets[1].name, "x");
    EXPECT_EQ(document.presets[1].scope, PresetScope::WindowsAndTabs) << "a bad scope keeps the default";
    EXPECT_GE(issues.size(), 5u);
}

TEST(Presets, RefusesUnknownSorts)
{
    std::vector<ValidationIssue> issues;
    const auto document = ParsePresets(Json::parse(R"({"presets": [{"name": "a", "sort": "random"}]})"), &issues);
    ASSERT_EQ(document.presets.size(), 1u);
    EXPECT_EQ(document.presets[0].sort, "");
    EXPECT_FALSE(issues.empty());
}

TEST(Presets, RoundTripsThroughJson)
{
    PresetsDocument document;
    SwitcherPreset a;
    a.name           = "wall";
    a.displayName    = "Every desktop";
    a.layout         = "preview-wall";
    a.scope          = PresetScope::Windows;
    a.currentMonitor = true;
    a.ruleGroup      = "Work";
    a.sort           = "desktop";
    SwitcherPreset b;
    b.name           = "apps";
    b.scope          = PresetScope::Apps;
    document.presets = {a, b};
    std::vector<ValidationIssue> issues;
    const auto again = ParsePresets(PresetsToJson(document), &issues);
    EXPECT_TRUE(issues.empty());
    EXPECT_EQ(again.presets, document.presets);
}

TEST(Presets, NamesAreSafeInCommandIds)
{
    EXPECT_TRUE(IsValidPresetName("browser-tabs_2.0"));
    EXPECT_FALSE(IsValidPresetName(""));
    EXPECT_FALSE(IsValidPresetName("a:b"));
    EXPECT_FALSE(IsValidPresetName(std::string(41, 'a')));
}
