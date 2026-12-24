#include <gtest/gtest.h>

#include <algorithm>

#include "AltTabPlus.Customization/KeymapFile.h"

using namespace AltTabPlus::Customization;
using namespace AltTabPlus::Input;
using AltTabPlus::Settings::ParseJson;
using Severity = ValidationIssue::Severity;

namespace
{
    Json Parse(const char* text)
    {
        auto result = ParseJson(text);
        EXPECT_TRUE(result) << result.error;
        return result.value.value_or(Json::object());
    }

    KeyChord Chord(const char* text)
    {
        return ParseChord(text).chord.value();
    }

    const Binding* Find(const Keymap& keymap, const char* keys)
    {
        const KeyChord chord = Chord(keys);
        for (const auto& binding : keymap.bindings)
        {
            if (binding.chord == chord)
                return &binding;
        }
        return nullptr;
    }
}

TEST(KeymapFile, ParsesBindings)
{
    std::vector<ValidationIssue> issues;
    const auto document = ParseKeymapDocument(Parse(R"({
        "name": "mine", "displayName": "Mine", "basedOn": "windows",
        "bindings": [{"keys": "Win+Tab", "command": "switcher.open"}, {"keys": "J", "command": "nav.down"}],
        "remove": ["Ctrl+W"]
    })"),
                                              &issues);
    EXPECT_TRUE(issues.empty());
    EXPECT_EQ(document.name, "mine");
    EXPECT_EQ(document.basedOn, "windows");
    ASSERT_EQ(document.keymap.bindings.size(), 2u);
    EXPECT_EQ(document.keymap.bindings[0].chord, Chord("Win+Tab"));
    EXPECT_EQ(document.keymap.bindings[1].command, "nav.down");
    ASSERT_EQ(document.remove.size(), 1u);
    EXPECT_EQ(document.remove[0], Chord("Ctrl+W"));
}

TEST(KeymapFile, ReportsBadEntriesAndSkipsThem)
{
    std::vector<ValidationIssue> issues;
    const auto document = ParseKeymapDocument(Parse(R"({
        "bindings": [
            {"keys": "Alt+Banana", "command": "switcher.open"},
            {"keys": "Tab"},
            "nope",
            {"keys": "Escape", "command": "switcher.cancel"}
        ],
        "remove": ["Ctrl+", 7]
    })"),
                                              &issues);
    const auto has      = [&](const char* path)
    {
        return std::any_of(issues.begin(), issues.end(),
                           [&](const auto& i) { return i.path == path && i.severity == Severity::Error; });
    };
    EXPECT_TRUE(has("/bindings/0/keys"));
    EXPECT_TRUE(has("/bindings/1/command"));
    EXPECT_TRUE(has("/bindings/2"));
    EXPECT_TRUE(has("/remove/0"));
    EXPECT_TRUE(has("/remove/1"));
    ASSERT_EQ(document.keymap.bindings.size(), 1u) << "only the good binding is kept";
    EXPECT_EQ(document.keymap.bindings[0].command, "switcher.cancel");
}

TEST(KeymapFile, RoundTripsThroughJson)
{
    KeymapDocument original;
    original.name        = "x";
    original.displayName = "X";
    original.basedOn     = "windows";
    original.keymap.Add("LeftAlt+Shift+Tab", "switcher.openReverse");
    original.keymap.Add("CapsLock+Tab", "switcher.open");
    original.remove.push_back(Chord("Ctrl+Q"));
    std::vector<ValidationIssue> issues;
    const auto copy = ParseKeymapDocument(KeymapDocumentToJson(original), &issues);
    EXPECT_TRUE(issues.empty());
    ASSERT_EQ(copy.keymap.bindings.size(), 2u);
    EXPECT_EQ(copy.keymap.bindings[0].chord, original.keymap.bindings[0].chord);
    EXPECT_EQ(copy.keymap.bindings[1].chord, original.keymap.bindings[1].chord);
    EXPECT_EQ(copy.remove, original.remove);
    EXPECT_EQ(copy.basedOn, "windows");
}

TEST(KeymapFile, MergeRebindsRemovesAndAdds)
{
    const Keymap base   = DefaultWindowsKeymap();
    const auto derived  = ParseKeymapDocument(Parse(R"({
        "name": "custom",
        "bindings": [{"keys": "Ctrl+W", "command": "app.closeAll"}, {"keys": "F2", "command": "help.cheatSheet"}],
        "remove": ["Delete"]
    })"));
    const Keymap merged = MergeKeymaps(base, derived);
    EXPECT_EQ(merged.name, "custom");
    ASSERT_NE(Find(merged, "Ctrl+W"), nullptr);
    EXPECT_EQ(Find(merged, "Ctrl+W")->command, "app.closeAll") << "rebound";
    EXPECT_EQ(Find(merged, "Delete"), nullptr) << "removed";
    EXPECT_NE(Find(merged, "F2"), nullptr) << "added";
    EXPECT_NE(Find(merged, "Alt+Tab"), nullptr) << "inherited";
    EXPECT_EQ(merged.bindings.size(), base.bindings.size() + 1 - 1) << "one removed, one added, one replaced";
}

TEST(KeymapFile, CheckReportsRegistryProblemsWithPaths)
{
    CommandRegistry registry;
    RegisterBuiltInCommands(registry);
    Keymap keymap;
    keymap.Add("Alt+Tab", "switcher.open");
    keymap.Add("Win+L", "switcher.open");
    keymap.Add("F3", "no.such.command");
    const auto issues = CheckKeymap(keymap, registry);
    ASSERT_EQ(issues.size(), 2u);
    EXPECT_EQ(issues[0].path, "/bindings/1");
    EXPECT_EQ(issues[1].path, "/bindings/2");
    EXPECT_TRUE(CheckKeymap(DefaultWindowsKeymap(), registry).empty());
}
