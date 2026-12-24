#include <gtest/gtest.h>

#include <Windows.h>

#include <algorithm>

#include "AltTabPlus.Input/Keymap.h"

using namespace AltTabPlus::Input;
using Kind = KeymapProblem::Kind;

namespace
{
    KeyChord Parse(const char* text)
    {
        return ParseChord(text).chord.value();
    }

    class KeymapTest : public ::testing::Test
    {
    protected:
        void SetUp() override { RegisterBuiltInCommands(registry); }

        CommandIndex Id(std::string_view id) const { return registry.Find(id).value(); }

        int Count(const std::vector<KeymapProblem>& problems, Kind kind) const
        {
            return static_cast<int>(
                std::count_if(problems.begin(), problems.end(), [&](const auto& p) { return p.kind == kind; }));
        }

        CommandRegistry registry;
    };
}

TEST_F(KeymapTest, DefaultKeymapHasNoProblems)
{
    const auto problems = ValidateKeymap(DefaultWindowsKeymap(), registry);
    for (const auto& problem : problems)
    {
        ADD_FAILURE() << problem.message;
    }
}

TEST_F(KeymapTest, DefaultKeymapSplitsByScope)
{
    const auto compiled = CompiledKeymap::Compile(DefaultWindowsKeymap(), registry);
    ASSERT_EQ(compiled.Global().size(), 5u); // the four switcher openers and the command palette
    for (const auto& binding : compiled.Global())
    {
        EXPECT_EQ(binding.scope, CommandScope::Global);
        EXPECT_TRUE(binding.flags & CommandFlags::OpensSwitcher);
    }
    EXPECT_EQ(compiled.Global()[0].chord, Parse("Alt+Tab"));
    EXPECT_EQ(compiled.Global()[0].command, Id(CommandIds::Open));
    EXPECT_GT(compiled.WhileOpen().size(), 20u);
}

TEST_F(KeymapTest, WhileOpenLookupIgnoresTheAnchorModifiers)
{
    const auto compiled          = CompiledKeymap::Compile(DefaultWindowsKeymap(), registry);
    const ModifierSpec altAnchor = Parse("Alt+Tab").modifiers;

    ModifierState held;
    held.leftAlt = true; // still holding Alt from Alt+Tab
    EXPECT_EQ(compiled.LookupWhileOpen(VK_TAB, held, altAnchor), Id(CommandIds::Next));
    EXPECT_EQ(compiled.LookupWhileOpen(VK_ESCAPE, held, altAnchor), Id(CommandIds::Cancel));
    EXPECT_EQ(compiled.LookupWhileOpen('3', held, altAnchor), Id(SelectIndexId(3)));
    EXPECT_EQ(compiled.LookupWhileOpen('K', held, altAnchor), kNoCommand) << "plain letters are for search";

    held.leftShift = true;
    EXPECT_EQ(compiled.LookupWhileOpen(VK_TAB, held, altAnchor), Id(CommandIds::Previous));
    EXPECT_EQ(compiled.LookupWhileOpen(VK_RIGHT, held, altAnchor), Id(CommandIds::MoveToNextMonitor));

    held.leftShift = false;
    held.leftCtrl  = true;
    EXPECT_EQ(compiled.LookupWhileOpen('W', held, altAnchor), Id(CommandIds::CloseWindow));
}

TEST_F(KeymapTest, WhileOpenLookupInStickyModeWithoutModifiers)
{
    const auto compiled = CompiledKeymap::Compile(DefaultWindowsKeymap(), registry);
    EXPECT_EQ(compiled.LookupWhileOpen(VK_RETURN, ModifierState{}, ModifierSpec{}), Id(CommandIds::Activate));
    EXPECT_EQ(compiled.LookupWhileOpen(VK_DELETE, ModifierState{}, ModifierSpec{}), Id(CommandIds::CloseWindow));
}

TEST_F(KeymapTest, ReportsUnknownCommandsAndSkipsThem)
{
    Keymap keymap;
    keymap.Add("Alt+Tab", "switcher.nope");
    keymap.Add("Alt+Q", CommandIds::Open);
    std::vector<KeymapProblem> problems;
    const auto compiled = CompiledKeymap::Compile(keymap, registry, &problems);
    ASSERT_EQ(problems.size(), 1u);
    EXPECT_EQ(problems[0].kind, Kind::UnknownCommand);
    EXPECT_EQ(problems[0].binding, 0u);
    EXPECT_TRUE(problems[0].IsError());
    EXPECT_EQ(compiled.Global().size(), 1u);
}

