#include <gtest/gtest.h>

#include <Windows.h>
#include <dwmapi.h>

#include <algorithm>
#include <string>
#include <vector>

#include "AltTabPlus.WindowModel/MruList.h"
#include "AltTabPlus.WindowModel/WindowTracker.h"
#include "WindowModel/FakeWindowSystem.h"

using namespace AltTabPlus::WindowModel;
using AltTabPlus::Tests::FakeWindow;
using AltTabPlus::Tests::FakeWindowSystem;

namespace
{
    FakeWindow Titled(const wchar_t* title, DWORD pid = 100)
    {
        FakeWindow window;
        window.title = title;
        window.pid   = pid;
        return window;
    }

    class WindowTrackerTest : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            tracker.SetOnChanged([this] { ++changes; });
        }

        std::vector<std::wstring> Titles()
        {
            std::vector<std::wstring> titles;
            for (const auto& info : tracker.Snapshot())
            {
                titles.push_back(info.title);
            }
            return titles;
        }

        using Titles_t = std::vector<std::wstring>;

        FakeWindowSystem windows;
        WindowTracker::Options options;
        WindowTracker tracker{windows, options};
        int changes = 0;
    };
}

TEST(MruList, TouchAddAndRemove)
{
    MruList mru;
    const HWND a = reinterpret_cast<HWND>(0x10), b = reinterpret_cast<HWND>(0x20), c = reinterpret_cast<HWND>(0x30);
    mru.AddBack(a);
    mru.AddBack(b);
    mru.AddBack(a); // no duplicate
    EXPECT_EQ(mru.Order(), (std::vector<HWND>{a, b}));
    mru.Touch(b);
    EXPECT_EQ(mru.Order(), (std::vector<HWND>{b, a}));
    mru.AddBehindFront(c);
    EXPECT_EQ(mru.Order(), (std::vector<HWND>{b, c, a}));
    mru.Remove(c);
    EXPECT_EQ(mru.Order(), (std::vector<HWND>{b, a}));
    MruList empty;
    empty.AddBehindFront(a);
    EXPECT_EQ(empty.Order(), (std::vector<HWND>{a}));
}

TEST_F(WindowTrackerTest, FirstScanUsesZOrderWithForegroundFirst)
{
    windows.Add(Titled(L"Bottom"));
    const HWND middle = windows.Add(Titled(L"Middle"));
    windows.Add(Titled(L"Top"));
    FakeWindow tool = Titled(L"Tool");
    tool.exStyle    = WS_EX_TOOLWINDOW;
    windows.Add(tool);
    windows.SetForeground(middle); // also raises it

    tracker.Rescan();
    EXPECT_EQ(Titles(), (Titles_t{L"Middle", L"Top", L"Bottom"}));
    EXPECT_EQ(changes, 1);
    EXPECT_EQ(tracker.TrackedCount(), 3u);
    EXPECT_GT(tracker.Find(middle)->lastActivated, 0u);
}

TEST_F(WindowTrackerTest, EntriesCarryWindowAndProcessDetails)
{
    FakeWindow window = Titled(L"Report.docx - Word", 500);
    window.maximized  = true;
    windows.SetProcess(500, {true, L"C:\\Program Files\\Office\\WINWORD.EXE", true, L""});
    const HWND hwnd = windows.Add(window);
    tracker.Rescan();

    const auto snapshot = tracker.Snapshot();
    ASSERT_EQ(snapshot.size(), 1u);
    const WindowInfo& info = snapshot[0];
    EXPECT_EQ(info.hwnd, hwnd);
    EXPECT_EQ(info.appWindow, hwnd);
    EXPECT_EQ(info.processId, 500u);
    EXPECT_EQ(info.processName, L"WINWORD.EXE");
    EXPECT_EQ(info.exePath, L"C:\\Program Files\\Office\\WINWORD.EXE");
    EXPECT_TRUE(info.elevated);
    EXPECT_EQ(info.state, WindowState::Maximized);
    EXPECT_FALSE(info.uwp);
    EXPECT_EQ(info.IconKey(), info.exePath);
}

TEST_F(WindowTrackerTest, ProcessesAreQueriedOncePerProcess)
{
    windows.Add(Titled(L"A", 1));
    windows.Add(Titled(L"B", 1));
    windows.Add(Titled(L"C", 2));
    tracker.Rescan();
    tracker.Rescan();
    EXPECT_EQ(windows.ProcessQueries(), 2);
}

