#include <gtest/gtest.h>

#include <Windows.h>

#include <algorithm>

#include "AltTabPlus.Customization/KeymapEditor.h"
#include "AltTabPlus.Customization/Library.h"
#include "TestHelpers.h"

using namespace AltTabPlus;
using namespace AltTabPlus::Customization;
using namespace AltTabPlus::Input;
using Tests::TempDirectory;

namespace
{
    KeyChord Chord(std::string_view text)
    {
        auto parsed = ParseChord(text);
        EXPECT_TRUE(parsed) << text;
        return parsed ? *parsed.chord : KeyChord{};
    }

    std::vector<std::string> Sorted(const Keymap& keymap)
    {
        std::vector<std::string> list;
        for (const auto& binding : keymap.bindings)
            list.push_back(FormatChord(binding.chord) + " -> " + binding.command);
        std::sort(list.begin(), list.end());
        return list;
    }

    bool HasError(const std::vector<ShortcutProblem>& problems)
    {
        return std::any_of(problems.begin(), problems.end(), [](const ShortcutProblem& p) { return p.error; });
    }

    class KeymapEditorTest : public ::testing::Test
    {
    protected:
        void SetUp() override { RegisterBuiltInCommands(registry); }

        TempDirectory folder;
        Catalog catalog{folder.Path()};
        CommandRegistry registry;
    };
}

TEST_F(KeymapEditorTest, ListsChordsPerCommand)
{
    KeymapEditor editor(catalog, registry, "windows");
    EXPECT_TRUE(editor.IsBuiltIn());
    const auto open = editor.ChordsFor(CommandIds::Open);
    ASSERT_FALSE(open.empty());
    EXPECT_EQ(FormatChord(open.front()), "Alt+Tab");
    EXPECT_FALSE(editor.Modified());
    EXPECT_TRUE(editor.IsDefault(CommandIds::Open));
}

TEST_F(KeymapEditorTest, ChecksConflictsAndWindowsShortcuts)
{
    KeymapEditor editor(catalog, registry, "windows");
    EXPECT_TRUE(HasError(editor.Check(Chord("Alt+Tab"), CommandIds::TogglePause))) << "already opens the switcher";
    EXPECT_TRUE(HasError(editor.Check(Chord("Alt+Tab"), CommandIds::Open))) << "already assigned";
    EXPECT_TRUE(HasError(editor.Check(Chord("Win+L"), CommandIds::Open))) << "reserved by Windows";

    const auto overrides = editor.Check(Chord("Win+E"), CommandIds::OpenSticky);
    ASSERT_FALSE(overrides.empty());
    EXPECT_FALSE(HasError(overrides)) << "allowed, with a warning";

    EXPECT_TRUE(editor.Check(Chord("Win+E"), CommandIds::Next).empty() ||
                !HasError(editor.Check(Chord("Win+E"), CommandIds::Next)))
        << "Windows shortcuts don't matter while the switcher has the keyboard";
    const auto letter = editor.Check(Chord("Q"), CommandIds::Next);
    ASSERT_EQ(letter.size(), 1u);
    EXPECT_FALSE(letter[0].error) << "a plain letter only warns that it stops searching";

    EXPECT_TRUE(HasError(editor.Check(KeyChord{}, CommandIds::Open)));
    EXPECT_TRUE(HasError(editor.Check(Chord("Ctrl+K"), "no.such.command")));
}

