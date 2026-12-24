#include <gtest/gtest.h>

#include <Windows.h>

#include <dwmapi.h>

#include <fstream>
#include <set>
#include <string>

#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Common/Zip.h"
#include "AltTabPlus.Engine/Diagnostics.h"
#include "../TestHelpers.h"
#include "../WindowModel/FakeWindowSystem.h"

using namespace AltTabPlus::Engine;
using AltTabPlus::Customization::AppRule;
using AltTabPlus::Customization::RulesDocument;
using AltTabPlus::Tests::FakeWindowSystem;
using AltTabPlus::Tests::TempDirectory;

namespace
{
    std::shared_ptr<const AppRules> Rules(std::vector<AppRule> rules)
    {
        RulesDocument document;
        document.rules = std::move(rules);
        return AppRules::Compile(document);
    }

    AppRule Rule(const char* name, const char* process, bool hide, bool alwaysShow)
    {
        AppRule rule;
        rule.name          = name;
        rule.match.process = process;
        rule.hide          = hide;
        rule.alwaysShow    = alwaysShow;
        return rule;
    }
}

class DiagnosticsTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        windows.SetProcess(100, {true, L"C:\\Apps\\paint.exe", false, L""});
        windows.SetProcess(200, {false, L"", true, L""}); // elevated: unreadable
    }
    WindowDiagnosis Diagnose(HWND hwnd, const AppRules* rules = nullptr, bool otherDesktop = false)
    {
        return DiagnoseWindow(windows, hwnd, options, rules, otherDesktop);
    }
    FakeWindowSystem windows;
    AltTabPlus::WindowModel::EligibilityOptions options;
};

// Every reason has its own explanation.
TEST_F(DiagnosticsTest, EveryReasonHasAnExplanation)
{
    std::set<std::wstring> seen;
    for (int r = 0; r <= static_cast<int>(ListingReason::HiddenByRule); ++r)
    {
        WindowDiagnosis d;
        d.reason        = static_cast<ListingReason>(r);
        d.ruleName      = L"No games";
        const auto text = Explain(d);
        EXPECT_FALSE(text.empty()) << r;
        EXPECT_TRUE(seen.insert(text).second) << "reason " << r << " shares its text with another";
        EXPECT_NE(ToString(d.reason), "unknown");
    }
}

TEST_F(DiagnosticsTest, ExplainsWindowsRules)
{
    const HWND normal = windows.Add({.title = L"Canvas"});
    EXPECT_EQ(Diagnose(normal).reason, ListingReason::Listed);
    EXPECT_EQ(Diagnose(normal).processName, L"paint.exe");

    const HWND tool          = windows.Add({.title = L"Brushes", .exStyle = WS_EX_TOOLWINDOW});
    const auto toolDiagnosis = Diagnose(tool);
    EXPECT_EQ(toolDiagnosis.reason, ListingReason::ToolWindow);
    EXPECT_TRUE(toolDiagnosis.CanFixWithRule());
    EXPECT_NE(Explain(toolDiagnosis).find(L"tool window"), std::wstring::npos);

    const HWND hidden = windows.Add({.title = L"Hidden", .visible = false});
    EXPECT_EQ(Diagnose(hidden).reason, ListingReason::NotVisible);
    EXPECT_FALSE(Diagnose(hidden).CanFixWithRule());

    const HWND untitled = windows.Add({.title = L""});
    EXPECT_EQ(Diagnose(untitled).reason, ListingReason::Untitled);
}

TEST_F(DiagnosticsTest, CloakedOnAnotherDesktopSaysSo)
{
    const HWND cloaked = windows.Add({.title = L"Elsewhere", .cloak = DWM_CLOAKED_SHELL});
    EXPECT_EQ(Diagnose(cloaked, nullptr, true).reason, ListingReason::OtherDesktop);
    EXPECT_EQ(Diagnose(cloaked, nullptr, false).reason, ListingReason::Cloaked);
}

TEST_F(DiagnosticsTest, RulesHideAndAlwaysShow)
{
    const HWND normal = windows.Add({.title = L"Canvas"});
    const HWND tool   = windows.Add({.title = L"Brushes", .exStyle = WS_EX_TOOLWINDOW});
    const auto hide   = Rules({Rule("No paint", "paint.exe", true, false)});
    const auto shown  = Diagnose(normal, hide.get());
    EXPECT_EQ(shown.reason, ListingReason::HiddenByRule);
    EXPECT_EQ(shown.ruleName, L"No paint");
    EXPECT_NE(Explain(shown).find(L"No paint"), std::wstring::npos);

    const auto show = Rules({Rule("Palettes", "paint.exe", false, true)});
    const auto d    = Diagnose(tool, show.get());
    EXPECT_EQ(d.reason, ListingReason::ListedByRule);
    EXPECT_TRUE(d.IsListed());
}

TEST_F(DiagnosticsTest, TheAlwaysShowFixListsTheWindow)
{
    const HWND tool = windows.Add({.title = L"Brushes", .className = L"PaletteWnd", .exStyle = WS_EX_TOOLWINDOW});
    const auto fix  = AlwaysShowRuleFor(Diagnose(tool));
    EXPECT_TRUE(fix.alwaysShow);
    EXPECT_EQ(fix.match.process, "paint.exe");
    EXPECT_EQ(fix.match.windowClass, "PaletteWnd");
    const auto rules = Rules({fix});
    EXPECT_EQ(Diagnose(tool, rules.get()).reason, ListingReason::ListedByRule);
}

