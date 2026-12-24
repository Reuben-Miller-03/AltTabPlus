#include <gtest/gtest.h>

#include <algorithm>
#include <set>

#include "AltTabPlus.Common/Assert.h"
#include "AltTabPlus.Common/Assert.h"
#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Settings;
using AltTabPlus::Tests::TempDirectory;
using Severity = ValidationIssue::Severity;

namespace
{
    Json Parse(const char* text)
    {
        auto result = ParseJson(text);
        EXPECT_TRUE(result) << result.error;
        return result.value.value_or(Json());
    }

    class SettingsTest : public ::testing::Test
    {
    protected:
        void SetUp() override { RegisterCoreSettings(registry); }

        bool HasIssue(const std::vector<ValidationIssue>& issues, const std::string& path, Severity severity)
        {
            return std::any_of(issues.begin(), issues.end(),
                               [&](const auto& i) { return i.path == path && i.severity == severity; });
        }

        SettingsRegistry registry;
    };

    int g_assertions = 0;
    void CountAssertion(const AltTabPlus::Common::AssertionFailure&)
    {
        ++g_assertions;
    }
}

// ---- JSON helpers -------------------------------------------------------------------------

TEST(Json, ParsesWithComments)
{
    const Json value = Parse(R"({
        // a comment
        "a": 1, /* another */ "b": [true]
    })");
    EXPECT_EQ(value["a"], 1);
    EXPECT_EQ(value["b"][0], true);
}

TEST(Json, ReportsLineAndColumnOfErrors)
{
    const auto result = ParseJson("{\n  \"a\": 1,\n  \"b\": oops\n}");
    EXPECT_FALSE(result);
    EXPECT_EQ(result.line, 3);
    EXPECT_GE(result.column, 8);
    EXPECT_NE(result.error.find("Line 3"), std::string::npos) << result.error;
}

TEST(Json, KeepsKeyOrder)
{
    const Json value = Parse(R"({"z": 1, "a": 2, "m": 3})");
    EXPECT_EQ(DumpJson(value), "{\n  \"z\": 1,\n  \"a\": 2,\n  \"m\": 3\n}\n");
}

TEST(Json, AtomicWriteAndReadWithBom)
{
    TempDirectory temp;
    const auto path = temp.Path() / "nested" / "file.json";
    ASSERT_TRUE(WriteTextFileAtomic(path, "first"));
    ASSERT_TRUE(WriteTextFileAtomic(path, "\xEF\xBB\xBFsecond")); // replace, with a BOM
    EXPECT_EQ(ReadTextFile(path), "second") << "BOM stripped";
    EXPECT_FALSE(std::filesystem::exists(path.wstring() + L".tmp"));
    EXPECT_FALSE(ReadTextFile(temp.Path() / "missing.json").has_value());
}

TEST(Json, KeyToPointer)
{
    EXPECT_EQ(KeyToPointer("appearance.theme"), "/appearance/theme");
}

// ---- Registry -----------------------------------------------------------------------------

TEST_F(SettingsTest, CoreSettingsHaveValidDefaultsAndMetadata)
{
    EXPECT_GE(registry.All().size(), 10u);
    std::set<std::string> keys;
    for (const auto& definition : registry.All())
    {
        EXPECT_TRUE(keys.insert(definition.key).second) << definition.key;
        EXPECT_FALSE(definition.displayName.empty()) << definition.key;
        EXPECT_FALSE(definition.category.empty()) << definition.key;
        EXPECT_FALSE(registry.CheckValue(definition, definition.defaultValue).has_value()) << definition.key;
    }
    EXPECT_TRUE(registry.Validate(registry.Defaults()).empty());
}

TEST_F(SettingsTest, DefaultsAreNested)
{
    const Json defaults = registry.Defaults();
    EXPECT_EQ(defaults["appearance"]["theme"], "windows-default");
    EXPECT_EQ(defaults["switcher"]["showDelayMs"], 100);
}

