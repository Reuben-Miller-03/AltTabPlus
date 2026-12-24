#include <gtest/gtest.h>

#include "AltTabPlus.Customization/Profiles.h"

using namespace AltTabPlus;
using namespace AltTabPlus::Customization;
using Settings::Json;

namespace
{
    class ProfilesTest : public ::testing::Test
    {
    protected:
        void SetUp() override { Settings::RegisterCoreSettings(registry); }

        ProfilesDocument Parse(const Json& json, std::vector<Settings::ValidationIssue>* issues = nullptr)
        {
            return ParseProfiles(json, registry, issues);
        }

        static SystemConditions At(int hour, int minute = 0)
        {
            SystemConditions conditions;
            conditions.minuteOfDay = hour * 60 + minute;
            return conditions;
        }

        Settings::SettingsRegistry registry;
    };
}

TEST_F(ProfilesTest, ReadsSettingsAndConditionsAndWritesThemBack)
{
    const Json json = {{"profiles",
                        {{{"name", "Night"},
                          {"settings", {{"appearance", {{"theme", "oled-black"}}}}},
                          {"when", {{"time", {{"from", "22:00"}, {"to", "07:00"}}}, {"power", "battery"}}}},
                         {{"name", "Docked"}, {"when", {{"monitors", {{"min", 2}}}}}},
                         {{"name", "Manual"}, {"settings", {{"appearance", {{"layout", "search-list"}}}}}}}}};
    std::vector<Settings::ValidationIssue> issues;
    const ProfilesDocument document = Parse(json, &issues);
    EXPECT_TRUE(issues.empty()) << issues.front().path << " " << issues.front().message;
    ASSERT_EQ(document.profiles.size(), 3u);
    ASSERT_TRUE(document.profiles[0].when);
    EXPECT_EQ(document.profiles[0].when->fromMinute, 22 * 60);
    EXPECT_EQ(document.profiles[0].when->onBattery, true);
    EXPECT_EQ(document.profiles[1].when->minMonitors, 2);
    EXPECT_FALSE(document.profiles[2].when) << "manual only";

    const ProfilesDocument again = Parse(ProfilesToJson(document));
    ASSERT_EQ(again.profiles.size(), 3u);
    EXPECT_EQ(again.profiles[0].when->toMinute, 7 * 60);
    EXPECT_EQ(again.profiles[0].settings["appearance"]["theme"], "oled-black");
}

TEST_F(ProfilesTest, BadSettingsAndTimesAreReportedAndDropped)
{
    std::vector<Settings::ValidationIssue> issues;
    const ProfilesDocument document =
        Parse(Json{{"profiles",
                    {{{"name", "Broken"},
                      {"settings", {{"appearance", {{"colorMode", "purple"}, {"theme", "dark"}}}}},
                      {"when", {{"time", {{"from", "25:00"}, {"to", "07:00"}}}, {"busy", true}}}},
                     {{"settings", Json::object()}}}}},
              &issues);
    ASSERT_EQ(document.profiles.size(), 1u) << "a profile without a name is skipped";
    const auto& profile = document.profiles[0];
    EXPECT_FALSE(profile.settings["appearance"].contains("colorMode"));
    EXPECT_EQ(profile.settings["appearance"]["theme"], "dark");
    ASSERT_TRUE(profile.when);
    EXPECT_FALSE(profile.when->fromMinute);
    EXPECT_EQ(profile.when->busy, true);
    EXPECT_GE(issues.size(), 3u);
}

TEST_F(ProfilesTest, ConditionsIncludingTimeWindowsPastMidnight)
{
    Profile::When night;
    night.fromMinute = 22 * 60;
    night.toMinute   = 7 * 60;
    EXPECT_TRUE(ConditionsHold(night, At(23)));
    EXPECT_TRUE(ConditionsHold(night, At(6, 59)));
    EXPECT_FALSE(ConditionsHold(night, At(7)));
    EXPECT_FALSE(ConditionsHold(night, At(12)));

    Profile::When work;
    work.fromMinute = 9 * 60;
    work.toMinute   = 17 * 60;
    EXPECT_TRUE(ConditionsHold(work, At(9)));
    EXPECT_FALSE(ConditionsHold(work, At(17)));

    Profile::When docked;
    docked.minMonitors          = 2;
    SystemConditions conditions = At(12);
    EXPECT_FALSE(ConditionsHold(docked, conditions));
    conditions.monitors = 3;
    EXPECT_TRUE(ConditionsHold(docked, conditions));

    Profile::When gaming;
    gaming.app                   = "*game*.exe";
    conditions.foregroundProcess = L"MyGAME64.exe";
    EXPECT_TRUE(ConditionsHold(gaming, conditions));
    conditions.foregroundProcess = L"code.exe";
    EXPECT_FALSE(ConditionsHold(gaming, conditions));
}

TEST_F(ProfilesTest, ChosenProfileWinsElseFirstAutomaticOneThatHolds)
{
    const ProfilesDocument document = Parse(Json{{"profiles",
                                                  {{{"name", "Battery"}, {"when", {{"power", "battery"}}}},
                                                   {{"name", "Busy"}, {"when", {{"busy", true}}}},
                                                   {{"name", "Manual"}}}}});
    SystemConditions conditions;
    EXPECT_EQ(ChooseProfile(document, conditions), nullptr);
    conditions.busy      = true;
    conditions.onBattery = true;
    EXPECT_EQ(ChooseProfile(document, conditions)->name, "Battery") << "first match";
    EXPECT_EQ(ChooseProfile(document, conditions, "Manual")->name, "Manual");
    EXPECT_EQ(ChooseProfile(document, conditions, "Missing")->name, "Battery") << "unknown name: automatic";
}

