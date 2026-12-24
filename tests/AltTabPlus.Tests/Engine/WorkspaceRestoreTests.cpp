#include <Windows.h>
#include <dwmapi.h>

#include <gtest/gtest.h>

#include "AltTabPlus.Engine/WindowActions.h"
#include "AltTabPlus.Engine/WorkspaceRestore.h"

using namespace AltTabPlus::Engine;
using AltTabPlus::Customization::Workspace;
using AltTabPlus::Customization::WorkspaceWindow;
using AltTabPlus::WindowModel::WindowInfo;
using AltTabPlus::WindowModel::WindowState;

namespace
{
    WindowInfo Open(std::uintptr_t id, const wchar_t* exe, const wchar_t* title = L"")
    {
        WindowInfo window;
        window.hwnd    = reinterpret_cast<HWND>(id);
        window.exePath = exe;
        window.title   = title;
        window.bounds  = {static_cast<LONG>(id), 0, static_cast<LONG>(id) + 100, 50};
        return window;
    }

    WorkspaceWindow Saved(const char* app, const char* title = "", int x = 0)
    {
        WorkspaceWindow window;
        window.app    = app;
        window.title  = title;
        window.x      = x;
        window.width  = 200;
        window.height = 100;
        return window;
    }
}

TEST(WorkspaceRestore, CaptureKeepsAppTitleFrameAndState)
{
    auto maximised       = Open(1, L"C:\\a.exe", L"Doc");
    maximised.state      = WindowState::Maximized;
    auto store           = Open(2, L"", L"Calculator");
    store.appUserModelId = L"Calc!App";
    const auto workspace = CaptureWorkspace("w", "W", {maximised, store, Open(3, L"")},
                                            [](HWND hwnd, RECT& frame)
                                            {
                                                if (hwnd != reinterpret_cast<HWND>(1))
                                                    return false;
                                                frame = {5, 6, 105, 206};
                                                return true;
                                            });
    ASSERT_EQ(workspace.windows.size(), 2u) << "a window with no app to start is left out";
    EXPECT_EQ(workspace.windows[0].app, "C:\\a.exe");
    EXPECT_EQ(workspace.windows[0].title, "Doc");
    EXPECT_EQ(workspace.windows[0].x, 5);
    EXPECT_EQ(workspace.windows[0].height, 200);
    EXPECT_EQ(workspace.windows[0].state, "maximized");
    EXPECT_EQ(workspace.windows[1].app, "Calc!App");
    EXPECT_EQ(workspace.windows[1].x, 2) << "falls back to the window's bounds";
    EXPECT_EQ(StateOf(workspace.windows[0]), WindowState::Maximized);
    const RECT frame = FrameOf(workspace.windows[0]);
    EXPECT_EQ(frame.right, 105);
}

TEST(WorkspaceRestore, MatchesByAppPreferringTheSameTitle)
{
    Workspace workspace;
    workspace.windows = {Saved("C:\\code.exe", "beta"), Saved("C:\\code.exe", "alpha"), Saved("C:\\term.exe")};
    const auto plan   = PlanRestore(workspace, {Open(10, L"C:\\CODE.exe", L"alpha"), Open(11, L"C:\\code.exe", L"beta"),
                                                Open(12, L"C:\\other.exe")});
    ASSERT_EQ(plan.moves.size(), 2u);
    EXPECT_EQ(plan.moves[0].saved, 0u);
    EXPECT_EQ(plan.moves[0].window, reinterpret_cast<HWND>(11));
    EXPECT_EQ(plan.moves[1].window, reinterpret_cast<HWND>(10)) << "app paths compare without case";
    EXPECT_EQ(plan.launches, std::vector<std::size_t>{2});
}

TEST(WorkspaceRestore, UsesEachWindowOnce)
{
    Workspace workspace;
    workspace.windows = {Saved("C:\\a.exe", "x"), Saved("C:\\a.exe", "y"), Saved("C:\\a.exe", "z")};
    const auto plan   = PlanRestore(workspace, {Open(1, L"C:\\a.exe", L"q"), Open(2, L"C:\\a.exe", L"y")});
    ASSERT_EQ(plan.moves.size(), 2u);
    EXPECT_EQ(plan.moves[0].window, reinterpret_cast<HWND>(1)) << "the most recent leftover";
    EXPECT_EQ(plan.moves[1].window, reinterpret_cast<HWND>(2));
    EXPECT_EQ(plan.launches, std::vector<std::size_t>{2});
}