TEST_F(SettingsTest, ValidationReportsPreciseErrors)
{
    const Json document = Parse(R"({
        "appearance": { "theme": 42, "colorMode": "purple" },
        "switcher": { "showDelayMs": 999, "stickyIdleTimeoutSeconds": 1.5 },
        "input": { "excludedProcesses": ["a.exe", 3] },
        "futureFeature": { "enabled": true }
    })");
    const auto issues   = registry.Validate(document);
    EXPECT_TRUE(HasIssue(issues, "/appearance/theme", Severity::Error));
    EXPECT_TRUE(HasIssue(issues, "/appearance/colorMode", Severity::Error));
    EXPECT_TRUE(HasIssue(issues, "/switcher/showDelayMs", Severity::Error));
    EXPECT_TRUE(HasIssue(issues, "/switcher/stickyIdleTimeoutSeconds", Severity::Error)) << "not a whole number";
    EXPECT_TRUE(HasIssue(issues, "/input/excludedProcesses", Severity::Error));
    EXPECT_TRUE(HasIssue(issues, "/futureFeature/enabled", Severity::Warning)) << "unknown keys only warn";

    const auto range =
        std::find_if(issues.begin(), issues.end(), [](const auto& i) { return i.path == "/switcher/showDelayMs"; });
    EXPECT_NE(range->message.find("at most 300"), std::string::npos) << range->message;
    const auto colour =
        std::find_if(issues.begin(), issues.end(), [](const auto& i) { return i.path == "/appearance/colorMode"; });
    EXPECT_NE(colour->message.find("\"dark\""), std::string::npos) << "lists the allowed values";
}

TEST_F(SettingsTest, NonObjectDocumentIsAnError)
{
    const auto issues = registry.Validate(Json::array());
    ASSERT_EQ(issues.size(), 1u);
    EXPECT_EQ(issues[0].severity, Severity::Error);
}

TEST_F(SettingsTest, RejectsDuplicateKeysAndBadDefaults)
{
    g_assertions  = 0;
    auto previous = AltTabPlus::Common::SetAssertionHandler(&CountAssertion);
    EXPECT_FALSE(registry.Add({.key = "appearance.theme", .type = SettingType::String, .defaultValue = "x"}));
    EXPECT_FALSE(registry.Add({.key = "bad.default", .type = SettingType::Int, .defaultValue = "nope"}));
    EXPECT_FALSE(registry.Add({.key = "bad.range", .type = SettingType::Int, .defaultValue = 5, .minimum = 10}));
    EXPECT_EQ(g_assertions, 3);
    AltTabPlus::Common::SetAssertionHandler(previous);
}

TEST_F(SettingsTest, RejectsUnknownIconsAndBadParents)
{
    g_assertions  = 0;
    auto previous = AltTabPlus::Common::SetAssertionHandler(&CountAssertion);
    EXPECT_FALSE(
        registry.Add({.key = "x.icon", .defaultValue = false, .category = "Switching", .icon = "NoSuchGlyph"}));
    EXPECT_FALSE(registry.Add({.key = "x.orphan", .defaultValue = false, .category = "Switching", .parent = "x.none"}));
    EXPECT_FALSE(registry.Add(
        {.key = "x.otherPage", .defaultValue = false, .category = "System", .parent = "switcher.showDelayMs"}));
    EXPECT_FALSE(registry.Add({.key          = "x.advancedChild",
                               .defaultValue = false,
                               .category     = "Switching",
                               .parent       = "switcher.showDelayMs",
                               .advanced     = true}));
    ASSERT_TRUE(
        registry.Add({.key = "x.child", .defaultValue = false, .category = "Switching", .parent = "switcher.sort"}));
    EXPECT_FALSE(
        registry.Add({.key = "x.grandchild", .defaultValue = false, .category = "Switching", .parent = "x.child"}))
        << "one level only";
    EXPECT_EQ(g_assertions, 5);
    AltTabPlus::Common::SetAssertionHandler(previous);
}

TEST_F(SettingsTest, SubpagesAreDeclaredBeforeTheirSettings)
{
    g_assertions  = 0;
    auto previous = AltTabPlus::Common::SetAssertionHandler(&CountAssertion);
    EXPECT_FALSE(registry.Add({.key = "x.lost", .defaultValue = false, .category = "Switching", .subpage = "Nope"}));
    EXPECT_FALSE(registry.AddSubpage({.category = "System", .name = "Advanced", .icon = "Mouse"})) << "twice";
    EXPECT_FALSE(registry.AddSubpage({.category = "Switching", .name = "Odd", .icon = "NoSuchGlyph"}));
    ASSERT_TRUE(registry.AddSubpage({.category = "Switching", .name = "Extra", .icon = "Pin"}));
    EXPECT_FALSE(registry.Add({.key          = "x.childElsewhere",
                               .defaultValue = false,
                               .category     = "Switching",
                               .subpage      = "Extra",
                               .parent       = "switcher.sort"}))
        << "a parent's settings are on its page";
    EXPECT_TRUE(registry.Add({.key = "x.found", .defaultValue = false, .category = "Switching", .subpage = "Extra"}));
    EXPECT_EQ(g_assertions, 4);
    AltTabPlus::Common::SetAssertionHandler(previous);
    EXPECT_NE(registry.FindSubpage("Switching", "Extra"), nullptr);
    EXPECT_EQ(registry.FindSubpage("System", "Extra"), nullptr);
}