TEST_F(WindowTrackerTest, ForegroundMovesEntryToFront)
{
    const HWND a = windows.Add(Titled(L"A"));
    const HWND b = windows.Add(Titled(L"B"));
    windows.SetForeground(b);
    tracker.Rescan();
    ASSERT_EQ(Titles(), (Titles_t{L"B", L"A"}));

    changes = 0;
    tracker.OnEvent(WindowEvent::Foreground, a);
    EXPECT_EQ(Titles(), (Titles_t{L"A", L"B"}));
    EXPECT_EQ(changes, 1);
    EXPECT_GT(tracker.Find(a)->lastActivated, tracker.Find(b)->lastActivated);

    tracker.OnEvent(WindowEvent::Foreground, a); // already in front
    EXPECT_EQ(changes, 1);
}

TEST_F(WindowTrackerTest, FocusingADialogCreditsItsOwner)
{
    const HWND a = windows.Add(Titled(L"A"));
    const HWND b = windows.Add(Titled(L"B"));
    windows.SetForeground(b);
    tracker.Rescan();
    FakeWindow dialog = Titled(L"Save As");
    dialog.owner      = a;
    const HWND dlg    = windows.Add(dialog);

    tracker.OnEvent(WindowEvent::Foreground, dlg);
    EXPECT_EQ(Titles(), (Titles_t{L"A", L"B"}));
    EXPECT_EQ(tracker.Find(dlg), nullptr) << "the dialog has no entry of its own";
}

TEST_F(WindowTrackerTest, NewWindowAppearsBehindTheActiveOne)
{
    const HWND a = windows.Add(Titled(L"A"));
    windows.Add(Titled(L"B"));
    windows.SetForeground(a);
    tracker.Rescan();

    const HWND c = windows.Add(Titled(L"C"));
    tracker.OnEvent(WindowEvent::Shown, c);
    EXPECT_EQ(Titles(), (Titles_t{L"A", L"C", L"B"}));

    tracker.OnEvent(WindowEvent::Foreground, c);
    EXPECT_EQ(Titles(), (Titles_t{L"C", L"A", L"B"}));
}

TEST_F(WindowTrackerTest, HiddenDestroyedAndCloakedWindowsDisappear)
{
    const HWND a = windows.Add(Titled(L"A"));
    const HWND b = windows.Add(Titled(L"B"));
    const HWND c = windows.Add(Titled(L"C"));
    tracker.Rescan();
    ASSERT_EQ(tracker.TrackedCount(), 3u);

    windows.Get(a).visible = false;
    tracker.OnEvent(WindowEvent::Hidden, a);
    windows.Remove(b);
    tracker.OnEvent(WindowEvent::Destroyed, b);
    windows.Get(c).cloak = DWM_CLOAKED_SHELL;
    tracker.OnEvent(WindowEvent::CloakChanged, c);
    EXPECT_EQ(tracker.TrackedCount(), 0u);

    windows.Get(c).cloak = 0;
    tracker.OnEvent(WindowEvent::CloakChanged, c);
    EXPECT_EQ(Titles(), (Titles_t{L"C"}));
}

TEST_F(WindowTrackerTest, TitleChangesUpdateTheEntry)
{
    const HWND a = windows.Add(Titled(L"Loading"));
    tracker.Rescan();
    changes = 0;

    windows.Get(a).title = L"Inbox - Mail";
    tracker.OnEvent(WindowEvent::TitleChanged, a);
    EXPECT_EQ(Titles(), (Titles_t{L"Inbox - Mail"}));
    EXPECT_EQ(changes, 1);

    tracker.OnEvent(WindowEvent::TitleChanged, a); // nothing actually changed
    EXPECT_EQ(changes, 1);
}

TEST_F(WindowTrackerTest, UntitledWindowJoinsWhenItGetsATitle)
{
    const HWND a = windows.Add(Titled(L""));
    tracker.Rescan();
    EXPECT_EQ(tracker.TrackedCount(), 0u);
    windows.Get(a).title = L"Ready";
    tracker.OnEvent(WindowEvent::TitleChanged, a);
    EXPECT_EQ(Titles(), (Titles_t{L"Ready"}));
}

