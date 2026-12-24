#include <gtest/gtest.h>

#include <algorithm>

#include "AltTabPlus.Engine/AppShortcuts.h"
#include "AltTabPlus.Input/Keymap.h"

using namespace AltTabPlus;
using namespace AltTabPlus::Engine;
using namespace AltTabPlus::Input;
using WindowModel::WindowInfo;

namespace
{
    HWND Handle(int n)
    {
        return reinterpret_cast<HWND>(static_cast<std::uintptr_t>(n * 16));
    }

    WindowInfo Window(int n, std::wstring exe, std::wstring aumid = {})
    {
        WindowInfo window;
        window.hwnd           = Handle(n);
        window.exePath        = std::move(exe);
        window.appUserModelId = std::move(aumid);
        window.processId      = static_cast<DWORD>(n);
        return window;
    }

    const std::wstring kFirefox = L"C:\\Program Files\\Mozilla Firefox\\firefox.exe";
    const std::wstring kCode    = L"C:\\Code\\Code.exe";
}

TEST(AppFocusCommand, IdsCarryTheTarget)
{
    EXPECT_EQ(AppFocusId("C:\\x\\a.exe"), "app.focus:C:\\x\\a.exe");
    EXPECT_EQ(AppFocusTarget("app.focus:C:\\x\\a.exe"), "C:\\x\\a.exe");
    EXPECT_FALSE(AppFocusTarget("app.focus:"));
    EXPECT_FALSE(AppFocusTarget("app.closeAll"));
    EXPECT_FALSE(AppFocusTarget("window.close"));
}

TEST(AppFocusCommand, RegisteredOnceAsGlobalCommandsNamedAfterTheApp)
{
    CommandRegistry registry;
    RegisterBuiltInCommands(registry);
    Keymap keymap = DefaultWindowsKeymap();
    keymap.Add("Ctrl+Alt+F", "app.focus:C:\\Program Files\\Mozilla Firefox\\firefox.exe");
    keymap.Add("Ctrl+Alt+T", "app.focus:Microsoft.WindowsTerminal_8wekyb3d8bbwe!App");

    const auto added = RegisterAppCommands(registry, keymap);
    ASSERT_EQ(added.size(), 2u);
    EXPECT_EQ(registry.Info(added[0]).displayName, "Switch to firefox");
    EXPECT_EQ(registry.Info(added[1]).displayName, "Switch to Microsoft.WindowsTerminal");
    EXPECT_EQ(registry.Info(added[0]).scope, CommandScope::Global);
    EXPECT_TRUE(RegisterAppCommands(registry, keymap).empty()) << "already there";

    std::vector<KeymapProblem> problems;
    const auto compiled = CompiledKeymap::Compile(keymap, registry, &problems);
    for (const auto& problem : problems)
        EXPECT_FALSE(problem.IsError()) << problem.message;
    const auto& global = compiled.Global();
    EXPECT_TRUE(
        std::any_of(global.begin(), global.end(), [&](const ResolvedBinding& b) { return b.command == added[0]; }));
}

TEST(AppFocusCommand, UnregisteredAppCommandIsUnknown)
{
    CommandRegistry registry;
    RegisterBuiltInCommands(registry);
    Keymap keymap;
    keymap.Add("Ctrl+Alt+F", "app.focus:C:\\x\\firefox.exe");
    std::vector<KeymapProblem> problems;
    CompiledKeymap::Compile(keymap, registry, &problems);
    ASSERT_EQ(problems.size(), 1u);
    EXPECT_EQ(problems[0].kind, KeymapProblem::Kind::UnknownCommand);
}

TEST(ChooseAppWindow, BringsUpTheMostRecentWindowFirst)
{
    const std::vector<WindowInfo> windows = {Window(1, kCode), Window(2, kFirefox), Window(3, kCode),
                                             Window(4, kFirefox)};
    const AppFocusChoice choice           = ChooseAppWindow(windows, kFirefox);
    EXPECT_EQ(choice.window, Handle(2));
    EXPECT_FALSE(choice.launch);
}

TEST(ChooseAppWindow, PressingAgainCyclesThroughTheAppsWindows)
{
    std::vector<WindowInfo> windows = {Window(2, kFirefox), Window(1, kCode), Window(4, kFirefox), Window(5, kFirefox)};
    // Activating moves a window to the front, as the tracker would.
    std::vector<HWND> visited;
    for (int i = 0; i < 3; ++i)
    {
        const HWND next = ChooseAppWindow(windows, kFirefox).window;
        visited.push_back(next);
        const auto it =
            std::find_if(windows.begin(), windows.end(), [&](const WindowInfo& w) { return w.hwnd == next; });
        std::rotate(windows.begin(), it, it + 1);
    }
    EXPECT_EQ(visited, (std::vector<HWND>{Handle(5), Handle(4), Handle(2)})) << "each window in turn";
}

TEST(ChooseAppWindow, MatchesPathsIgnoringCaseAndPackagedAppsByAumid)
{
    const std::vector<WindowInfo> windows = {Window(1, kCode),
                                             Window(2, L"C:\\Windows\\explorer.exe", L"Contoso.Notes_abc!App")};
    EXPECT_EQ(ChooseAppWindow(windows, L"c:\\code\\CODE.EXE").window, Handle(1));
    EXPECT_EQ(ChooseAppWindow(windows, L"Contoso.Notes_abc!App").window, Handle(2));
}

TEST(ChooseAppWindow, NoWindowsMeansLaunch)
{
    const std::vector<WindowInfo> windows = {Window(1, kCode)};
    const AppFocusChoice choice           = ChooseAppWindow(windows, kFirefox);
    EXPECT_TRUE(choice.launch);
    EXPECT_EQ(choice.window, nullptr);
    EXPECT_TRUE(ChooseAppWindow({}, kFirefox).launch);
}