TEST_F(SettingsTest, EveryTopLevelSettingHasAnIcon)
{
    EXPECT_EQ(SettingIconGlyph("Stopwatch"), L'');
    EXPECT_EQ(SettingIconGlyph("nope"), 0);
    for (const auto& definition : registry.All())
    {
        if (definition.parent.empty() && definition.group.empty())
            EXPECT_NE(SettingIconGlyph(definition.icon), 0) << definition.key;
        else
            EXPECT_TRUE(definition.icon.empty()) << definition.key << ": settings inside a card show no icon";
    }
}

TEST_F(SettingsTest, SchemaDescribesEverySetting)
{
    const Json schema = registry.JsonSchema("AltTab+ settings");
    EXPECT_EQ(schema["$schema"], "https://json-schema.org/draft/2020-12/schema");
    const Json& delay = schema["properties"]["switcher"]["properties"]["showDelayMs"];
    EXPECT_EQ(delay["type"], "integer");
    EXPECT_EQ(delay["minimum"], 0);
    EXPECT_EQ(delay["maximum"], 300);
    EXPECT_EQ(delay["default"], 100);
    const Json& mode = schema["properties"]["appearance"]["properties"]["colorMode"];
    EXPECT_EQ(mode["enum"].size(), 3u);
    const Json& list = schema["properties"]["input"]["properties"]["excludedProcesses"];
    EXPECT_EQ(list["type"], "array");
    EXPECT_EQ(list["items"]["type"], "string");
}

// ---- Values -------------------------------------------------------------------------------

TEST_F(SettingsTest, ValuesFallBackToDefaultsForInvalidEntries)
{
    std::vector<ValidationIssue> issues;
    const SettingsValues values(
        registry, Parse(R"({"switcher": {"showDelayMs": 999}, "appearance": {"theme": "dark"}})"), &issues);
    EXPECT_EQ(values.GetInt("switcher.showDelayMs"), 100) << "invalid value ignored";
    EXPECT_EQ(values.GetString("appearance.theme"), "dark");
    EXPECT_EQ(values.GetString("appearance.colorMode"), "system") << "missing value = default";
    EXPECT_TRUE(values.GetBool("input.passThroughFullscreen"));
    EXPECT_EQ(values.GetStringList("input.excludedProcesses"), (std::vector<std::string>{"mstsc.exe"}));
    EXPECT_EQ(issues.size(), 1u);
}

TEST_F(SettingsTest, SetValidatesAndResetRestoresDefault)
{
    SettingsValues values(registry, Json::object());
    EXPECT_FALSE(values.Set("switcher.showDelayMs", 50).has_value());
    EXPECT_EQ(values.GetInt("switcher.showDelayMs"), 50);
    EXPECT_FALSE(values.IsDefault("switcher.showDelayMs"));
    EXPECT_TRUE(values.Set("switcher.showDelayMs", 5000).has_value());
    EXPECT_TRUE(values.Set("no.such.setting", 1).has_value());
    values.Reset("switcher.showDelayMs");
    EXPECT_TRUE(values.IsDefault("switcher.showDelayMs"));
}

TEST_F(SettingsTest, ChangedValuesKeepsOnlyNonDefaultsAndUnknownKeys)
{
    SettingsValues values(registry,
                          Parse(R"({"futureFeature": {"enabled": true}, "appearance": {"theme": "windows-default"}})"));
    values.Set("appearance.colorMode", "dark");
    const Json changed = values.ChangedValues();
    EXPECT_EQ(changed["appearance"]["colorMode"], "dark");
    EXPECT_FALSE(changed["appearance"].contains("theme")) << "default values aren't written";
    EXPECT_EQ(changed["futureFeature"]["enabled"], true) << "settings from newer versions survive a save";
}

TEST(Json, NumbersTooBigAreAnErrorNotAnException)
{
    const auto result = ParseJson(R"({"size": 121e308})");
    EXPECT_FALSE(result);
    EXPECT_NE(result.error.find("overflow"), std::string::npos) << result.error;
}

// A setting the registry refuses (an unknown icon, a bad default) would otherwise only be a line
// in the log: missing from the window, and never read.
TEST(CoreSettings, EveryDeclaredSettingIsAccepted)
{
    static std::string problems;
    problems.clear();
    const auto previous = AltTabPlus::Common::SetAssertionHandler(
        [](const AltTabPlus::Common::AssertionFailure& failure) { problems += failure.message + "\n"; });
    SettingsRegistry registry;
    RegisterCoreSettings(registry);
    AltTabPlus::Common::SetAssertionHandler(previous);
    EXPECT_EQ(problems, "");
}