TEST_F(WindowTrackerTest, StateChangesAreTrackedForKnownWindowsOnly)
{
    const HWND a = windows.Add(Titled(L"A"));
    tracker.Rescan();
    windows.Get(a).minimized = true;
    tracker.OnEvent(WindowEvent::StateChanged, a);
    EXPECT_EQ(tracker.Find(a)->state, WindowState::Minimized);

    const HWND untracked = windows.Add(Titled(L"New"));
    tracker.OnEvent(WindowEvent::StateChanged, untracked);
    EXPECT_EQ(tracker.Find(untracked), nullptr) << "location events don't add windows";
}

TEST_F(WindowTrackerTest, FullscreenWindowsAreFlagged)
{
    FakeWindow game  = Titled(L"Game");
    game.bounds      = RECT{0, 0, 1920, 1080};
    const HWND hwnd  = windows.Add(game);
    const HWND other = windows.Add(Titled(L"Editor"));
    tracker.Rescan();
    EXPECT_TRUE(tracker.Find(hwnd)->fullscreen);
    EXPECT_FALSE(tracker.Find(other)->fullscreen);
}

TEST_F(WindowTrackerTest, MaximisedWindowCoveringTheMonitorIsNotFullscreen)
{
    // With an auto-hiding taskbar a maximised window covers the whole monitor.
    FakeWindow editor = Titled(L"Editor");
    editor.bounds     = RECT{0, 0, 1920, 1080};
    editor.maximized  = true;
    const HWND hwnd   = windows.Add(editor);
    tracker.Rescan();
    EXPECT_EQ(tracker.Find(hwnd)->state, WindowState::Maximized);
    EXPECT_FALSE(tracker.Find(hwnd)->fullscreen);
}

TEST_F(WindowTrackerTest, HungStateIsReadAtSnapshotTime)
{
    const HWND a = windows.Add(Titled(L"A"));
    tracker.Rescan();
    EXPECT_FALSE(tracker.Snapshot()[0].hung);
    windows.Get(a).hung = true;
    EXPECT_TRUE(tracker.Snapshot()[0].hung);
}

TEST_F(WindowTrackerTest, HideRuleFiltersSnapshotsButKeepsTracking)
{
    bool hideNotepad = true;
    WindowTracker::Options hiding;
    hiding.hide = [&](const WindowInfo& info) { return hideNotepad && info.processName == L"notepad.exe"; };
    WindowTracker filtered(windows, hiding);
    windows.SetProcess(7, {true, L"C:\\Windows\\notepad.exe", false, L""});
    const HWND notes = windows.Add(Titled(L"notes.txt - Notepad", 7));
    windows.Add(Titled(L"Other"));
    windows.SetForeground(notes);
    filtered.Rescan();

    ASSERT_EQ(filtered.Snapshot().size(), 1u);
    EXPECT_EQ(filtered.TrackedCount(), 2u);
    hideNotepad = false;
    filtered.RulesChanged();
    ASSERT_EQ(filtered.Snapshot().size(), 2u);
    EXPECT_EQ(filtered.Snapshot()[0].title, L"notes.txt - Notepad") << "kept its MRU position";
}

TEST_F(WindowTrackerTest, UwpFrameReportsTheHostedApp)
{
    windows.SetProcess(10, {true, L"C:\\Windows\\System32\\ApplicationFrameHost.exe", false, L""});
    windows.SetProcess(20, {true, L"C:\\Program Files\\WindowsApps\\Calc\\CalculatorApp.exe", false,
                            L"Microsoft.WindowsCalculator_8wekyb3d8bbwe!App"});
    FakeWindow frame = Titled(L"Calculator", 10);
    frame.className  = L"ApplicationFrameWindow";
    const HWND hwnd  = windows.Add(frame);
    FakeWindow core;
    core.className      = L"Windows.UI.Core.CoreWindow";
    core.pid            = 20;
    core.parent         = hwnd;
    const HWND coreHwnd = windows.Add(core);
    tracker.Rescan();

    const WindowInfo* info = tracker.Find(hwnd);
    ASSERT_NE(info, nullptr);
    EXPECT_TRUE(info->uwp);
    EXPECT_EQ(info->appWindow, coreHwnd);
    EXPECT_EQ(info->processId, 20u);
    EXPECT_EQ(info->processName, L"CalculatorApp.exe");
    EXPECT_EQ(info->appUserModelId, L"Microsoft.WindowsCalculator_8wekyb3d8bbwe!App");
    EXPECT_EQ(info->IconKey(), info->appUserModelId);
}