TEST(WorkspaceRestore, PendingClaimsOnlyNewWindowsOfStartedApps)
{
    Workspace workspace;
    workspace.windows = {Saved("C:\\a.exe"), Saved("C:\\b.exe"), Saved("C:\\b.exe")};
    PendingRestore pending(workspace, {1, 2}, {Open(1, L"C:\\b.exe")}, PendingRestore::Clock::now());
    EXPECT_FALSE(pending.Claim(Open(1, L"C:\\b.exe"))) << "already there before the restore";
    EXPECT_FALSE(pending.Claim(Open(2, L"C:\\a.exe"))) << "not one being waited for";
    EXPECT_EQ(pending.Claim(Open(3, L"C:\\b.exe")), 1u);
    EXPECT_FALSE(pending.Claim(Open(3, L"C:\\b.exe"))) << "claimed once";
    EXPECT_FALSE(pending.Done());
    EXPECT_EQ(pending.Claim(Open(4, L"C:\\b.exe")), 2u);
    EXPECT_TRUE(pending.Done());
}

// ---- On real windows: save, move and close, restore, compare ------------

namespace
{
    class WorkspaceIntegration : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            m_previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            WNDCLASSEXW windowClass{};
            windowClass.cbSize        = sizeof(windowClass);
            windowClass.lpfnWndProc   = DefWindowProcW;
            windowClass.hInstance     = GetModuleHandleW(nullptr);
            windowClass.lpszClassName = L"AltTabPlus.WorkspaceTestWindow";
            RegisterClassExW(&windowClass);
            wchar_t path[MAX_PATH]{};
            GetModuleFileNameW(nullptr, path, MAX_PATH);
            m_exe = path;
        }
        void TearDown() override
        {
            for (HWND hwnd : m_windows)
                DestroyWindow(hwnd);
            Pump();
            if (m_previous)
                SetThreadDpiAwarenessContext(m_previous);
        }
        HWND Create(const wchar_t* title, int x, int y, int width, int height)
        {
            HWND hwnd = CreateWindowExW(0, L"AltTabPlus.WorkspaceTestWindow", title, WS_OVERLAPPEDWINDOW, x, y, width,
                                        height, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
            if (hwnd)
            {
                m_windows.push_back(hwnd);
                ShowWindow(hwnd, SW_SHOWNOACTIVATE);
                Pump();
            }
            return hwnd;
        }
        void Close(HWND hwnd)
        {
            DestroyWindow(hwnd);
            std::erase(m_windows, hwnd);
            Pump();
        }
        WindowInfo Info(HWND hwnd) const
        {
            WindowInfo info;
            info.hwnd    = hwnd;
            info.exePath = m_exe;
            wchar_t title[256]{};
            GetWindowTextW(hwnd, title, 256);
            info.title = title;
            info.state = IsZoomed(hwnd)   ? WindowState::Maximized
                         : IsIconic(hwnd) ? WindowState::Minimized
                                          : WindowState::Normal;
            DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &info.bounds, sizeof(info.bounds));
            return info;
        }
        static RECT Frame(HWND hwnd)
        {
            RECT frame{};
            DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame));
            return frame;
        }
        static void Pump()
        {
            for (int i = 0; i < 20; ++i)
            {
                MSG msg;
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
                    DispatchMessageW(&msg);
                Sleep(10);
            }
        }
        static void ExpectWithin2(const RECT& actual, const RECT& expected)
        {
            EXPECT_NEAR(actual.left, expected.left, 2);
            EXPECT_NEAR(actual.top, expected.top, 2);
            EXPECT_NEAR(actual.right, expected.right, 2);
            EXPECT_NEAR(actual.bottom, expected.bottom, 2);
        }

        Win32WindowActions actions;
        std::vector<HWND> m_windows;
        std::wstring m_exe;
        DPI_AWARENESS_CONTEXT m_previous = nullptr;
    };
}