TEST_F(KeymapTest, ReportsConflictsAndKeepsTheFirstBinding)
{
    Keymap keymap;
    keymap.Add("Alt+Tab", CommandIds::Open);
    keymap.Add("LeftAlt+Tab", CommandIds::OpenSticky); // overlaps
    keymap.Add("Tab", CommandIds::Next);               // different scope: fine
    std::vector<KeymapProblem> problems;
    const auto compiled = CompiledKeymap::Compile(keymap, registry, &problems);
    ASSERT_EQ(Count(problems, Kind::Conflict), 1);
    EXPECT_EQ(problems[0].binding, 1u);
    EXPECT_EQ(problems[0].other, 0u);
    ASSERT_EQ(compiled.Global().size(), 1u);
    EXPECT_EQ(compiled.Global()[0].command, Id(CommandIds::Open));
    EXPECT_EQ(compiled.WhileOpen().size(), 1u);
}

TEST_F(KeymapTest, SameCommandMayHaveSeveralChords)
{
    Keymap keymap;
    keymap.Add("Delete", CommandIds::CloseWindow);
    keymap.Add("Ctrl+W", CommandIds::CloseWindow);
    EXPECT_TRUE(ValidateKeymap(keymap, registry).empty());
    const auto compiled = CompiledKeymap::Compile(keymap, registry);
    EXPECT_EQ(compiled.ChordsFor(Id(CommandIds::CloseWindow)).size(), 2u);
}

TEST_F(KeymapTest, ReservedSystemShortcutsAreRejected)
{
    Keymap keymap;
    keymap.Add("Win+L", CommandIds::Open);
    std::vector<KeymapProblem> problems;
    const auto compiled = CompiledKeymap::Compile(keymap, registry, &problems);
    ASSERT_EQ(problems.size(), 1u);
    EXPECT_EQ(problems[0].kind, Kind::ReservedBySystem);
    EXPECT_TRUE(compiled.Global().empty());
}

TEST_F(KeymapTest, OverridingSystemShortcutsWarnsButKeepsBinding)
{
    Keymap keymap;
    keymap.Add("Win+Tab", CommandIds::Open);
    std::vector<KeymapProblem> problems;
    const auto compiled = CompiledKeymap::Compile(keymap, registry, &problems);
    ASSERT_EQ(problems.size(), 1u);
    EXPECT_EQ(problems[0].kind, Kind::OverridesSystem);
    EXPECT_FALSE(problems[0].IsError());
    EXPECT_NE(problems[0].message.find("Task View"), std::string::npos);
    EXPECT_EQ(compiled.Global().size(), 1u);
}

TEST_F(KeymapTest, SystemShortcutChecksOnlyApplyToGlobalBindings)
{
    Keymap keymap;
    keymap.Add("Alt+F4", CommandIds::CloseWindow); // while-open: Alt+F4 never reaches Windows then
    EXPECT_TRUE(ValidateKeymap(keymap, registry).empty());
}

TEST(SystemShortcuts, FindsKnownShortcuts)
{
    EXPECT_TRUE(FindSystemShortcut(ParseChord("Win+D").chord.value()).has_value());
    EXPECT_TRUE(FindSystemShortcut(ParseChord("LeftWin+L").chord.value())->reserved);
    EXPECT_FALSE(FindSystemShortcut(ParseChord("Alt+Tab").chord.value()).has_value());
    EXPECT_FALSE(FindSystemShortcut(ParseChord("Ctrl+Alt+Tab").chord.value()).has_value());
}

TEST_F(KeymapTest, ProfileShortcutsBecomeCommands)
{
    Keymap keymap;
    keymap.Add("Ctrl+Alt+1", "profile.set:Work");
    keymap.Add("Ctrl+Alt+0", "profile.set:auto");
    keymap.Add("Ctrl+Alt+P", CommandIds::ProfileNext);
    const auto added = RegisterAppCommands(registry, keymap);
    EXPECT_EQ(added.size(), 2u);
    ASSERT_TRUE(registry.Find("profile.set:Work"));
    EXPECT_EQ(registry.Info(*registry.Find("profile.set:Work")).displayName, "Use profile Work");
    EXPECT_EQ(registry.Info(*registry.Find("profile.set:auto")).displayName, "Automatic profile");
    EXPECT_EQ(ProfileSetTarget("profile.set:Work"), std::optional<std::string>("Work"));
    EXPECT_FALSE(ProfileSetTarget("profile.set:"));
    std::vector<KeymapProblem> problems;
    CompiledKeymap::Compile(keymap, registry, &problems);
    EXPECT_TRUE(problems.empty());
}
