#include <gtest/gtest.h>

#include "AltTabPlus.Engine/Palette.h"
#include "AltTabPlus.Engine/StartApps.h"
#include "AltTabPlus.Engine/StateSnapshot.h"

using namespace AltTabPlus::Engine;
using namespace AltTabPlus::Input;

namespace
{
    CommandRegistry Registry()
    {
        CommandRegistry registry;
        RegisterBuiltInCommands(registry);
        return registry;
    }

    std::vector<std::wstring> Titles(const std::vector<SwitcherEntry>& entries)
    {
        std::vector<std::wstring> titles;
        for (const auto& entry : entries)
            titles.push_back(entry.window.title);
        return titles;
    }
}

TEST(Palette, WindowCommandsCarryTheTargetsDetailsButNotItsHandle)
{
    const auto registry = Registry();
    PaletteInput input;
    input.commands = &registry;
    AltTabPlus::WindowModel::WindowInfo target;
    target.hwnd        = reinterpret_cast<HWND>(0x40);
    target.title       = L"Report.docx - Word";
    target.exePath     = L"C:\\Office\\WINWORD.EXE";
    target.processName = L"WINWORD.EXE";
    target.processId   = 77;
    input.target       = target;

    const auto entries = BuildPaletteEntries(input);
    ASSERT_GE(entries.size(), PaletteWindowCommands().size());
    for (std::size_t i = 0; i < PaletteWindowCommands().size(); ++i)
    {
        const auto& entry = entries[i];
        ASSERT_TRUE(entry.palette);
        EXPECT_EQ(entry.palette->command, PaletteWindowCommands()[i]);
        EXPECT_EQ(entry.palette->window, target.hwnd);
        EXPECT_EQ(entry.window.hwnd, nullptr);
        EXPECT_EQ(entry.window.exePath, target.exePath) << "for its icon";
        EXPECT_EQ(entry.displayName, target.title);
    }
    EXPECT_EQ(entries[0].window.title, L"Close window");
}

TEST(Palette, WithoutATargetOnlyGeneralItems)
{
    const auto registry = Registry();
    PaletteInput input;
    input.commands     = &registry;
    input.apps         = {{L"Zed", L"zed"}, {L"", L"nameless"}, {L"no id", L""}, {L"atom", L"atom"}};
    const auto entries = BuildPaletteEntries(input);
    EXPECT_EQ(Titles(entries), (std::vector<std::wstring>{L"Pause or resume", L"Show desktop",
                                                          L"Save windows as a workspace", L"atom", L"Zed"}))
        << "general commands, then apps sorted ignoring case; incomplete apps dropped";
    EXPECT_EQ(entries[3].palette->kind, PaletteKind::Launch);
    EXPECT_EQ(entries[3].window.appUserModelId, L"atom");
}

TEST(Palette, OffersEachWorkspace)
{
    auto registry = Registry();
    RegisterWorkspaceCommand(registry, "home", "At home");
    PaletteInput input;
    input.commands     = &registry;
    const auto entries = BuildPaletteEntries(input);
    const auto titles  = Titles(entries);
    ASSERT_EQ(titles.size(), 4u);
    EXPECT_EQ(titles[3], L"Restore At home");
    EXPECT_EQ(entries[3].palette->command, "workspace.restore:home");
    EXPECT_EQ(entries[2].palette->window, nullptr) << "not about a window: the palette closes, then runs it";
}

TEST(Palette, DesktopsSkipTheCurrentOne)
{
    PaletteInput input;
    input.desktops       = {{GUID{1}, 1, L""}, {GUID{2}, 2, L"Games"}};
    input.currentDesktop = 2;
    const auto entries   = BuildPaletteEntries(input);
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_EQ(entries[0].window.title, L"Go to Desktop 1");
    EXPECT_EQ(entries[0].palette->desktop, 1);
}

TEST(StartApps, KeepsAppsAndDropsUninstallersDocumentsAndLinks)
{
    EXPECT_TRUE(IsLaunchableApp(L"Notepad", L"{1AC14E77-02E7-4E5D-B744-2EB1AE5198B7}\\notepad.exe"));
    EXPECT_TRUE(IsLaunchableApp(L"Calculator", L"Microsoft.WindowsCalculator_8wekyb3d8bbwe!App"));
    EXPECT_FALSE(IsLaunchableApp(L"Uninstall Foo", L"C:\\Foo\\unins000.exe"));
    EXPECT_FALSE(IsLaunchableApp(L"Foo Read Me", L"C:\\Foo\\readme.txt"));
    EXPECT_FALSE(IsLaunchableApp(L"Foo Help", L"C:\\Foo\\help.CHM"));
    EXPECT_FALSE(IsLaunchableApp(L"Foo website", L"https://example.com/"));
    EXPECT_FALSE(IsLaunchableApp(L"", L"x"));
    EXPECT_FALSE(IsLaunchableApp(L"x", L""));
}

// Reads the real Start menu; just checks it finds something and nothing slips the filter.
TEST(StartAppsIntegration, ListsInstalledApps)
{
    const auto apps = ListStartApps();
    EXPECT_FALSE(apps.empty());
    for (const auto& app : apps)
        EXPECT_TRUE(IsLaunchableApp(app.name, app.appKey));
}
