#include <gtest/gtest.h>

#include "AltTabPlus.Customization/BuiltIns.h"
#include "AltTabPlus.Customization/Catalog.h"

using namespace AltTabPlus::Customization;
using namespace AltTabPlus::Input;
using Severity = ValidationIssue::Severity;

namespace
{
    std::string Describe(const std::vector<ValidationIssue>& issues)
    {
        std::string text;
        for (const auto& issue : issues)
        {
            text +=
                (issue.severity == Severity::Error ? "error " : "warning ") + issue.path + ": " + issue.message + "\n";
        }
        return text;
    }

    bool HasErrors(const std::vector<ValidationIssue>& issues)
    {
        for (const auto& issue : issues)
        {
            if (issue.severity == Severity::Error)
                return true;
        }
        return false;
    }
}

TEST(BuiltIns, DefaultsExist)
{
    EXPECT_TRUE(Catalog::IsBuiltIn(CatalogKind::Theme, kDefaultTheme));
    EXPECT_TRUE(Catalog::IsBuiltIn(CatalogKind::Layout, kDefaultLayout));
    EXPECT_TRUE(Catalog::IsBuiltIn(CatalogKind::Keymap, kDefaultKeymap));
}

TEST(BuiltIns, EveryThemeLoadsAndPassesContrastInBothModes)
{
    const Catalog catalog;
    for (const auto& file : BuiltInThemes())
    {
        std::vector<ValidationIssue> issues;
        const ThemeDocument theme = catalog.LoadTheme(file.name, &issues);
        EXPECT_TRUE(issues.empty()) << file.name << "\n" << Describe(issues);
        EXPECT_EQ(theme.name, file.name);
        for (const bool dark : {false, true})
        {
            const ResolvedTheme resolved = ResolveTheme(theme, dark, SystemColors{});
            EXPECT_TRUE(resolved.issues.empty()) << file.name << (dark ? " (dark)" : " (light)") << "\n"
                                                 << Describe(resolved.issues);
        }
    }
}

TEST(BuiltIns, ThemesWithAFixedModeIgnoreTheSystemMode)
{
    const Catalog catalog;
    EXPECT_FALSE(ResolveTheme(catalog.LoadTheme("light"), true, SystemColors{}).dark);
    EXPECT_TRUE(ResolveTheme(catalog.LoadTheme("dark"), false, SystemColors{}).dark);
    EXPECT_TRUE(ResolveTheme(catalog.LoadTheme("windows-default"), true, SystemColors{}).dark);
    EXPECT_FALSE(ResolveTheme(catalog.LoadTheme("windows-default"), false, SystemColors{}).dark);
}

TEST(BuiltIns, EveryLayoutLoadsAndLaysOutWindows)
{
    const Catalog catalog;
    for (const auto& file : BuiltInLayouts())
    {
        std::vector<ValidationIssue> issues;
        const LayoutDefinition layout = catalog.LoadLayout(file.name, &issues);
        EXPECT_TRUE(issues.empty()) << file.name << "\n" << Describe(issues);

        GeometryInput input;
        input.workArea = {0, 0, 1920, 1040};
        input.items.resize(12);
        input.selected                = 0;
        const LayoutGeometry geometry = ComputeLayout(layout, input);
        ASSERT_EQ(geometry.items.size(), 12u) << file.name;
        EXPECT_TRUE(input.workArea.Contains(geometry.overlay)) << file.name;
        for (const auto& item : geometry.items)
        {
            EXPECT_GT(item.width, 0) << file.name;
            EXPECT_GT(item.height, 0) << file.name;
        }
    }
}

TEST(BuiltIns, EveryKeymapLoadsWithoutErrors)
{
    CommandRegistry registry;
    RegisterBuiltInCommands(registry);
    const Catalog catalog;
    for (const auto& file : BuiltInKeymaps())
    {
        std::vector<ValidationIssue> issues;
        const Keymap keymap = catalog.LoadKeymap(file.name, &issues);
        EXPECT_TRUE(issues.empty()) << file.name << "\n" << Describe(issues);
        EXPECT_EQ(keymap.name, file.name);
        const auto problems = CheckKeymap(keymap, registry);
        EXPECT_FALSE(HasErrors(problems)) << file.name << "\n" << Describe(problems);
    }
}

TEST(BuiltIns, WindowsKeymapFileMatchesTheBuiltInDefault)
{
    const Keymap file     = Catalog().LoadKeymap("windows");
    const Keymap defaults = DefaultWindowsKeymap();
    ASSERT_EQ(file.bindings.size(), defaults.bindings.size());
    for (size_t i = 0; i < defaults.bindings.size(); ++i)
    {
        EXPECT_EQ(file.bindings[i].chord, defaults.bindings[i].chord) << FormatChord(defaults.bindings[i].chord);
        EXPECT_EQ(file.bindings[i].command, defaults.bindings[i].command) << FormatChord(defaults.bindings[i].chord);
    }
}

TEST(BuiltIns, VimAddsLetterNavigationOnTopOfWindows)
{
    const Keymap vim = Catalog().LoadKeymap("vim");
    auto commandFor  = [&](const char* keys)
    {
        const KeyChord chord = ParseChord(keys).chord.value();
        for (const auto& binding : vim.bindings)
        {
            if (binding.chord == chord)
                return binding.command;
        }
        return std::string{};
    };
    EXPECT_EQ(commandFor("J"), "nav.down");
    EXPECT_EQ(commandFor("Alt+Tab"), "switcher.open");
    EXPECT_EQ(commandFor("Ctrl+W"), "window.close");
}