TEST_F(DiagnosticsTest, UnreadableProcessesFallBackToTheClass)
{
    const HWND admin = windows.Add({.title = L"", .className = L"AdminTool", .pid = 200});
    const auto d     = Diagnose(admin);
    EXPECT_TRUE(d.processUnreadable);
    EXPECT_EQ(DisplayLabel(d), L"AdminTool") << "never an empty name";
    EXPECT_EQ(AlwaysShowRuleFor(d).match.process, "");
    EXPECT_EQ(AlwaysShowRuleFor(d).match.windowClass, "AdminTool");
}

// ---- Report --------------------------------------------------------------------------------------

TEST(DiagnosticReport, NeverContainsATitleUnlessAsked)
{
    TempDirectory settings;
    TempDirectory local;
    std::filesystem::create_directories(local.Path() / L"logs");
    std::ofstream(local.Path() / L"logs" / L"AltTabPlus.log") << "Switched to Secret Plans.docx - Word\n";
    std::ofstream(settings.Path() / L"settings.json") << "{\"version\": 1}";
    std::ofstream(settings.Path() / L"rules.json") << "{\"rules\": [{\"match\": {\"title\": \"Secret Plans\"}}]}";

    WindowDiagnosis window;
    window.title     = L"Secret Plans.docx - Word";
    window.className = L"OpusApp";
    AltTabPlus::Settings::Json diagnostics;
    diagnostics["windows"] = DiagnosesToJson({window}, false);

    const std::vector<std::wstring> titles = {window.title, L"Secret Plans"};
    const auto plan                        = PlanReport(settings.Path(), local.Path(), diagnostics, {});
    std::vector<std::string> names;
    for (const auto& file : plan)
        names.push_back(file.nameInZip);
    EXPECT_EQ(names,
              (std::vector<std::string>{"logs/AltTabPlus.log", "settings.json", "rules.json", "diagnostics.json"}));

    const auto zip = local.Path() / L"report.zip";
    ASSERT_TRUE(WriteReport(zip, plan, {}, titles));
    const auto entries = AltTabPlus::Common::ReadZip(zip);
    ASSERT_TRUE(entries);
    ASSERT_EQ(entries->size(), 4u);
    for (const auto& entry : *entries)
    {
        const std::string text(entry.data.begin(), entry.data.end());
        EXPECT_EQ(text.find("Secret Plans"), std::string::npos) << entry.name;
    }
    const std::string log((*entries)[0].data.begin(), (*entries)[0].data.end());
    EXPECT_NE(log.find(AltTabPlus::Common::ToUtf8(HashTitle(window.title))), std::string::npos)
        << "replaced by its hash, so lines can still be matched up";

    ASSERT_TRUE(WriteReport(zip, PlanReport(settings.Path(), local.Path(), DiagnosesToJson({window}, true), {}),
                            {.includeTitles = true}, titles));
    const auto withTitles = AltTabPlus::Common::ReadZip(zip);
    const std::string logWithTitles((*withTitles)[0].data.begin(), (*withTitles)[0].data.end());
    EXPECT_NE(logWithTitles.find("Secret Plans.docx"), std::string::npos);
}

TEST(DiagnosticReport, CrashDumpOnlyWhenTicked)
{
    TempDirectory settings;
    TempDirectory local;
    std::filesystem::create_directories(local.Path() / L"crashes");
    std::ofstream(local.Path() / L"crashes" / L"old.dmp") << "old";
    std::ofstream(local.Path() / L"crashes" / L"new.dmp") << "new";
    std::filesystem::last_write_time(local.Path() / L"crashes" / L"old.dmp",
                                     std::filesystem::file_time_type::clock::now() - std::chrono::hours(1));
    EXPECT_EQ(PlanReport(settings.Path(), local.Path(), {}, {}).size(), 1u) << "only diagnostics.json";
    const auto plan = PlanReport(settings.Path(), local.Path(), {}, {.includeCrashDump = true});
    ASSERT_EQ(plan.size(), 2u);
    EXPECT_EQ(plan[1].nameInZip, "crashes/new.dmp");
}

TEST(Zip, RoundTripsAndChecksCrc)
{
    TempDirectory folder;
    const auto path                                   = folder.Path() / L"a.zip";
    std::vector<AltTabPlus::Common::ZipEntry> entries = {
        {"a.txt", {'h', 'i'}}, {"dir/b.bin", {0, 1, 2, 255}}, {"empty", {}}};
    ASSERT_TRUE(AltTabPlus::Common::WriteZip(path, entries));
    const auto read = AltTabPlus::Common::ReadZip(path);
    ASSERT_TRUE(read);
    ASSERT_EQ(read->size(), 3u);
    for (std::size_t i = 0; i < entries.size(); ++i)
    {
        EXPECT_EQ((*read)[i].name, entries[i].name);
        EXPECT_EQ((*read)[i].data, entries[i].data);
    }
    const std::string known = "The quick brown fox jumps over the lazy dog";
    EXPECT_EQ(AltTabPlus::Common::Crc32(reinterpret_cast<const std::uint8_t*>(known.data()), known.size()),
              0x414FA339u);
}
