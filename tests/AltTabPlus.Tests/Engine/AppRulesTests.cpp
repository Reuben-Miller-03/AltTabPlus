#include <gtest/gtest.h>

#include "AltTabPlus.Engine/AppRules.h"
#include "AltTabPlus.Settings/Json.h"

using namespace AltTabPlus;
using namespace AltTabPlus::Engine;
using Customization::AppRule;
using Customization::RulesDocument;
using Settings::Json;
using WindowModel::WindowInfo;

namespace
{
    WindowInfo Window(const wchar_t* process, const wchar_t* title = L"Untitled")
    {
        WindowInfo info;
        info.processName = process;
        info.exePath     = std::wstring(L"C:\\Apps\\") + process;
        info.title       = title;
        return info;
    }

    AppRule Rule(const char* process)
    {
        AppRule rule;
        rule.match.process = process;
        return rule;
    }
}

TEST(RulesFile, ReadsAndWritesEveryAction)
{
    const Json json = {{"version", 1},
                       {"rules",
                        {{{"name", "Browsers"},
                          {"match", {{"process", "*fox.exe"}, {"title", "Mozilla"}}},
                          {"pin", true},
                          {"group", "Web"},
                          {"displayName", "Fox"},
                          {"icon", "C:\\icons\\fox.ico"},
                          {"accent", "#FF8800"},
                          {"position", 2}},
                         {{"match", {{"class", "Chrome_WidgetWin_1"}}}, {"hide", true}, {"enabled", false}}}}};
    std::vector<Settings::ValidationIssue> issues;
    const RulesDocument document = Customization::ParseRules(json, &issues);
    EXPECT_TRUE(issues.empty());
    ASSERT_EQ(document.rules.size(), 2u);
    EXPECT_EQ(document.rules[0].match.process, "*fox.exe");
    EXPECT_EQ(document.rules[0].position, 2);
    EXPECT_FALSE(document.rules[1].enabled);
    EXPECT_EQ(document.rules[1].match.windowClass, "Chrome_WidgetWin_1");

    const RulesDocument again = Customization::ParseRules(Customization::RulesToJson(document));
    ASSERT_EQ(again.rules.size(), 2u);
    EXPECT_EQ(again.rules[0].accent, "#FF8800");
    EXPECT_EQ(again.rules[0].displayName, "Fox");
    EXPECT_TRUE(again.rules[1].hide);
}

TEST(RulesFile, ReportsMistakes)
{
    std::vector<Settings::ValidationIssue> issues;
    const auto document = Customization::ParseRules(
        Json{{"rules", {{{"hide", true}}, {{"match", {{"process", "a.exe"}}}, {"accent", "orange"}}}}}, &issues);
    ASSERT_EQ(document.rules.size(), 2u);
    EXPECT_FALSE(document.rules[0].enabled) << "a rule for every window is switched off";
    EXPECT_TRUE(document.rules[1].accent.empty());
    EXPECT_EQ(issues.size(), 2u);
}

TEST(AppRules, FirstMatchingRuleWinsForEachAction)
{
    RulesDocument document;
    AppRule name     = Rule("code.exe");
    name.displayName = "VS Code";
    AppRule both     = Rule("*.exe");
    both.displayName = "Something";
    both.accent      = "#102030";
    both.pin         = true;
    AppRule off      = Rule("code.exe");
    off.enabled      = false;
    off.hide         = true;
    document.rules   = {name, both, off};

    const auto rules       = AppRules::Compile(document);
    const RuleEffects code = rules->For(Window(L"code.exe"));
    EXPECT_EQ(code.displayName, L"VS Code");
    ASSERT_TRUE(code.accent);
    EXPECT_EQ(code.accent->g, 0x20);
    EXPECT_TRUE(code.pin);
    EXPECT_FALSE(code.hide) << "disabled rules do nothing";
    EXPECT_EQ(rules->For(Window(L"notepad.exe")).displayName, L"Something");
    EXPECT_FALSE(rules->Hides(Window(L"code.exe")));
}

TEST(AppRules, TitleRegexAndHiding)
{
    RulesDocument document;
    AppRule rule     = Rule("teams.exe");
    rule.match.title = "^Notification";
    rule.hide        = true;
    document.rules   = {rule};
    const auto rules = AppRules::Compile(document);
    EXPECT_TRUE(rules->Hides(Window(L"Teams.exe", L"Notification - Teams")));
    EXPECT_FALSE(rules->Hides(Window(L"Teams.exe", L"Chat | Teams")));
}

TEST(AppRules, PassAltTabNeedsAPlainProcessName)
{
    RulesDocument document;
    AppRule game    = Rule("game.exe");
    game.passAltTab = true;
    AppRule wild    = Rule("*.exe");
    wild.passAltTab = true;
    document.rules  = {game, wild};
    std::vector<Settings::ValidationIssue> issues;
    const auto rules = AppRules::Compile(document, &issues);
    EXPECT_EQ(rules->PassAltTabProcesses(), std::vector<std::wstring>{L"game.exe"});
    EXPECT_EQ(issues.size(), 1u);
}

TEST(AppRules, BadRegexIsReportedAndSkipped)
{
    RulesDocument document;
    AppRule rule     = Rule("a.exe");
    rule.match.title = "([";
    rule.hide        = true;
    document.rules   = {rule};
    std::vector<Settings::ValidationIssue> issues;
    const auto rules = AppRules::Compile(document, &issues);
    EXPECT_TRUE(rules->Empty());
    EXPECT_EQ(issues.size(), 1u);
}