TEST_F(KeymapEditorTest, EditingABuiltInSavesACustomCopyWithOnlyTheDifferences)
{
    KeymapEditor editor(catalog, registry, "windows");
    ASSERT_TRUE(editor.Add(Chord("CapsLock+Tab"), CommandIds::Open));
    editor.Remove(Chord("Alt+Tab"), CommandIds::Open);
    EXPECT_TRUE(editor.Modified());
    EXPECT_FALSE(editor.IsDefault(CommandIds::Open));

    std::string error;
    const auto saved = editor.Save(&error);
    ASSERT_TRUE(saved) << error;
    EXPECT_EQ(*saved, "windows-custom");
    EXPECT_FALSE(editor.IsBuiltIn());
    EXPECT_FALSE(editor.Modified());

    const auto json = catalog.FileJson(CatalogKind::Keymap, "windows-custom");
    ASSERT_TRUE(json);
    EXPECT_EQ((*json)["basedOn"], "windows");
    EXPECT_EQ((*json)["bindings"].size(), 1u) << "just the new chord";
    EXPECT_EQ((*json)["remove"].size(), 1u) << "and the dropped one";
    EXPECT_EQ(Sorted(catalog.LoadKeymap("windows-custom")), Sorted(editor.Edited()));

    // Editing it again rewrites the same file.
    KeymapEditor again(catalog, registry, "windows-custom");
    EXPECT_FALSE(again.IsBuiltIn());
    again.ResetCommand(CommandIds::Open);
    EXPECT_TRUE(again.IsDefault(CommandIds::Open));
    ASSERT_EQ(again.Save(), "windows-custom");
    EXPECT_EQ(Sorted(catalog.LoadKeymap("windows-custom")), Sorted(catalog.LoadKeymap("windows")));
}

TEST_F(KeymapEditorTest, DirectAppShortcutsAreCommandsToo)
{
    KeymapEditor editor(catalog, registry, "windows");
    const std::string firefox = AppFocusId("C:\\Program Files\\Mozilla Firefox\\firefox.exe");
    ASSERT_TRUE(editor.Add(Chord("Ctrl+Alt+F"), firefox));
    EXPECT_EQ(editor.AppCommands(), std::vector<std::string>{firefox});
    ASSERT_TRUE(editor.Commands().Find(firefox));
    EXPECT_EQ(editor.Commands().Info(*editor.Commands().Find(firefox)).displayName, "Switch to firefox");
    EXPECT_TRUE(HasError(editor.Check(Chord("Ctrl+Alt+F"), CommandIds::OpenSticky))) << "now taken";

    ASSERT_TRUE(editor.Save());
    KeymapEditor reloaded(catalog, registry, "windows-custom");
    EXPECT_EQ(reloaded.AppCommands(), std::vector<std::string>{firefox});
    reloaded.RemoveCommand(firefox);
    EXPECT_TRUE(reloaded.AppCommands().empty());
}

TEST_F(KeymapEditorTest, ResetGivesBackChordsNotTakenSinceThen)
{
    KeymapEditor editor(catalog, registry, "windows");
    editor.RemoveCommand(CommandIds::Open);
    ASSERT_TRUE(editor.Add(Chord("Alt+Tab"), CommandIds::OpenSticky));
    editor.ResetCommand(CommandIds::Open);
    for (const auto& chord : editor.ChordsFor(CommandIds::Open))
        EXPECT_NE(FormatChord(chord), "Alt+Tab") << "stays with the command it was moved to";
}

TEST_F(KeymapEditorTest, UnknownNameFallsBackToTheDefault)
{
    KeymapEditor editor(catalog, registry, "missing");
    EXPECT_EQ(editor.Name(), "windows");
}

TEST(KeymapDifference, MergingItOntoTheBaseGivesTheEditedKeymap)
{
    const Keymap base = DefaultWindowsKeymap();
    Keymap edited     = base;
    // Rebind one chord, drop one, add one, and move one to a different command.
    edited.bindings.erase(edited.bindings.begin());
    edited.bindings.erase(edited.bindings.begin() + 3);
    edited.bindings.push_back({Chord("Ctrl+Alt+K"), std::string(CommandIds::OpenSticky)});
    edited.bindings[0].command = std::string(CommandIds::TogglePause);

    const KeymapDocument difference = KeymapEditor::Difference(base, edited);
    EXPECT_LT(difference.keymap.bindings.size() + difference.remove.size(), 6u);
    EXPECT_EQ(Sorted(MergeKeymaps(base, difference)), Sorted(edited));
    EXPECT_TRUE(KeymapEditor::Difference(base, base).keymap.bindings.empty());
}

TEST_F(KeymapEditorTest, OutlivesTheCatalogItWasMadeFrom)
{
    auto editor = std::make_unique<KeymapEditor>(Catalog(folder.Path()), registry, "windows");
    ASSERT_TRUE(editor->Add(Chord("Ctrl+Alt+K"), CommandIds::OpenSticky));
    std::string error;
    EXPECT_EQ(editor->Save(&error), "windows-custom") << error;
}