TEST_F(ProfilesTest, TimeBoundariesAndForegroundUse)
{
    const ProfilesDocument document =
        Parse(Json{{"profiles",
                    {{{"name", "A"}, {"when", {{"time", {{"from", "22:00"}, {"to", "07:00"}}}}}},
                     {{"name", "B"}, {"when", {{"time", {{"from", "07:00"}, {"to", "09:30"}}}, {"app", "x.exe"}}}}}}});
    EXPECT_EQ(TimeBoundaries(document), (std::vector<int>{7 * 60, 9 * 60 + 30, 22 * 60}));
    EXPECT_TRUE(UsesForegroundApp(document));
    EXPECT_FALSE(UsesForegroundApp(ProfilesDocument{}));
}

TEST_F(ProfilesTest, MonitorThemeAndPostureConditions)
{
    const auto document = Parse(Json::parse(R"({"profiles": [
        {"name": "Office", "when": {"monitor": "*U3419W*"}},
        {"name": "Night", "when": {"theme": "dark"}},
        {"name": "Tablet", "when": {"posture": "tablet"}}]})"));
    ASSERT_EQ(document.profiles.size(), 3u);
    SystemConditions conditions = At(12);
    conditions.monitorNames     = {L"Generic PnP Monitor", L"DELL U3419W", L"\\\\?\\DISPLAY#DELA0F1#"};
    EXPECT_TRUE(ConditionsHold(*document.profiles[0].when, conditions));
    conditions.monitorNames = {L"LG ULTRAFINE"};
    EXPECT_FALSE(ConditionsHold(*document.profiles[0].when, conditions));
    conditions.darkMode = true;
    EXPECT_TRUE(ConditionsHold(*document.profiles[1].when, conditions));
    EXPECT_FALSE(ConditionsHold(*document.profiles[2].when, conditions));
    conditions.tablet = true;
    EXPECT_TRUE(ConditionsHold(*document.profiles[2].when, conditions));

    const auto again = Parse(ProfilesToJson(document));
    ASSERT_EQ(again.profiles.size(), 3u);
    EXPECT_EQ(again.profiles[0].when->monitor, "*U3419W*");
    EXPECT_EQ(again.profiles[1].when->darkMode, true);
    EXPECT_EQ(again.profiles[2].when->tablet, true);
}

TEST_F(ProfilesTest, TestNowSaysWhoWinsAndWhy)
{
    const auto document         = Parse(Json::parse(R"({"profiles": [
        {"name": "Evening", "when": {"time": {"from": "18:00", "to": "23:00"}, "power": "battery"}},
        {"name": "Docked", "when": {"monitors": {"min": 2}}},
        {"name": "Also docked", "when": {"monitors": {"min": 2}}},
        {"name": "Manual"}]})"));
    SystemConditions conditions = At(12);
    conditions.monitors         = 2;
    const auto verdicts         = TestProfiles(document, conditions);
    ASSERT_EQ(verdicts.size(), 4u);
    EXPECT_FALSE(verdicts[0].holds);
    EXPECT_EQ(verdicts[0].failing, (std::vector<std::string>{"power", "time"}));
    EXPECT_TRUE(verdicts[1].wins);
    EXPECT_TRUE(verdicts[2].holds);
    EXPECT_FALSE(verdicts[2].wins) << "an earlier profile wins";
    EXPECT_FALSE(verdicts[3].automatic);

    const auto chosen = TestProfiles(document, conditions, "Manual");
    EXPECT_TRUE(chosen[3].wins);
    EXPECT_TRUE(chosen[3].chosen);
    EXPECT_FALSE(chosen[1].wins);
}

TEST_F(ProfilesTest, MonitorOverridesGiveAMonitorItsLayout)
{
    std::vector<Settings::ValidationIssue> issues;
    const auto document = Parse(Json::parse(R"({"profiles": [{"name": "Office", "monitorOverrides": [
        {"match": {"monitor": "*U3419W*"}, "settings": {"appearance": {"layout": "row", "theme": "nord"}}},
        {"match": {"monitor": "*"}, "settings": {}}]}]})"),
                                &issues);
    ASSERT_EQ(document.profiles.size(), 1u);
    ASSERT_EQ(document.profiles[0].monitorOverrides.size(), 1u) << "the second has no layout";
    EXPECT_EQ(document.profiles[0].monitorOverrides[0].monitor, "*U3419W*");
    EXPECT_EQ(document.profiles[0].monitorOverrides[0].layout, "row");
    const bool warnedAboutTheme = std::any_of(issues.begin(), issues.end(), [](const auto& issue)
                                              { return issue.path.ends_with("/appearance/theme"); });
    EXPECT_TRUE(warnedAboutTheme) << "only the layout differs per monitor for now";
    const auto again = Parse(ProfilesToJson(document));
    ASSERT_EQ(again.profiles[0].monitorOverrides.size(), 1u);
    EXPECT_EQ(again.profiles[0].monitorOverrides[0].layout, "row");
}

TEST(WildcardMatch, IsCaseInsensitive)
{
    EXPECT_TRUE(WildcardMatch(L"*u3419w*", L"DELL U3419W"));
    EXPECT_FALSE(WildcardMatch(L"*u3419w", L"DELL U3419W (2)"));
    EXPECT_TRUE(WildcardMatch(L"DELL ?3419W", L"dell u3419w"));
}