TEST_F(WorkspaceIntegration, PutsMovedAndReopenedWindowsBack)
{
    HWND first  = Create(L"Workspace one", 120, 110, 640, 420);
    HWND second = Create(L"Workspace two", 300, 260, 500, 380);
    ASSERT_TRUE(first && second);
    const RECT firstFrame  = Frame(first);
    const RECT secondFrame = Frame(second);
    const auto workspace = CaptureWorkspace("test", "Test", {Info(first), Info(second)}, [this](HWND hwnd, RECT& frame)
                                            { return actions.NormalFrame(hwnd, frame); });
    ASSERT_EQ(workspace.windows.size(), 2u);

    // Move one, maximise it, and close the other.
    SetWindowPos(first, nullptr, 40, 40, 300, 200, SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(first, SW_MAXIMIZE);
    Close(second);
    Pump();

    const auto plan = PlanRestore(workspace, {Info(first)});
    ASSERT_EQ(plan.moves.size(), 1u);
    EXPECT_EQ(plan.moves[0].window, first);
    ASSERT_EQ(plan.launches, std::vector<std::size_t>{1});
    for (const auto& move : plan.moves)
        actions.Place(move.window, FrameOf(workspace.windows[move.saved]), StateOf(workspace.windows[move.saved]));

    // The app "starts" its window again somewhere else; the restore places it as it appears.
    PendingRestore pending(workspace, plan.launches, {Info(first)},
                           PendingRestore::Clock::now() + std::chrono::seconds(5));
    HWND reopened = Create(L"Workspace two", 700, 500, 300, 300);
    ASSERT_TRUE(reopened);
    const auto claimed = pending.Claim(Info(reopened));
    ASSERT_EQ(claimed, 1u);
    actions.Place(reopened, FrameOf(workspace.windows[*claimed]), StateOf(workspace.windows[*claimed]));
    EXPECT_TRUE(pending.Done());
    Pump();

    EXPECT_FALSE(IsZoomed(first));
    ExpectWithin2(Frame(first), firstFrame);
    ExpectWithin2(Frame(reopened), secondFrame);
}

TEST_F(WorkspaceIntegration, RestoresMaximisedWindowsMaximised)
{
    HWND window = Create(L"Workspace max", 150, 150, 600, 400);
    ASSERT_TRUE(window);
    const RECT normal = Frame(window);
    ShowWindow(window, SW_MAXIMIZE);
    Pump();
    const auto workspace = CaptureWorkspace("max", "", {Info(window)}, [this](HWND hwnd, RECT& frame)
                                            { return actions.NormalFrame(hwnd, frame); });
    ASSERT_EQ(workspace.windows.size(), 1u);
    EXPECT_EQ(workspace.windows[0].state, "maximized");
    ExpectWithin2(FrameOf(workspace.windows[0]), normal);

    ShowWindow(window, SW_RESTORE);
    SetWindowPos(window, nullptr, 50, 60, 300, 200, SWP_NOZORDER | SWP_NOACTIVATE);
    Pump();
    actions.Place(window, FrameOf(workspace.windows[0]), StateOf(workspace.windows[0]));
    Pump();
    EXPECT_TRUE(IsZoomed(window));
    ShowWindow(window, SW_RESTORE);
    Pump();
    ExpectWithin2(Frame(window), normal);
}

TEST(WorkspaceTabs, ReopenInTheirBrowser)
{
    WorkspaceWindow window;
    window.browser = "C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe";
    window.tabs    = {"https://a.example/", "file:///C:/secret", "https://b.example/x?y=1"};
    EXPECT_EQ(TabArguments(window), L"--new-window https://a.example/ https://b.example/x?y=1");
    window.browser = "C:\\Mozilla Firefox\\firefox.exe";
    EXPECT_EQ(TabArguments(window), L"-new-window https://a.example/ -new-tab https://b.example/x?y=1");
    window.browser = "C:\\Windows\\System32\\cmd.exe";
    EXPECT_TRUE(TabArguments(window).empty()) << "only browsers";
    window.browser = "chrome.exe";
    window.tabs    = {"--load-extension=C:/x"};
    EXPECT_TRUE(TabArguments(window).empty());
    window.tabs.assign(500, "https://example.com/" + std::string(200, 'a'));
    EXPECT_LE(TabArguments(window).size(), 30100u);
}

TEST(WorkspaceTabs, AreSavedAndRead)
{
    ::AltTabPlus::Customization::WorkspacesDocument document;
    document.workspaces.push_back({"w", "", {{"app", "title", 0, 0, 10, 10, "normal", "chrome.exe", {"https://a/"}}}});
    std::vector<::AltTabPlus::Settings::ValidationIssue> issues;
    EXPECT_EQ(
        ::AltTabPlus::Customization::ParseWorkspaces(::AltTabPlus::Customization::WorkspacesToJson(document), &issues)
            .workspaces,
        document.workspaces);
    EXPECT_TRUE(issues.empty());
}