TEST_F(WindowTrackerTest, WindowAumidWinsOverProcessAumid)
{
    FakeWindow window = Titled(L"Terminal");
    window.aumid      = L"Custom.Window.Id";
    windows.SetProcess(100, {true, L"C:\\app.exe", false, L"Package!App"});
    const HWND hwnd = windows.Add(window);
    tracker.Rescan();
    EXPECT_EQ(tracker.Find(hwnd)->appUserModelId, L"Custom.Window.Id");
}

TEST_F(WindowTrackerTest, OwnerBecomingVisibleRemovesOwnedEntry)
{
    FakeWindow owner     = Titled(L"Owner");
    owner.visible        = false;
    const HWND ownerHwnd = windows.Add(owner);
    FakeWindow main      = Titled(L"Main");
    main.owner           = ownerHwnd;
    const HWND mainHwnd  = windows.Add(main);
    tracker.Rescan();
    ASSERT_NE(tracker.Find(mainHwnd), nullptr);

    windows.Get(ownerHwnd).visible = true;
    tracker.OnEvent(WindowEvent::Shown, ownerHwnd);
    EXPECT_EQ(tracker.Find(mainHwnd), nullptr);
    EXPECT_NE(tracker.Find(ownerHwnd), nullptr);
}

TEST_F(WindowTrackerTest, LaterRescanKeepsOrderAndPicksUpChanges)
{
    const HWND a = windows.Add(Titled(L"A"));
    const HWND b = windows.Add(Titled(L"B"));
    windows.SetForeground(b);
    tracker.Rescan();
    tracker.OnEvent(WindowEvent::Foreground, a);
    ASSERT_EQ(Titles(), (Titles_t{L"A", L"B"}));

    windows.Remove(b);
    windows.Add(Titled(L"C"));
    tracker.Rescan();
    EXPECT_EQ(Titles(), (Titles_t{L"A", L"C"}));
}

TEST_F(WindowTrackerTest, VersionIncrementsOnEveryChange)
{
    const auto start = tracker.Version();
    const HWND a     = windows.Add(Titled(L"A"));
    tracker.Rescan();
    EXPECT_EQ(tracker.Version(), start + 1);
    windows.Get(a).title = L"A2";
    tracker.OnEvent(WindowEvent::TitleChanged, a);
    EXPECT_EQ(tracker.Version(), start + 2);
}

TEST_F(WindowTrackerTest, AlwaysShowAdmitsToolWindowsButNotHiddenOnes)
{
    WindowTracker::Options showAll;
    showAll.alwaysShow = [](const WindowInfo& info) { return info.title.starts_with(L"Palette"); };
    WindowTracker showing(windows, showAll);
    FakeWindow palette = Titled(L"Palette");
    palette.exStyle    = WS_EX_TOOLWINDOW;
    windows.Add(palette);
    FakeWindow other = Titled(L"Other tool");
    other.exStyle    = WS_EX_TOOLWINDOW;
    windows.Add(other);
    FakeWindow hidden = Titled(L"Palette (hidden)");
    hidden.visible    = false;
    windows.Add(hidden);
    windows.Add(Titled(L"Normal"));

    showing.Rescan();
    std::vector<std::wstring> titles;
    for (const auto& info : showing.Snapshot())
        titles.push_back(info.title);
    std::sort(titles.begin(), titles.end());
    EXPECT_EQ(titles, (std::vector<std::wstring>{L"Normal", L"Palette"}));
}

TEST_F(WindowTrackerTest, EligibilitySettingsApplyWithoutARestart)
{
    windows.Add(Titled(L""));
    windows.Add(Titled(L"Notes"));
    tracker.Rescan();
    ASSERT_EQ(Titles(), (Titles_t{L"Notes"}));

    EligibilityOptions eligibility;
    eligibility.includeUntitled = true;
    tracker.SetEligibility(eligibility);
    EXPECT_EQ(Titles().size(), 2u);
    tracker.SetEligibility({});
    EXPECT_EQ(Titles(), (Titles_t{L"Notes"}));
}
