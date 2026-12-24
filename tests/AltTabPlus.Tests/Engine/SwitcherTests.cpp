#include <future>
#include <gtest/gtest.h>

#include <Windows.h>

#include <cctype>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Engine/Appearance.h"
#include "AltTabPlus.Engine/OverlayModel.h"
#include "AltTabPlus.Engine/Switcher.h"

using namespace AltTabPlus::Engine;
using namespace AltTabPlus::Input;
using namespace AltTabPlus::Customization;
using AltTabPlus::WindowModel::WindowInfo;
using namespace std::chrono_literals;

namespace
{
    HWND Handle(std::uintptr_t n)
    {
        return reinterpret_cast<HWND>(n * 16);
    }

    WindowInfo Window(std::uintptr_t n, const wchar_t* exe = L"C:\\app.exe", DWORD pid = 100)
    {
        WindowInfo info;
        info.hwnd        = Handle(n);
        info.title       = L"Window " + std::to_wstring(n);
        info.exePath     = exe;
        info.processName = L"app.exe";
        info.processId   = pid;
        return info;
    }

    class FakeActions : public IWindowActions
    {
    public:
        std::vector<std::string> calls;
        bool Close(HWND h) override { return Log("close", h); }
        bool Minimize(HWND h) override { return Log("minimize", h); }
        bool ToggleMaximize(HWND h) override { return Log("maximize", h); }
        bool MoveToMonitor(HWND h, MonitorDirection d) override
        {
            return Log(d == MonitorDirection::Next ? "monitor+" : "monitor-", h);
        }
        bool TerminateProcess(DWORD pid) override
        {
            calls.push_back("terminate " + std::to_string(pid));
            return true;
        }
        bool Snap(HWND h, SnapTarget target) override
        {
            return Log(("snap" + std::to_string(static_cast<int>(target))).c_str(), h);
        }
        bool SnapTo(HWND h, const CustomPosition& p) override { return Log(("place " + p.name).c_str(), h); }
        bool Tile(const std::vector<HWND>& windows) override
        {
            for (HWND h : windows)
                Log("tile", h);
            return true;
        }
        bool StackBehind(HWND h, HWND front) override
        {
            return Log(("behind" + std::to_string(reinterpret_cast<std::uintptr_t>(front) / 16)).c_str(), h);
        }
        bool Centre(HWND h) override { return Log("centre", h); }
        bool RestorePlacement(HWND h) override { return Log("restore", h); }
        bool MoveToMonitorNumber(HWND h, int n) override { return Log(("monitor" + std::to_string(n)).c_str(), h); }
        bool ToggleTopmost(HWND h) override { return Log("topmost", h); }
        bool CopyToClipboard(const std::wstring& text) override
        {
            copied = text;
            return true;
        }
        bool ShowInExplorer(const std::wstring& path) override
        {
            shown = path;
            return true;
        }
        bool NormalFrame(HWND, RECT&) override { return false; }
        bool Place(HWND h, const RECT&, AltTabPlus::WindowModel::WindowState) override { return Log("place", h); }
        std::wstring copied, shown;

    private:
        bool Log(const char* what, HWND h)
        {
            calls.push_back(std::string(what) + " " + std::to_string(reinterpret_cast<std::uintptr_t>(h) / 16));
            return true;
        }
    };

    class FakeHost : public ISwitcherHost
    {
    public:
        std::vector<WindowInfo> windows;
        bool inputOpen  = false;
        bool anchorHeld = true;
        HWND activated  = nullptr;
        int activations = 0;
        std::vector<std::chrono::milliseconds> ticks;
        std::vector<SnapshotPtr> published;
        FakeActions actions;

        std::vector<WindowInfo> CurrentWindows() override { return windows; }
        void SetInputOpen(bool open) override { inputOpen = open; }
        bool AnchorHeld(const ModifierSpec&) override { return anchorHeld; }
        void Activate(HWND hwnd) override
        {
            activated = hwnd;
            ++activations;
        }
        IWindowActions& Actions() override { return actions; }
        HWND OverlayWindow() override { return overlay; }
        std::map<HWND, AltTabPlus::Search::ScreenText> screen;
        const AltTabPlus::Search::ScreenText* TextOf(HWND hwnd) override
        {
            const auto found = screen.find(hwnd);
            return found == screen.end() ? nullptr : &found->second;
        }
        // A US keyboard, roughly: letters type lowercase, space types a space.
        std::wstring KeyText(const InputEvent& event) override
        {
            if (event.modifiers.leftCtrl || event.modifiers.rightCtrl)
                return {};
            if (event.vk >= 'A' && event.vk <= 'Z')
                return std::wstring(1, static_cast<wchar_t>(event.vk - 'A' + 'a'));
            if (event.vk == VK_SPACE)
                return L" ";
            if (event.vk == VK_OEM_PERIOD && (event.modifiers.leftShift || event.modifiers.rightShift))
                return L">";
            return {};
        }
        // The command palette.
        std::vector<LaunchableApp> apps;
        std::vector<AltTabPlus::WindowModel::DesktopInfo> desktops;
        int currentDesktop = 0;
        std::vector<std::wstring> launched;
        std::vector<std::pair<int, int>> desktopMoves;
        int madeSticky = 0;
        std::vector<LaunchableApp> PaletteApps() override { return apps; }
        std::vector<AltTabPlus::WindowModel::DesktopInfo> PaletteDesktops(int& current) override
        {
            current = currentDesktop;
            return desktops;
        }
        void Launch(const std::wstring& app) override { launched.push_back(app); }
        void GoToDesktop(int from, int to) override { desktopMoves.emplace_back(from, to); }
        void MakeInputSticky() override { ++madeSticky; }
        bool fullscreen = false;
        bool FullscreenAppInFront() override { return fullscreen; }
        int audioReads = 0;
        std::vector<std::string> muted;
        void ReadAudio() override { ++audioReads; }
        void SetMuted(std::vector<DWORD> processes, bool on) override
        {
            for (DWORD id : processes)
                muted.push_back((on ? "mute " : "unmute ") + std::to_string(id));
        }
        std::vector<HWND> gone;
        bool WindowExists(HWND h) override { return std::find(gone.begin(), gone.end(), h) == gone.end(); }
        HWND overlay     = nullptr;
        HMONITOR monitor = nullptr;
        HMONITOR SwitcherMonitor() override { return monitor; }
        bool portrait = false;
        bool IsPortrait(HMONITOR) override { return portrait; }
        std::shared_ptr<const LayoutDefinition> monitorLayout;
        std::shared_ptr<const LayoutDefinition> MonitorLayout(HMONITOR) override { return monitorLayout; }
        void ScheduleTick(std::chrono::milliseconds delay) override { ticks.push_back(delay); }
        void Publish(SnapshotPtr snapshot) override { published.push_back(std::move(snapshot)); }

        // Tabs
        bool tabsOn = false;
        AltTabPlus::Integrations::TabStore tabStore;
        int refreshes = 0;
        std::vector<std::pair<HWND, std::wstring>> activatedTabs;
        std::vector<std::pair<HWND, std::wstring>> closedTabs;
        const AltTabPlus::Integrations::TabStore* Tabs() override { return tabsOn ? &tabStore : nullptr; }
        void RefreshTabs(const std::vector<WindowInfo>&) override { ++refreshes; }
        void ActivateTab(const WindowInfo& window, const std::wstring& tab) override
        {
            activatedTabs.emplace_back(window.hwnd, tab);
        }
        void CloseTab(const WindowInfo& window, const std::wstring& tab) override
        {
            closedTabs.emplace_back(window.hwnd, tab);
        }

        // Search memory and recently closed windows
        SearchMemory memory;
        bool memoryOn     = false;
        int memoryChanges = 0;
        ClosedHistory closed;
        SearchMemory* Memory() override { return memoryOn ? &memory : nullptr; }
        void MemoryChanged() override { ++memoryChanges; }
        std::chrono::system_clock::time_point WallClock() override
        {
            return std::chrono::system_clock::time_point{} + std::chrono::hours(24 * 20000);
        }
        std::vector<SwitcherEntry> ClosedEntries() override { return BuildClosedEntries(closed); }
    };

    class SwitcherTest : public ::testing::Test
    {
    protected:
        static CommandRegistry BuiltInRegistry()
        {
            CommandRegistry registry;
            RegisterBuiltInCommands(registry);
            return registry;
        }

        void SetUp() override
        {
            host.windows = {Window(1), Window(2), Window(3), Window(4)};
            keymap = std::make_shared<const CompiledKeymap>(CompiledKeymap::Compile(DefaultWindowsKeymap(), registry));
            switcher.SetKeymap(keymap);
        }

        CommandIndex Id(std::string_view id) const { return registry.Find(id).value(); }

        // Hook events as the input system would send them, with Alt held.
        InputEvent Command(std::string_view id, bool shift = false)
        {
            InputEvent event;
            event.type                = InputEventType::Command;
            event.command             = Id(id);
            event.modifiers.leftAlt   = true;
            event.modifiers.leftShift = shift;
            event.anchor.alt          = Side::Either;
            if (id == CommandIds::OpenSticky)
            {
                event.anchor = {};
            }
            return event;
        }
        InputEvent Key(std::uint8_t vk, bool shift = false, bool ctrl = false)
        {
            InputEvent event;
            event.type                = InputEventType::KeyWhileOpen;
            event.vk                  = vk;
            event.down                = true;
            event.modifiers.leftAlt   = !switcher.Snapshot()->sticky;
            event.modifiers.leftShift = shift;
            event.modifiers.leftCtrl  = ctrl;
            event.anchor.alt          = switcher.Snapshot()->sticky ? Side::None : Side::Either;
            return event;
        }
        InputEvent Released()
        {
            InputEvent event;
            event.type = InputEventType::Released;
            return event;
        }

        void Send(const InputEvent& event) { switcher.OnInput(event, now); }
        void Advance(std::chrono::milliseconds by)
        {
            now += by;
            switcher.OnTick(now);
        }
        SnapshotPtr State() const { return switcher.Snapshot(); }
        HWND SelectedHwnd() const { return State()->Selected() ? State()->Selected()->window.hwnd : nullptr; }

        // Declaration order matters: the switcher attaches its handlers to the registry when constructed.
        CommandRegistry registry = BuiltInRegistry();
        FakeHost host;
        SwitcherOptions options;
        Switcher switcher{host, registry, options};
        std::shared_ptr<const CompiledKeymap> keymap;
        Clock::time_point now = Clock::time_point{} + 1h;
    };
}

TEST_F(SwitcherTest, AltTabOpensOnThePreviousWindowWithoutShowingYet)
{
    Send(Command(CommandIds::Open));
    EXPECT_EQ(State()->state, SwitcherState::Opening);
    EXPECT_FALSE(State()->OverlayVisible()) << "held back for the show delay";
    EXPECT_EQ(SelectedHwnd(), Handle(2));
    EXPECT_EQ(State()->entries.size(), 4u);
    EXPECT_TRUE(host.inputOpen);
    ASSERT_FALSE(host.ticks.empty());
    EXPECT_EQ(host.ticks.back(), options.showDelay);
}

TEST_F(SwitcherTest, QuickSwitchActivatesWithoutEverShowing)
{
    Send(Command(CommandIds::Open));
    now += 40ms; // released well inside the show delay
    Send(Released());
    EXPECT_EQ(host.activated, Handle(2));
    EXPECT_EQ(State()->state, SwitcherState::Idle);
    EXPECT_FALSE(host.inputOpen);
    for (const auto& snapshot : host.published)
    {
        EXPECT_FALSE(snapshot->OverlayVisible()) << "the overlay never appeared";
    }
}

TEST_F(SwitcherTest, OverlayAppearsAfterTheDelayThenReleaseActivates)
{
    Send(Command(CommandIds::Open));
    Advance(50ms);
    EXPECT_EQ(State()->state, SwitcherState::Opening);
    Advance(60ms);
    EXPECT_EQ(State()->state, SwitcherState::Visible);
    Send(Key(VK_TAB));
    EXPECT_EQ(SelectedHwnd(), Handle(3));
    Send(Released());
    EXPECT_EQ(host.activated, Handle(3));
    EXPECT_EQ(State()->state, SwitcherState::Idle);
}

TEST_F(SwitcherTest, TabWrapsAndShiftTabGoesBack)
{
    Send(Command(CommandIds::Open)); // on 2
    Send(Key(VK_TAB));               // 3
    Send(Key(VK_TAB));               // 4
    Send(Key(VK_TAB));               // wraps to 1
    EXPECT_EQ(SelectedHwnd(), Handle(1));
    Send(Key(VK_TAB, /*shift*/ true));
    EXPECT_EQ(SelectedHwnd(), Handle(4));
}

TEST_F(SwitcherTest, ReverseOpenStartsAtTheEnd)
{
    Send(Command(CommandIds::OpenReverse, true));
    EXPECT_EQ(SelectedHwnd(), Handle(4));
}

TEST_F(SwitcherTest, EscapeCancelsWithoutActivating)
{
    Send(Command(CommandIds::Open));
    Send(Key(VK_ESCAPE));
    EXPECT_EQ(State()->state, SwitcherState::Idle);
    EXPECT_EQ(host.activations, 0);
    EXPECT_FALSE(host.inputOpen);
    Send(Released()); // the later Alt release does nothing
    EXPECT_EQ(host.activations, 0);
}

TEST_F(SwitcherTest, StickyModeIgnoresReleaseAndActivatesOnEnter)
{
    Send(Command(CommandIds::OpenSticky));
    EXPECT_TRUE(State()->sticky);
    Send(Released());
    EXPECT_NE(State()->state, SwitcherState::Idle);
    Send(Key(VK_RIGHT));
    Send(Key(VK_RETURN));
    EXPECT_EQ(host.activated, Handle(3));
    EXPECT_EQ(State()->state, SwitcherState::Idle);
}

TEST_F(SwitcherTest, StickyModeClosesAfterLongIdle)
{
    Send(Command(CommandIds::OpenSticky));
    Advance(options.showDelay);
    Advance(options.stickyIdleTimeout);
    EXPECT_EQ(State()->state, SwitcherState::Idle);
    EXPECT_EQ(host.activations, 0);
}

TEST_F(SwitcherTest, MissedReleaseStillSwitches)
{
    Send(Command(CommandIds::Open));
    Advance(150ms);
    host.anchorHeld = false; // Alt is up, but no Released event arrived
    Advance(250ms);
    EXPECT_NE(State()->state, SwitcherState::Idle) << "waits for the grace period";
    Advance(options.missedReleaseGrace);
    EXPECT_EQ(State()->state, SwitcherState::Idle);
    EXPECT_EQ(host.activated, Handle(2));
}

TEST_F(SwitcherTest, HoldKeyAnchorIsNotStickyAndSkipsThePhysicalKeyCheck)
{
    InputEvent open = Command(CommandIds::Open);
    open.modifiers  = {};
    open.anchor     = {};
    open.anchorHold = VK_CAPITAL; // CapsLock+Tab
    Send(open);
    EXPECT_FALSE(State()->sticky);
    host.anchorHeld = false; // Windows never sees the swallowed Caps Lock as down
    Advance(options.missedReleaseGrace * 3);
    EXPECT_NE(State()->state, SwitcherState::Idle);
    Send(Released());
    EXPECT_EQ(State()->state, SwitcherState::Idle);
    EXPECT_EQ(host.activated, Handle(2));
}

TEST_F(SwitcherTest, ReleasingThenHoldingAgainResetsTheSafetyNet)
{
    Send(Command(CommandIds::Open));
    Advance(150ms);
    host.anchorHeld = false;
    Advance(250ms);
    host.anchorHeld = true;
    Advance(250ms);
    host.anchorHeld = false;
    Advance(250ms);
    EXPECT_NE(State()->state, SwitcherState::Idle);
}

TEST_F(SwitcherTest, SingleWindowSelectsItAndEmptyListDoesNotOpen)
{
    host.windows = {Window(1)};
    Send(Command(CommandIds::Open));
    EXPECT_EQ(SelectedHwnd(), Handle(1));
    Send(Key(VK_ESCAPE));

    host.windows.clear();
    Send(Command(CommandIds::Open));
    EXPECT_EQ(State()->state, SwitcherState::Idle);
    EXPECT_FALSE(host.inputOpen) << "the hook must stop swallowing keys";
}

TEST_F(SwitcherTest, CurrentAppModeShowsOnlyThatAppsWindows)
{
    host.windows = {Window(1, L"C:\\code.exe"), Window(2, L"C:\\chrome.exe"), Window(3, L"C:\\code.exe"),
                    Window(4, L"C:\\code.exe")};
    Send(Command(CommandIds::OpenCurrentApp));
    ASSERT_EQ(State()->entries.size(), 3u);
    EXPECT_EQ(State()->mode, SwitcherMode::CurrentApp);
    EXPECT_EQ(SelectedHwnd(), Handle(3));
}

TEST_F(SwitcherTest, NumberKeysAndGridNavigation)
{
    host.windows.clear();
    for (std::uintptr_t i = 1; i <= 20; ++i)
    {
        host.windows.push_back(Window(i));
    }
    Send(Command(CommandIds::Open));
    Send(Key('5'));
    EXPECT_EQ(State()->selected, 4);
    Send(Key(VK_DOWN));
    EXPECT_EQ(State()->selected, 4 + options.gridColumns);
    Send(Key(VK_UP));
    Send(Key(VK_UP));
    EXPECT_EQ(State()->selected, 0) << "clamped, no wrap";
    Send(Key(VK_END));
    EXPECT_EQ(State()->selected, 19);
    Send(Key(VK_HOME));
    EXPECT_EQ(State()->selected, 0);
    Send(Key(VK_NEXT)); // PageDown
    EXPECT_EQ(State()->selected, options.gridColumns * options.pageRows);
    Send(Key('9'));
    EXPECT_EQ(State()->selected, 8);
}

// ---- Search -----------------------------------------------------------

namespace
{
    WindowInfo Titled(std::uintptr_t n, const wchar_t* title)
    {
        WindowInfo info = Window(n);
        info.title      = title;
        return info;
    }
}

class SwitcherSearchTest : public SwitcherTest
{
protected:
    void SetUp() override
    {
        SwitcherTest::SetUp();
        host.windows = {Titled(1, L"Notepad"), Titled(2, L"Chrome"), Titled(3, L"Terminal"), Titled(4, L"Code")};
    }
    void Type(const char* text)
    {
        for (const char* c = text; *c; ++c)
            Send(Key(*c == ' ' ? VK_SPACE : static_cast<std::uint8_t>(std::toupper(*c))));
    }
    std::vector<std::wstring> Titles() const
    {
        std::vector<std::wstring> titles;
        for (const auto& entry : State()->entries)
            titles.push_back(entry.window.title);
        return titles;
    }
};

TEST_F(SwitcherSearchTest, TypingFiltersAndShowsTheOverlayAtOnce)
{
    Send(Command(CommandIds::Open));
    ASSERT_EQ(State()->state, SwitcherState::Opening);
    Type("ch");
    EXPECT_EQ(State()->state, SwitcherState::Visible) << "typing doesn't wait for the show delay";
    EXPECT_EQ(State()->search, L"ch");
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Chrome"}));
    EXPECT_EQ(State()->entries[0].titleMatches, (std::vector<AltTabPlus::Search::Range>{{0, 2}}));
}

TEST_F(SwitcherSearchTest, FindsWindowsByTheTextOnTheirScreen)
{
    using AltTabPlus::Search::ScreenText;
    host.screen[Handle(1)] = ScreenText(L"Shopping: bread and milk");
    host.screen[Handle(2)] = ScreenText(L"Terminal velocity");
    host.screen[Handle(3)] = ScreenText(L"terminal");
    Send(Command(CommandIds::Open));
    Type("bread");
    EXPECT_TRUE(Titles().empty()) << "off by default";
    Send(Key(VK_ESCAPE));
    Send(Key(VK_ESCAPE));
    SwitcherOptions::SearchOptions search;
    search.screenText = true;
    switcher.SetListOptions(search, SortMode::Recent, false);
    Send(Command(CommandIds::Open));
    Type("bread");
    ASSERT_EQ(Titles(), (std::vector<std::wstring>{L"Notepad"}));
    EXPECT_EQ(State()->entries[0].excerpt, L"Shopping: bread and milk");
    for (int i = 0; i < 5; ++i)
        Send(Key(VK_BACK));
    Type("terminal");
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Terminal", L"Chrome"})) << "titles first, each window once";
    EXPECT_TRUE(State()->entries[0].excerpt.empty());
}

TEST_F(SwitcherSearchTest, SelectionStaysWhileItsStillAResult)
{
    Send(Command(CommandIds::Open)); // selects Chrome, the previous window
    Type("c");
    ASSERT_EQ(Titles().size(), 2u); // Chrome and Code
    EXPECT_EQ(SelectedHwnd(), Handle(2));
    Type("o");
    EXPECT_EQ(SelectedHwnd(), Handle(2)) << "fuzzy: Chrome still matches c…o";
    Type("d");
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Code"}));
    EXPECT_EQ(SelectedHwnd(), Handle(4)) << "Chrome dropped out: the best result is selected";
}

TEST_F(SwitcherSearchTest, ReleasingAltSwitchesToTheResult)
{
    Send(Command(CommandIds::Open));
    Type("term");
    Send(Released());
    EXPECT_EQ(host.activated, Handle(3));
}

TEST_F(SwitcherSearchTest, NoResultsKeepsTheSwitcherOpenAndReleaseJustCloses)
{
    Send(Command(CommandIds::Open));
    Type("xyz");
    EXPECT_TRUE(State()->entries.empty());
    EXPECT_EQ(State()->selected, -1);
    EXPECT_EQ(State()->state, SwitcherState::Visible);
    switcher.OnWindowsChanged(now);
    EXPECT_EQ(State()->state, SwitcherState::Visible) << "no results isn't the same as no windows";
    Send(Released());
    EXPECT_EQ(State()->state, SwitcherState::Idle);
    EXPECT_EQ(host.activations, 0);
}

TEST_F(SwitcherSearchTest, BackspaceAndCtrlBackspaceEdit)
{
    Send(Command(CommandIds::Open));
    Type("note pad");
    EXPECT_EQ(State()->search, L"note pad");
    Send(Key(VK_BACK));
    EXPECT_EQ(State()->search, L"note pa");
    Send(Key(VK_BACK, false, true)); // Ctrl+Backspace
    EXPECT_EQ(State()->search, L"note ");
    Send(Key(VK_BACK, false, true));
    EXPECT_EQ(State()->search, L"");
    EXPECT_EQ(Titles().size(), 4u);
}

TEST_F(SwitcherSearchTest, EscapeClearsTheSearchFirstThenCloses)
{
    Send(Command(CommandIds::Open));
    Type("code");
    Send(Key(VK_ESCAPE));
    EXPECT_EQ(State()->search, L"");
    EXPECT_EQ(Titles().size(), 4u);
    EXPECT_NE(State()->state, SwitcherState::Idle);
    Send(Key(VK_ESCAPE));
    EXPECT_EQ(State()->state, SwitcherState::Idle);
    EXPECT_EQ(host.activations, 0);
}

TEST_F(SwitcherSearchTest, SearchSurvivesWindowChanges)
{
    Send(Command(CommandIds::Open));
    Type("c");
    host.windows.push_back(Titled(5, L"Calculator"));
    switcher.OnWindowsChanged(now);
    EXPECT_EQ(Titles().size(), 3u);
    EXPECT_EQ(SelectedHwnd(), Handle(2));
}

TEST_F(SwitcherSearchTest, TextInputModeTakesFocusAndGivesItBackOnCancel)
{
    host.overlay = Handle(99);
    Send(Command(CommandIds::Open));
    Send(Key('F', false, true)); // Ctrl+F
    EXPECT_TRUE(State()->textInput);
    EXPECT_TRUE(State()->sticky);
    EXPECT_EQ(State()->state, SwitcherState::Visible);
    EXPECT_FALSE(host.inputOpen) << "the hook lets keys through to the text box";
    EXPECT_EQ(host.activated, Handle(99)) << "the overlay takes the focus";

    switcher.SetSearchText(L"東京", now); // typed with an IME
    EXPECT_EQ(State()->search, L"東京");
    EXPECT_TRUE(State()->entries.empty());

    switcher.Execute(Id(CommandIds::Cancel), now); // clears the search
    EXPECT_EQ(State()->search, L"");
    switcher.Execute(Id(CommandIds::Cancel), now); // closes
    EXPECT_EQ(State()->state, SwitcherState::Idle);
    EXPECT_EQ(host.activated, Handle(1)) << "focus goes back to where it was";
    EXPECT_FALSE(State()->textInput);
}

TEST_F(SwitcherTest, WindowActionsApplyToTheSelection)
{
    Send(Command(CommandIds::Open)); // on 2
    Send(Key('W', false, true));     // Ctrl+W
    Send(Key('M', false, true));     // Ctrl+M
    Send(Key('X', false, true));     // Ctrl+X
    Send(Key(VK_RIGHT, true));       // Shift+Right
    Send(Key(VK_DELETE));
    EXPECT_EQ(host.actions.calls,
              (std::vector<std::string>{"close 2", "minimize 2", "maximize 2", "monitor+ 2", "close 2"}));
    EXPECT_NE(State()->state, SwitcherState::Idle) << "actions keep the switcher open";
}

TEST_F(SwitcherTest, CloseAppClosesEveryWindowOfThatApp)
{
    host.windows = {Window(1, L"C:\\a.exe"), Window(2, L"C:\\b.exe"), Window(3, L"C:\\b.exe"), Window(4, L"C:\\a.exe")};
    Send(Command(CommandIds::Open)); // on 2 (b.exe)
    Send(Key('Q', false, true));
    EXPECT_EQ(host.actions.calls, (std::vector<std::string>{"close 2", "close 3"}));
}

TEST_F(SwitcherTest, ClosedWindowLeavesTheListAndSelectionStaysValid)
{
    Send(Command(CommandIds::Open));
    Send(Key(VK_END)); // on 4
    host.windows.pop_back();
    switcher.OnWindowsChanged(now);
    EXPECT_EQ(State()->entries.size(), 3u);
    EXPECT_EQ(State()->selected, 2);

    Send(Key(VK_HOME)); // on 1
    host.windows.erase(host.windows.begin() + 1);
    switcher.OnWindowsChanged(now);
    EXPECT_EQ(SelectedHwnd(), Handle(1)) << "selection follows its window";

    host.windows.clear();
    switcher.OnWindowsChanged(now);
    EXPECT_EQ(State()->state, SwitcherState::Idle) << "nothing left to show";
}

TEST_F(SwitcherTest, EndProcessNeedsConfirmation)
{
    host.windows[1].processId = 777;
    Send(Command(CommandIds::Open));  // on 2
    Send(Key(VK_DELETE, true, true)); // Ctrl+Shift+Delete
    EXPECT_EQ(State()->confirmTerminateProcessId, 777u);
    EXPECT_EQ(State()->confirmTerminateName, L"app.exe");
    EXPECT_TRUE(host.actions.calls.empty());

    Send(Key(VK_ESCAPE)); // cancels the confirmation only
    EXPECT_FALSE(State()->confirmTerminateProcessId.has_value());
    EXPECT_NE(State()->state, SwitcherState::Idle);

    Send(Key(VK_DELETE, true, true));
    Send(Key(VK_RETURN)); // confirms
    EXPECT_EQ(host.actions.calls, (std::vector<std::string>{"terminate 777"}));
    EXPECT_EQ(host.activations, 0) << "Enter confirmed, it didn't switch";
}

TEST_F(SwitcherTest, OtherKeysDropAPendingConfirmation)
{
    Send(Command(CommandIds::Open));
    Send(Key(VK_DELETE, true, true));
    Send(Key(VK_TAB));
    EXPECT_FALSE(State()->confirmTerminateProcessId.has_value());
    Send(Key(VK_RETURN));
    EXPECT_TRUE(host.actions.calls.empty());
    EXPECT_EQ(host.activations, 1);
}

TEST_F(SwitcherTest, PinnedWindowsComeFirstButSelectionStartsOnThePreviousWindow)
{
    Send(Command(CommandIds::Open));
    Send(Key(VK_END));           // on 4
    Send(Key('P', false, true)); // pin it
    EXPECT_EQ(State()->entries.front().window.hwnd, Handle(4));
    EXPECT_TRUE(State()->entries.front().pinned);
    EXPECT_EQ(SelectedHwnd(), Handle(4)) << "selection follows the pinned window";
    Send(Key(VK_ESCAPE));

    Send(Command(CommandIds::Open));
    EXPECT_EQ(State()->entries.front().window.hwnd, Handle(4)) << "pin lasts";
    EXPECT_EQ(SelectedHwnd(), Handle(2)) << "still starts on the previous window";
}

TEST_F(SwitcherTest, CheatSheetToggles)
{
    Send(Command(CommandIds::Open));
    Send(Key(VK_OEM_2, true)); // Shift+/ = ?
    EXPECT_TRUE(State()->showCheatSheet);
    EXPECT_EQ(State()->keymap, keymap);
    Send(Key(VK_OEM_2, true));
    EXPECT_FALSE(State()->showCheatSheet);
}

TEST_F(SwitcherTest, FocusMovingElsewhereCancels)
{
    Send(Command(CommandIds::Open));
    switcher.OnForegroundChanged(Handle(1), now); // the window that was already active
    EXPECT_NE(State()->state, SwitcherState::Idle);
    switcher.OnForegroundChanged(Handle(3), now); // the user clicked another window
    EXPECT_EQ(State()->state, SwitcherState::Idle);
    EXPECT_EQ(host.activations, 0);
}

TEST_F(SwitcherTest, FocusChangeRightAfterOurOwnActionIsIgnored)
{
    Send(Command(CommandIds::Open));
    Send(Key(VK_HOME));          // on 1, the active window
    Send(Key('W', false, true)); // closing it moves focus
    switcher.OnForegroundChanged(Handle(2), now + 100ms);
    EXPECT_NE(State()->state, SwitcherState::Idle);
}

TEST_F(SwitcherTest, PressingTheOpenShortcutAgainSteps)
{
    Send(Command(CommandIds::Open));
    Send(Command(CommandIds::Open)); // e.g. raced the hook's open flag
    EXPECT_EQ(SelectedHwnd(), Handle(3));
}

TEST_F(SwitcherTest, SnapshotsAreVersionedAndOnlyPublishedOnChange)
{
    const auto before = host.published.size();
    Send(Command(CommandIds::Open));
    const auto afterOpen = host.published.size();
    EXPECT_GT(afterOpen, before);
    Advance(50ms); // nothing changed yet
    EXPECT_EQ(host.published.size(), afterOpen);
    Advance(60ms); // became visible
    EXPECT_EQ(host.published.size(), afterOpen + 1);
    for (std::size_t i = 1; i < host.published.size(); ++i)
    {
        EXPECT_GT(host.published[i]->version, host.published[i - 1]->version);
    }
}

TEST_F(SwitcherTest, ExecuteRunsCommandsDirectly)
{
    switcher.Execute(Id(CommandIds::OpenSticky), now);
    EXPECT_TRUE(State()->sticky) << "no anchor from a click: sticky";
    switcher.Execute(Id(CommandIds::Next), now);
    switcher.Execute(Id(CommandIds::Activate), now);
    EXPECT_EQ(host.activated, Handle(3));
}

// ---- Layouts --------------------------------------------------------------------------------

namespace
{
    // A host that places entries with the real layout engine on a 1920x1040 monitor at 100%.
    class LayoutHost : public FakeHost
    {
    public:
        int geometryCalls = 0;
        std::shared_ptr<const LayoutGeometry> ComputeGeometry(const LayoutDefinition& layout,
                                                              const std::vector<SwitcherEntry>& entries, int selected,
                                                              bool searchVisible) override
        {
            ++geometryCalls;
            return std::make_shared<const LayoutGeometry>(ComputeLayout(
                layout, MakeGeometryInput(entries, selected, RECT{0, 0, 1920, 1040}, 96, POINT{}, searchVisible)));
        }
    };

    class SwitcherLayoutTest : public ::testing::Test
    {
    protected:
        static CommandRegistry BuiltInRegistry()
        {
            CommandRegistry registry;
            RegisterBuiltInCommands(registry);
            return registry;
        }

        void SetUp() override
        {
            for (std::uintptr_t i = 1; i <= 20; ++i)
            {
                host.windows.push_back(Window(i));
            }
            switcher.SetKeymap(
                std::make_shared<const CompiledKeymap>(CompiledKeymap::Compile(DefaultWindowsKeymap(), registry)));
        }

        void Use(LayoutDefinition layout)
        {
            switcher.SetAppearance(std::make_shared<const LayoutDefinition>(std::move(layout)), nullptr);
        }

        void Send(std::string_view id)
        {
            InputEvent event;
            event.type       = InputEventType::Command;
            event.command    = registry.Find(id).value();
            event.anchor.alt = Side::Either;
            switcher.OnInput(event, now);
        }
        void Key(std::uint8_t vk)
        {
            InputEvent event;
            event.type       = InputEventType::KeyWhileOpen;
            event.vk         = vk;
            event.down       = true;
            event.anchor.alt = switcher.Snapshot()->sticky ? Side::None : Side::Either;
            switcher.OnInput(event, now);
        }
        int Selected() const { return switcher.Snapshot()->selected; }

        CommandRegistry registry = BuiltInRegistry();
        LayoutHost host;
        Switcher switcher{host, registry};
        Clock::time_point now = Clock::time_point{} + 1h;
    };
}

TEST_F(SwitcherLayoutTest, ListLayoutMovesOneRowAtATime)
{
    Use(Catalog().LoadLayout("search-list"));
    Send(CommandIds::Open);
    Key('5');
    ASSERT_EQ(Selected(), 4);
    Key(VK_DOWN);
    EXPECT_EQ(Selected(), 5) << "a list has one column, not the fallback grid's six";
    Key(VK_UP);
    EXPECT_EQ(Selected(), 4);
    Key(VK_LEFT);
    EXPECT_EQ(Selected(), 4) << "nothing to the left in a list";

    const auto geometry = switcher.Snapshot()->geometry;
    ASSERT_TRUE(geometry);
    EXPECT_EQ(geometry->items.size(), 20u);
    Key(VK_HOME);
    Key(VK_NEXT); // PageDown
    EXPECT_EQ(Selected(), geometry->PageSize());
}

TEST_F(SwitcherLayoutTest, GridLayoutUsesItsOwnColumns)
{
    Use(Catalog().LoadLayout("grid"));
    Send(CommandIds::Open);
    Key('1');
    Key(VK_DOWN);
    const auto geometry = switcher.Snapshot()->geometry;
    ASSERT_TRUE(geometry);
    EXPECT_EQ(Selected(), geometry->columns);
}

TEST_F(SwitcherLayoutTest, GeometryIsOnlyRecomputedWhenEntriesChange)
{
    Use(Catalog().LoadLayout("grid"));
    Send(CommandIds::Open);
    const int calls = host.geometryCalls;
    Key(VK_RIGHT);
    Key(VK_DOWN);
    Key(VK_TAB);
    EXPECT_EQ(host.geometryCalls, calls);
    host.windows.pop_back();
    switcher.OnWindowsChanged(now);
    EXPECT_EQ(host.geometryCalls, calls + 1);
    EXPECT_EQ(switcher.Snapshot()->geometry->items.size(), 19u);
}

TEST_F(SwitcherLayoutTest, LayoutBehaviourOverridesDelayStickyAndWrap)
{
    LayoutDefinition layout      = Catalog().LoadLayout("grid");
    layout.behaviour.showDelayMs = 0;
    layout.behaviour.sticky      = true;
    layout.behaviour.wrapAround  = false;
    Use(layout);

    Send(CommandIds::Open);
    EXPECT_EQ(switcher.State(), SwitcherState::Visible) << "no show delay";
    EXPECT_TRUE(switcher.Snapshot()->sticky);
    Key(VK_END);
    Key(VK_TAB);
    EXPECT_EQ(Selected(), 19) << "no wrap-around";

    InputEvent released;
    released.type = InputEventType::Released;
    switcher.OnInput(released, now);
    EXPECT_EQ(switcher.State(), SwitcherState::Visible) << "sticky: releasing Alt doesn't switch";
}

TEST_F(SwitcherLayoutTest, SnapshotsCarryLayoutAndThemeButNoGeometryWhenIdle)
{
    auto theme = std::make_shared<const ResolvedTheme>(ResolveTheme(Catalog().LoadTheme("nord"), true, {}));
    switcher.SetAppearance(std::make_shared<const LayoutDefinition>(Catalog().LoadLayout("compact")), theme);
    auto snapshot = switcher.Snapshot();
    ASSERT_TRUE(snapshot->layout);
    EXPECT_EQ(snapshot->layout->name, "compact");
    EXPECT_EQ(snapshot->theme, theme);
    EXPECT_FALSE(snapshot->geometry);

    Send(CommandIds::Open);
    EXPECT_TRUE(switcher.Snapshot()->geometry);
    Send(CommandIds::Cancel);
    EXPECT_FALSE(switcher.Snapshot()->geometry);
}

// ---- Hint keys --------------------------------------------------------

TEST_F(SwitcherSearchTest, HintKeysPickWindowsByLabel)
{
    Send(Command(CommandIds::Open));
    EXPECT_FALSE(State()->hintsShown) << "hint mode is on a key by default";
    Send(Key(VK_OEM_1)); // ;
    EXPECT_TRUE(State()->hintsShown);
    EXPECT_EQ(State()->state, SwitcherState::Visible) << "showing hints shows the overlay";
    // Labels follow MRU order: Notepad a, Chrome s, Terminal d, Code f.
    EXPECT_EQ(State()->entries[2].hintLabel, L"d");
    Type("d");
    EXPECT_EQ(host.activated, Handle(3));
    EXPECT_EQ(State()->state, SwitcherState::Idle);
}

TEST_F(SwitcherSearchTest, HintLabelsStayTheSameAcrossOpens)
{
    Send(Command(CommandIds::Open));
    const std::wstring chrome = State()->entries[1].hintLabel;
    Send(Key(VK_ESCAPE));
    std::swap(host.windows[0], host.windows[1]); // Chrome becomes the most recent
    Send(Command(CommandIds::Open));
    EXPECT_EQ(State()->entries[0].window.hwnd, Handle(2));
    EXPECT_EQ(State()->entries[0].hintLabel, chrome);
}

TEST_F(SwitcherSearchTest, TogglingHintsOffGoesBackToSearching)
{
    Send(Command(CommandIds::Open));
    Send(Key(VK_OEM_1));
    Send(Key(VK_OEM_1));
    EXPECT_FALSE(State()->hintsShown);
    Type("ch");
    EXPECT_EQ(State()->search, L"ch");
}

TEST_F(SwitcherSearchTest, MouseSelectTargetsAnEntry)
{
    Send(Command(CommandIds::Open));
    switcher.Execute(Id(CommandIds::Select), now, 3);
    EXPECT_EQ(SelectedHwnd(), Handle(4));
    switcher.Execute(Id(CommandIds::CloseWindow), now, 0);
    EXPECT_EQ(host.actions.calls.back(), "close 1") << "a click acts on the card clicked";
}

TEST_F(SwitcherSearchTest, ThePointerTakesTheKeyboardFocusLookAway)
{
    Send(Command(CommandIds::Open));
    EXPECT_FALSE(State()->pointerSelection);
    switcher.Execute(Id(CommandIds::Select), now, 3);
    EXPECT_TRUE(State()->pointerSelection) << "a hover or click selected it";
    Send(Command(CommandIds::Next));
    EXPECT_FALSE(State()->pointerSelection) << "the keyboard moved it again";
    switcher.Execute(Id(CommandIds::Select), now, 1);
    Send(Command(CommandIds::Cancel));
    Send(Command(CommandIds::Open));
    EXPECT_FALSE(State()->pointerSelection) << "each opening starts from the keyboard";
}

// ---- Monitors and desktops ---------------------------------------

namespace
{
    HMONITOR Monitor(std::uintptr_t n)
    {
        return reinterpret_cast<HMONITOR>(n * 16);
    }
}

TEST_F(SwitcherLayoutTest, PerMonitorLayoutGroupsByMonitorCurrentFirst)
{
    host.windows.resize(4);
    for (std::size_t i = 0; i < 4; ++i)
    {
        host.windows[i].monitorNumber = i % 2 == 0 ? 2 : 1; // MRU: 2, 1, 2, 1
        host.windows[i].monitor       = Monitor(static_cast<std::uintptr_t>(host.windows[i].monitorNumber));
    }
    LayoutDefinition grouped = Catalog().LoadLayout("grid");
    grouped.groupBy          = GroupBy::Monitor;
    Use(grouped);
    Send(CommandIds::Open);
    const auto snapshot = switcher.Snapshot();
    ASSERT_EQ(snapshot->entries.size(), 4u);
    EXPECT_EQ(snapshot->entries[0].groupLabel, L"Monitor 2") << "the most recent window's monitor first";
    EXPECT_EQ(snapshot->entries[1].groupLabel, L"Monitor 2");
    EXPECT_EQ(snapshot->entries[2].groupLabel, L"Monitor 1");
    EXPECT_EQ(snapshot->entries[0].window.hwnd, Handle(1)) << "MRU order kept within a section";
    EXPECT_EQ(snapshot->entries[1].window.hwnd, Handle(3));
    EXPECT_EQ(snapshot->entries[2].group, 1);
    ASSERT_TRUE(snapshot->geometry);
    EXPECT_EQ(snapshot->geometry->headers.size(), 2u);
}

TEST_F(SwitcherLayoutTest, SearchingShowsOneRankedListEvenWhenGrouped)
{
    host.windows.resize(2);
    host.windows[0].title         = L"Alpha";
    host.windows[1].title         = L"Beta";
    host.windows[0].monitorNumber = 1;
    host.windows[1].monitorNumber = 2;
    auto layout                   = Catalog().LoadLayout("grid");
    layout.groupBy                = AltTabPlus::Customization::GroupBy::Monitor;
    Use(layout);
    Send(CommandIds::Open);
    switcher.SetSearchText(L"bet", now);
    ASSERT_EQ(switcher.Snapshot()->entries.size(), 1u);
    EXPECT_TRUE(switcher.Snapshot()->entries[0].groupLabel.empty());
}

TEST_F(SwitcherLayoutTest, GroupByDesktopUsesDesktopNames)
{
    host.windows.resize(3);
    const wchar_t* names[] = {L"Work", L"Games", L"Work"};
    for (std::size_t i = 0; i < 3; ++i)
    {
        host.windows[i].desktopName   = names[i];
        host.windows[i].desktopNumber = names[i][0] == L'W' ? 1 : 2;
    }
    auto layout    = Catalog().LoadLayout("grid");
    layout.groupBy = AltTabPlus::Customization::GroupBy::Desktop;
    Use(layout);
    Send(CommandIds::Open);
    const auto& entries = switcher.Snapshot()->entries;
    EXPECT_EQ(entries[0].groupLabel, L"Work");
    EXPECT_EQ(entries[1].groupLabel, L"Work");
    EXPECT_EQ(entries[2].groupLabel, L"Games");
}

TEST_F(SwitcherTest, MonitorFilterShowsOnlyTheSwitchersMonitor)
{
    host.monitor = Monitor(1);
    for (std::size_t i = 0; i < host.windows.size(); ++i)
        host.windows[i].monitor = Monitor(i < 2 ? 1 : 2);
    Send(Command(CommandIds::Open));
    EXPECT_EQ(State()->entries.size(), 4u) << "off by default";
    Send(Key('M', true, true)); // Ctrl+Shift+M
    EXPECT_TRUE(State()->monitorOnly);
    EXPECT_EQ(State()->entries.size(), 2u);
    Send(Key('M', true, true));
    EXPECT_EQ(State()->entries.size(), 4u);
}

TEST_F(SwitcherTest, RulesNamePinAndPlaceEntries)
{
    RulesDocument document;
    AppRule third;
    third.match.title = "^Window 3$";
    third.position    = 1;
    third.displayName = "Three";
    third.accent      = "#FF0000";
    AppRule fourth;
    fourth.match.title = "^Window 4$";
    fourth.pin         = true;
    document.rules     = {third, fourth};
    switcher.SetRules(AppRules::Compile(document));

    Send(Command(CommandIds::Open));
    const auto& entries = State()->entries;
    ASSERT_EQ(entries.size(), 4u);
    EXPECT_EQ(entries[0].window.hwnd, Handle(3)) << "fixed first place";
    EXPECT_EQ(entries[1].window.hwnd, Handle(4)) << "pinned ahead of the rest";
    EXPECT_TRUE(entries[1].pinned);
    EXPECT_EQ(EntryAppName(entries[0]), L"Three");
    EXPECT_EQ(EntryAppName(entries[2]), L"app");
    ASSERT_TRUE(entries[0].accent);
    EXPECT_EQ(entries[0].accent->r, 255);
}

TEST_F(SwitcherTest, PortraitMonitorsGetThePortraitLayout)
{
    auto main    = std::make_shared<LayoutDefinition>();
    main->name   = "grid";
    auto tall    = std::make_shared<LayoutDefinition>();
    tall->name   = "search-list";
    host.monitor = Monitor(1);
    switcher.SetAppearance(main, nullptr, tall);

    Send(Command(CommandIds::Open));
    ASSERT_TRUE(State()->layout);
    EXPECT_EQ(State()->layout->name, "grid");
    Send(Key(VK_ESCAPE));

    host.portrait = true;
    Send(Command(CommandIds::Open));
    EXPECT_EQ(State()->layout->name, "search-list");
    Send(Key(VK_ESCAPE));

    switcher.SetAppearance(main, nullptr); // no portrait layout set
    Send(Command(CommandIds::Open));
    EXPECT_EQ(State()->layout->name, "grid");
}

// ---- Tabs --------------------------------------------------------------

namespace
{
    using AltTabPlus::Integrations::TabInfo;
    using TabMode = SwitcherOptions::TabMode;

    class SwitcherTabsTest : public SwitcherTest
    {
    protected:
        void SetUp() override
        {
            SwitcherTest::SetUp();
            host.tabsOn = true;
            switcher.SetTabOptions(TabMode::Recent, 3);
            const auto at = Clock::time_point{};
            // Window 1 (in front): the user went through Alpha, Beta, then Gamma.
            UseTabs(1, {L"Alpha", L"Beta", L"Gamma"}, {0, 1, 2}, at);
            // Window 2: Yankee, then X-ray.
            UseTabs(2, {L"X-ray", L"Yankee"}, {1, 0}, at);
        }
        // Each index in `order` was the selected tab when the window lost the foreground.
        void UseTabs(std::uintptr_t window, std::vector<std::wstring> titles, std::vector<int> order,
                     Clock::time_point at)
        {
            for (int selected : order)
            {
                std::vector<TabInfo> tabs;
                for (int i = 0; i < static_cast<int>(titles.size()); ++i)
                    tabs.push_back({TabId(window, i), titles[static_cast<std::size_t>(i)], i, i == selected});
                host.tabStore.Update(Handle(window), tabs, true, at);
            }
        }
        static std::wstring TabId(std::uintptr_t window, int i)
        {
            return std::to_wstring(window) + L"." + std::to_wstring(i);
        }
        std::vector<std::wstring> Titles() const
        {
            std::vector<std::wstring> titles;
            for (const auto& entry : State()->entries)
                titles.push_back(entry.window.title);
            return titles;
        }
        void Type(const char* text)
        {
            for (const char* c = text; *c; ++c)
                Send(Key(static_cast<std::uint8_t>(std::toupper(static_cast<unsigned char>(*c)))));
        }
    };
}

TEST_F(SwitcherTabsTest, RecentTabsFollowTheirWindowNewestFirst)
{
    Send(Command(CommandIds::Open));
    // Recent (not selected): Yankee, Beta, Alpha; the selected tabs are their windows.
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Window 1", L"Beta", L"Alpha", L"Window 2", L"Yankee", L"Window 3",
                                                   L"Window 4"}));
    EXPECT_EQ(SelectedHwnd(), Handle(2)) << "still starts on the previous window, not a tab";
    EXPECT_EQ(State()->Selected()->kind, EntryKind::Window);
    EXPECT_EQ(host.refreshes, 1) << "asked for fresh tab lists without waiting";
    const auto& tab = State()->entries[1];
    EXPECT_EQ(tab.kind, EntryKind::Tab);
    EXPECT_EQ(tab.windowTitle, L"Window 1");
    EXPECT_TRUE(tab.hintLabel.empty()) << "hint keys pick windows";
}

TEST_F(SwitcherTabsTest, RecentCountLimitsTheTabs)
{
    switcher.SetTabOptions(TabMode::Recent, 1);
    Send(Command(CommandIds::Open));
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Window 1", L"Window 2", L"Yankee", L"Window 3", L"Window 4"}));
}

TEST_F(SwitcherTabsTest, ChoosingATabActivatesItsWindowThenTheTab)
{
    Send(Command(CommandIds::Open)); // on Window 2
    Send(Key(VK_TAB));               // Yankee
    ASSERT_EQ(State()->Selected()->kind, EntryKind::Tab);
    Send(Released());
    EXPECT_EQ(host.activated, Handle(2));
    ASSERT_EQ(host.activatedTabs.size(), 1u);
    EXPECT_EQ(host.activatedTabs[0], std::make_pair(Handle(2), TabId(2, 1)));
}

TEST_F(SwitcherTabsTest, AllModeListsEveryOtherTab)
{
    switcher.SetTabOptions(TabMode::All, 3);
    host.tabStore.Update(Handle(3), {{L"3.0", L"Mine", 0, true}, {L"3.1", L"Never used", 1, false}}, false, now);
    Send(Command(CommandIds::Open));
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Window 1", L"Beta", L"Alpha", L"Window 2", L"Yankee", L"Window 3",
                                                   L"Never used", L"Window 4"}));
}

TEST_F(SwitcherTabsTest, ByAppKeepsEachAppTogether)
{
    host.windows = {Window(1, L"C:\\browser.exe"), Window(2, L"C:\\notes.exe"), Window(3, L"C:\\browser.exe")};
    switcher.SetTabOptions(TabMode::ByApp, 3);
    Send(Command(CommandIds::Open));
    EXPECT_EQ(Titles(),
              (std::vector<std::wstring>{L"Window 1", L"Beta", L"Alpha", L"Window 3", L"Window 2", L"Yankee"}));
}

TEST_F(SwitcherTabsTest, OffMeansWindowsOnly)
{
    switcher.SetTabOptions(TabMode::Off, 3);
    Send(Command(CommandIds::Open));
    EXPECT_EQ(State()->entries.size(), 4u);
    EXPECT_EQ(host.refreshes, 0) << "no reads at all";
}

TEST_F(SwitcherTabsTest, SearchFindsTabsByTitle)
{
    Send(Command(CommandIds::Open));
    Type("yank");
    ASSERT_FALSE(State()->entries.empty());
    EXPECT_EQ(State()->Selected()->window.title, L"Yankee");
    EXPECT_EQ(State()->Selected()->kind, EntryKind::Tab);
}

TEST_F(SwitcherTabsTest, TabPrefixShowsOnlyTabs)
{
    Send(Command(CommandIds::OpenSticky));
    switcher.SetSearchText(L"tab:", now);
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Beta", L"Alpha", L"Yankee"}));
    switcher.SetSearchText(L"tab: alp", now);
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Alpha"}));
    switcher.SetSearchText(L"window", now);
    EXPECT_EQ(State()->entries.size(), 4u) << "without the prefix, windows match";
}

TEST_F(SwitcherTabsTest, CtrlWOnATabClosesTheTabNotTheWindow)
{
    Send(Command(CommandIds::Open));
    Send(Key(VK_TAB)); // Yankee
    Send(Key('W', false, true));
    EXPECT_TRUE(host.actions.calls.empty()) << "the window stays";
    ASSERT_EQ(host.closedTabs.size(), 1u);
    EXPECT_EQ(host.closedTabs[0].second, TabId(2, 1));
    const auto titles = Titles();
    EXPECT_EQ(std::count(titles.begin(), titles.end(), L"Yankee"), 0) << "gone from the list at once";
    EXPECT_NE(State()->state, SwitcherState::Idle);
}

TEST_F(SwitcherTabsTest, TabsThatArriveLaterAreAddedUntilTheUserMoves)
{
    host.tabStore = {};
    Send(Command(CommandIds::Open));
    EXPECT_EQ(State()->entries.size(), 4u);
    UseTabs(2, {L"X-ray", L"Yankee"}, {1, 0}, now);
    switcher.OnTabsChanged(now);
    EXPECT_EQ(State()->entries.size(), 5u);
    EXPECT_EQ(SelectedHwnd(), Handle(2));
    EXPECT_EQ(State()->Selected()->kind, EntryKind::Window) << "the selection didn't move";

    Send(Key(VK_TAB)); // the user moves: nothing changes under them any more
    UseTabs(1, {L"Alpha", L"Beta"}, {0, 1}, now);
    switcher.OnTabsChanged(now);
    EXPECT_EQ(State()->entries.size(), 5u);
}

TEST_F(SwitcherTabsTest, TabsThatArriveWhileSearchingJoinTheResults)
{
    host.tabStore = {};
    Send(Command(CommandIds::OpenSticky));
    switcher.SetSearchText(L"yank", now);
    EXPECT_TRUE(State()->entries.empty());
    UseTabs(2, {L"X-ray", L"Yankee"}, {1, 0}, now);
    switcher.OnTabsChanged(now);
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Yankee"}));
    EXPECT_EQ(State()->selected, 0) << "Enter goes to it";

    // Something already selected stays selected.
    host.tabStore = {};
    switcher.SetSearchText(L"window", now);
    Send(Key(VK_DOWN));
    const HWND selected = SelectedHwnd();
    UseTabs(3, {L"One", L"Window window"}, {1, 0}, now);
    switcher.OnTabsChanged(now);
    EXPECT_EQ(SelectedHwnd(), selected);
    EXPECT_EQ(State()->Selected()->kind, EntryKind::Window);
    EXPECT_EQ(State()->entries.size(), 5u);
}

TEST_F(SwitcherTabsTest, CloseAppClosesEachWindowOnce)
{
    host.windows = {Window(1), Window(2)};
    Send(Command(CommandIds::Open));
    Send(Key('Q', false, true)); // close app (all are app.exe)
    EXPECT_EQ(host.actions.calls, (std::vector<std::string>{"close 1", "close 2"}));
}

TEST(ResolveTabMode, AutoFollowsWindows)
{
    using M = SwitcherOptions::TabMode;
    EXPECT_EQ(ResolveTabMode("auto", 7, std::nullopt).mode, M::Recent);
    EXPECT_EQ(ResolveTabMode("auto", 7, std::nullopt).recent, 3) << "Windows' default: 3 tabs";
    EXPECT_EQ(ResolveTabMode("auto", 7, 1).mode, M::All);
    EXPECT_EQ(ResolveTabMode("auto", 7, 2).recent, 5);
    EXPECT_EQ(ResolveTabMode("auto", 7, 3).mode, M::Off) << "Don't show tabs";
    EXPECT_EQ(ResolveTabMode("recent", 7, 3).mode, M::Recent) << "an explicit choice wins";
    EXPECT_EQ(ResolveTabMode("recent", 7, 3).recent, 7);
    EXPECT_EQ(ResolveTabMode("byApp", 3, 3).mode, M::ByApp);
    EXPECT_EQ(ResolveTabMode("off", 3, 1).mode, M::Off);
}

TEST(AppIdentity, ExecutableMakesBrowserProfilesOneApp)
{
    WindowInfo profile     = Window(1, L"C:\\Edge\\msedge.exe");
    profile.appUserModelId = L"MSEdge.Work";
    WindowInfo other       = Window(2, L"C:\\Edge\\msedge.exe");
    other.appUserModelId   = L"MSEdge";
    EXPECT_NE(AppKey(profile), AppKey(other)) << "by default each profile is its own app";
    SetAppIdentity(AppIdentity::Executable);
    EXPECT_EQ(AppKey(profile), AppKey(other));
    WindowInfo store     = Window(3, L"C:\\Windows\\ApplicationFrameHost.exe");
    store.uwp            = true;
    store.appUserModelId = L"Microsoft.WindowsCalculator";
    EXPECT_EQ(AppKey(store), L"Microsoft.WindowsCalculator") << "Store apps keep their id";
    SetAppIdentity(AppIdentity::AppId);
}

TEST_F(SwitcherTabsTest, GroupedShowsTabCountsAndExpandsOnCommand)
{
    switcher.SetTabOptions(TabMode::Grouped, 3, 0ms);
    Send(Command(CommandIds::Open)); // on Window 2
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Window 1", L"Window 2", L"Window 3", L"Window 4"}));
    EXPECT_EQ(State()->entries[0].tabCount, 3);
    EXPECT_EQ(State()->entries[1].tabCount, 2);
    EXPECT_EQ(State()->entries[2].tabCount, 0);

    Send(Key(VK_RIGHT, false, true)); // Ctrl+Right
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Window 1", L"Window 2", L"Yankee", L"Window 3", L"Window 4"}));
    EXPECT_EQ(SelectedHwnd(), Handle(2));

    Send(Key(VK_TAB)); // into the group
    EXPECT_EQ(State()->Selected()->window.title, L"Yankee");
    Send(Key(VK_LEFT, false, true)); // Ctrl+Left folds it, back on the window
    EXPECT_EQ(State()->entries.size(), 4u);
    EXPECT_EQ(SelectedHwnd(), Handle(2));
    EXPECT_EQ(State()->Selected()->kind, EntryKind::Window);
}

TEST_F(SwitcherTabsTest, GroupedFoldsWhenTheSelectionLeavesIt)
{
    switcher.SetTabOptions(TabMode::Grouped, 3, 0ms);
    Send(Command(CommandIds::Open));
    Send(Key(VK_RIGHT, false, true));
    Send(Key(VK_TAB)); // Yankee
    Send(Key(VK_TAB)); // Window 3: the group closes
    EXPECT_EQ(State()->entries.size(), 4u);
    EXPECT_EQ(SelectedHwnd(), Handle(3));
}

TEST_F(SwitcherTabsTest, GroupedOpensAfterRestingOnAWindow)
{
    switcher.SetTabOptions(TabMode::Grouped, 3, 600ms);
    Send(Command(CommandIds::Open));
    Advance(110ms); // visible
    Advance(300ms);
    EXPECT_EQ(State()->entries.size(), 4u) << "not yet";
    Advance(300ms);
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Window 1", L"Window 2", L"Yankee", L"Window 3", L"Window 4"}));
    EXPECT_EQ(SelectedHwnd(), Handle(2));
}

TEST_F(SwitcherTabsTest, ExpandDoesNothingOutsideGroupedMode)
{
    Send(Command(CommandIds::Open));
    const auto before = Titles();
    Send(Key(VK_RIGHT, false, true));
    EXPECT_EQ(Titles(), before);
}

TEST_F(SwitcherTest, AProfilesMonitorLayoutComesFirst)
{
    auto main     = std::make_shared<LayoutDefinition>();
    main->name    = "grid";
    auto tall     = std::make_shared<LayoutDefinition>();
    tall->name    = "search-list";
    auto wide     = std::make_shared<LayoutDefinition>();
    wide->name    = "row";
    host.monitor  = Monitor(1);
    host.portrait = true;
    switcher.SetAppearance(main, nullptr, tall);
    host.monitorLayout = wide;
    Send(Command(CommandIds::Open));
    EXPECT_EQ(State()->layout->name, "row");
    Send(Key(VK_ESCAPE));
    host.monitorLayout = nullptr;
    Send(Command(CommandIds::Open));
    EXPECT_EQ(State()->layout->name, "search-list");
}

// ---- Command palette ----------------------------------------------------------------------------

class SwitcherPaletteTest : public SwitcherSearchTest
{
protected:
    void SetUp() override
    {
        SwitcherSearchTest::SetUp();
        host.apps           = {{L"Calculator", L"Microsoft.WindowsCalculator_8wekyb3d8bbwe!App"},
                               {L"Paint", L"Microsoft.Paint_8wekyb3d8bbwe!App"}};
        host.desktops       = {{GUID{1}, 1, L"Desktop 1"}, {GUID{2}, 2, L"Work"}, {GUID{3}, 3, L"Desktop 3"}};
        host.currentDesktop = 1;
    }
    const PaletteItem* SelectedItem() const
    {
        return State()->Selected() ? State()->Selected()->palette.get() : nullptr;
    }
    void Enter() { Send(Key(VK_RETURN)); }
};

TEST_F(SwitcherPaletteTest, OpensAtOnceWithCommandsForTheWindowInFront)
{
    Send(Command(CommandIds::OpenPalette));
    EXPECT_EQ(State()->state, SwitcherState::Visible) << "no show delay for the palette";
    EXPECT_EQ(State()->mode, SwitcherMode::Palette);
    EXPECT_TRUE(State()->sticky);
    ASSERT_NE(SelectedItem(), nullptr);
    EXPECT_EQ(SelectedItem()->kind, PaletteKind::Command);
    EXPECT_EQ(SelectedItem()->command, CommandIds::CloseWindow);
    EXPECT_EQ(SelectedItem()->window, Handle(1)) << "the window that was in front";
    EXPECT_EQ(State()->entries[0].window.hwnd, nullptr) << "palette items aren't windows";
    EXPECT_EQ(State()->entries[0].displayName, L"Notepad") << "says which window it acts on";
}

TEST_F(SwitcherPaletteTest, ListsOtherDesktopsAndAppsAfterTheCommands)
{
    Send(Command(CommandIds::OpenPalette));
    std::vector<std::wstring> desktopsAndApps;
    for (const auto& entry : State()->entries)
    {
        if (entry.palette->kind != PaletteKind::Command)
            desktopsAndApps.push_back(entry.window.title);
    }
    EXPECT_EQ(desktopsAndApps, (std::vector<std::wstring>{L"Go to Work", L"Go to Desktop 3", L"Calculator", L"Paint"}))
        << "not the current desktop; apps alphabetical";
}

TEST_F(SwitcherPaletteTest, SearchingAndEnterRunTheCommandOnTheTarget)
{
    Send(Command(CommandIds::OpenPalette));
    Type("minim");
    ASSERT_NE(SelectedItem(), nullptr);
    EXPECT_EQ(SelectedItem()->command, CommandIds::Minimize);
    Enter();
    EXPECT_EQ(host.actions.calls, (std::vector<std::string>{"minimize 1"}));
    EXPECT_EQ(State()->state, SwitcherState::Idle);
    EXPECT_EQ(State()->mode, SwitcherMode::AllWindows) << "the next Alt+Tab is the switcher again";
    EXPECT_EQ(host.activations, 0) << "running a command doesn't switch windows";
}

TEST_F(SwitcherPaletteTest, LaunchesAnApp)
{
    Send(Command(CommandIds::OpenPalette));
    Type("calc");
    Enter();
    EXPECT_EQ(host.launched, (std::vector<std::wstring>{L"Microsoft.WindowsCalculator_8wekyb3d8bbwe!App"}));
    EXPECT_EQ(State()->state, SwitcherState::Idle);
}

TEST_F(SwitcherPaletteTest, GoesToADesktop)
{
    Send(Command(CommandIds::OpenPalette));
    Type("go to work");
    Enter();
    EXPECT_EQ(host.desktopMoves, (std::vector<std::pair<int, int>>{{1, 2}}));
}

TEST_F(SwitcherPaletteTest, EndProcessStillAsksFirst)
{
    host.windows[0].processId = 4242;
    Send(Command(CommandIds::OpenPalette));
    Type("end proc");
    ASSERT_NE(SelectedItem(), nullptr);
    ASSERT_EQ(SelectedItem()->command, CommandIds::TerminateProcess);
    Enter();
    EXPECT_EQ(State()->confirmTerminateProcessId, 4242u);
    EXPECT_NE(State()->state, SwitcherState::Idle);
    EXPECT_TRUE(host.actions.calls.empty());
    Enter();
    EXPECT_EQ(host.actions.calls, (std::vector<std::string>{"terminate 4242"}));
    EXPECT_EQ(State()->state, SwitcherState::Idle);
}

TEST_F(SwitcherPaletteTest, CloseAppClosesEveryWindowOfTheTargetsApp)
{
    host.windows = {Window(1, L"C:\\a.exe"), Window(2, L"C:\\b.exe"), Window(3, L"C:\\a.exe")};
    Send(Command(CommandIds::OpenPalette));
    Type("close app");
    ASSERT_EQ(SelectedItem()->command, CommandIds::CloseApp);
    Enter();
    EXPECT_EQ(host.actions.calls, (std::vector<std::string>{"close 1", "close 3"}));
}

TEST_F(SwitcherPaletteTest, GreaterThanInTheSwitcherActsOnTheSelectedWindow)
{
    Send(Command(CommandIds::Open)); // Alt held, Chrome (2) selected
    ASSERT_EQ(SelectedHwnd(), Handle(2));
    Send(Key(VK_OEM_PERIOD, true)); // ">"
    EXPECT_EQ(State()->mode, SwitcherMode::Palette);
    EXPECT_EQ(State()->state, SwitcherState::Visible);
    EXPECT_TRUE(State()->sticky);
    EXPECT_EQ(host.madeSticky, 1) << "releasing Alt mustn't run the selected command";
    EXPECT_EQ(State()->search, L"") << "the > itself isn't searched for";
    ASSERT_NE(SelectedItem(), nullptr);
    EXPECT_EQ(SelectedItem()->window, Handle(2));

    host.inputOpen = false; // the hook let go as Alt came up
    Send(Released());
    EXPECT_EQ(host.activations, 0);
    EXPECT_NE(State()->state, SwitcherState::Idle);
    EXPECT_TRUE(host.inputOpen) << "takes the keyboard back";

    Send(Key(VK_BACK)); // deleting the > goes back to the windows
    EXPECT_EQ(State()->mode, SwitcherMode::AllWindows);
    EXPECT_EQ(SelectedHwnd(), Handle(2));
    EXPECT_EQ(State()->entries.size(), 4u);
}

TEST_F(SwitcherPaletteTest, NoMatchMeansEnterDoesNothing)
{
    Send(Command(CommandIds::OpenPalette));
    Type("zzzzqqq");
    EXPECT_TRUE(State()->entries.empty());
    Enter();
    EXPECT_TRUE(host.actions.calls.empty());
    EXPECT_TRUE(host.launched.empty());
    EXPECT_NE(State()->state, SwitcherState::Idle) << "stays open to fix the search";
}

TEST_F(SwitcherPaletteTest, WindowChangesDontReplaceTheList)
{
    Send(Command(CommandIds::OpenPalette));
    const auto count = State()->entries.size();
    host.windows.pop_back();
    switcher.OnWindowsChanged(now);
    EXPECT_EQ(State()->entries.size(), count);
    EXPECT_EQ(State()->mode, SwitcherMode::Palette);
}

TEST_F(SwitcherPaletteTest, UsesThePaletteLayout)
{
    auto main     = std::make_shared<LayoutDefinition>();
    main->name    = "grid";
    auto palette  = std::make_shared<LayoutDefinition>();
    palette->name = "palette";
    switcher.SetAppearance(main, nullptr);
    switcher.SetPaletteLayout(palette);
    Send(Command(CommandIds::OpenPalette));
    EXPECT_EQ(State()->layout->name, "palette");
    Send(Key(VK_ESCAPE));
    Send(Command(CommandIds::Open));
    EXPECT_EQ(State()->layout->name, "grid");
}

TEST_F(SwitcherPaletteTest, TextBoxSearchStartingWithGreaterThanSelectsTheBestItem)
{
    Send(Command(CommandIds::OpenSticky));
    switcher.SetSearchText(L">mi", now);
    EXPECT_EQ(State()->mode, SwitcherMode::Palette);
    EXPECT_EQ(State()->search, L"mi");
    EXPECT_EQ(State()->selected, 0);
    ASSERT_NE(SelectedItem(), nullptr);
    EXPECT_EQ(SelectedItem()->command, CommandIds::Minimize);
}

// ---- Search extensions ----------------------------------------------------

class SwitcherFilterTest : public SwitcherSearchTest
{
protected:
    void SetUp() override
    {
        SwitcherSearchTest::SetUp();
        host.windows[0].monitorNumber = 1;
        host.windows[1].monitorNumber = 2;
        host.windows[2].monitorNumber = 2;
        host.windows[3].monitorNumber = 1;
        host.windows[0].desktopNumber = 1;
        host.windows[1].desktopNumber = 1;
        host.windows[2].desktopNumber = 2;
        host.windows[3].desktopNumber = 2;
        host.windows[2].processName   = L"WindowsTerminal.exe";
        host.windows[2].exePath       = L"C:\\Apps\\WindowsTerminal.exe";
    }
    void Search(const wchar_t* text) { switcher.SetSearchText(text, now); }
};

TEST_F(SwitcherFilterTest, MonitorAndDesktopFiltersShowChips)
{
    Send(Command(CommandIds::Open));
    Search(L"@2");
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Chrome", L"Terminal"}));
    ASSERT_EQ(State()->chips.size(), 1u);
    EXPECT_EQ(State()->chips[0].label, L"Monitor 2");
    EXPECT_EQ(State()->chips[0].searchWithout, L"");
    Search(L"@2 #2");
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Terminal"}));
    EXPECT_EQ(State()->chips.size(), 2u);
}

TEST_F(SwitcherFilterTest, AppFilterAndTextTogether)
{
    Send(Command(CommandIds::Open));
    Search(L"app:windowsterm t");
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Terminal"}));
    Search(L"app:nothing");
    EXPECT_TRUE(Titles().empty());
}

TEST_F(SwitcherFilterTest, FilterAppCommandTogglesTheSelectedApp)
{
    Send(Command(CommandIds::Open));
    switcher.Execute(Id(CommandIds::Select), now, 2); // Terminal
    switcher.Execute(Id(CommandIds::FilterApp), now);
    EXPECT_EQ(State()->search, L"app:WindowsTerminal ");
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Terminal"}));
    switcher.Execute(Id(CommandIds::FilterApp), now);
    EXPECT_EQ(State()->search, L"");
    EXPECT_EQ(Titles().size(), 4u);
}

TEST_F(SwitcherFilterTest, ClearKeepsTheTypedText)
{
    Send(Command(CommandIds::Open));
    Search(L"@2 chr");
    switcher.Execute(Id(CommandIds::FilterClear), now);
    EXPECT_EQ(State()->search, L"chr");
    EXPECT_TRUE(State()->chips.empty());
}

TEST_F(SwitcherFilterTest, SortCycleOrdersByTitleAndShowsAChip)
{
    Send(Command(CommandIds::Open));
    for (int i = 0; i < 4; ++i)
        switcher.Execute(Id(CommandIds::SortCycle), now); // app, monitor, desktop, title
    EXPECT_EQ(State()->sort, SortMode::Title);
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Chrome", L"Code", L"Notepad", L"Terminal"}));
    ASSERT_FALSE(State()->chips.empty());
    EXPECT_EQ(State()->chips.back().label, L"Sorted by title");
    EXPECT_EQ(State()->chips.back().command, std::string(CommandIds::SortCycle));
    switcher.Execute(Id(CommandIds::SortCycle), now);
    EXPECT_EQ(State()->sort, SortMode::Recent);
    EXPECT_EQ(Titles()[0], L"Notepad");
}

TEST_F(SwitcherFilterTest, SortByMonitorKeepsRecencyWithinAMonitor)
{
    SwitcherOptions::SearchOptions search;
    switcher.SetListOptions(search, SortMode::Monitor, false);
    Send(Command(CommandIds::Open));
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Notepad", L"Code", L"Chrome", L"Terminal"}));
}

TEST_F(SwitcherFilterTest, ExtraFieldsFindWindowsByTheirPath)
{
    SwitcherOptions::SearchOptions search;
    search.typos = false; // "apps" is nearly "app", the name of these test apps
    switcher.SetListOptions(search, SortMode::Recent, false);
    Send(Command(CommandIds::Open));
    Search(L"apps");
    EXPECT_TRUE(Titles().empty()) << "the exe path isn't searched by default";
    search.exePath = true;
    switcher.SetListOptions(search, SortMode::Recent, false);
    Search(L"apps ");
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Terminal"}));
}

TEST_F(SwitcherFilterTest, LearnedShortcutsPutTheLastChoiceFirst)
{
    host.memoryOn = true;
    Send(Command(CommandIds::OpenSticky));
    Search(L"c");
    ASSERT_GE(Titles().size(), 2u);
    const std::wstring picked = Titles()[1];
    switcher.Execute(Id(CommandIds::Select), now, 1);
    switcher.Execute(Id(CommandIds::Activate), now);
    EXPECT_EQ(host.memoryChanges, 1);
    ASSERT_NE(host.memory.ChoiceFor(L"c"), nullptr);

    Send(Command(CommandIds::OpenSticky));
    Search(L"c");
    EXPECT_EQ(Titles()[0], picked);
}

TEST_F(SwitcherFilterTest, NothingIsLearnedWithoutMemory)
{
    Send(Command(CommandIds::OpenSticky));
    Search(L"c");
    switcher.Execute(Id(CommandIds::Activate), now);
    EXPECT_EQ(host.memoryChanges, 0);
}

TEST_F(SwitcherFilterTest, ClosedWindowsShowWithClosedFilter)
{
    host.closed.Add(ToClosedWindow(Titled(9, L"Old notes"), L"Notes", host.WallClock()));
    Send(Command(CommandIds::Open));
    EXPECT_EQ(Titles().size(), 4u) << "not shown unless asked";
    Search(L"closed:");
    ASSERT_EQ(Titles(), (std::vector<std::wstring>{L"Old notes"}));
    EXPECT_EQ(State()->entries[0].kind, EntryKind::Closed);
    EXPECT_EQ(State()->chips[0].label, L"Recently closed");
    switcher.Execute(Id(CommandIds::Activate), now);
    ASSERT_EQ(host.launched.size(), 1u);
    EXPECT_EQ(host.launched[0], L"C:\\app.exe");
    EXPECT_EQ(host.activated, nullptr);
}

TEST_F(SwitcherFilterTest, ClosedWindowsCanBeTheLastSection)
{
    host.closed.Add(ToClosedWindow(Titled(9, L"Old notes"), L"Notes", host.WallClock()));
    SwitcherOptions::SearchOptions search;
    switcher.SetListOptions(search, SortMode::Recent, true);
    Send(Command(CommandIds::Open));
    ASSERT_EQ(Titles().size(), 5u);
    EXPECT_EQ(State()->entries.back().kind, EntryKind::Closed);
}

TEST_F(SwitcherFilterTest, HistoryShowOpensOnTheClosedWindows)
{
    host.closed.Add(ToClosedWindow(Titled(9, L"Old notes"), L"Notes", host.WallClock()));
    switcher.Execute(Id(CommandIds::HistoryShow), now);
    EXPECT_NE(State()->state, SwitcherState::Idle);
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Old notes"}));
}

TEST_F(SwitcherFilterTest, UnifiedResultsAddApps)
{
    LaunchableApp calculator;
    calculator.name   = L"Calculator";
    calculator.appKey = L"Microsoft.WindowsCalculator_8wekyb3d8bbwe!App";
    host.apps         = {calculator};
    Send(Command(CommandIds::Open));
    Search(L"calc");
    EXPECT_TRUE(Titles().empty()) << "off by default";
    SwitcherOptions::SearchOptions search;
    search.unified = true;
    switcher.SetListOptions(search, SortMode::Recent, false);
    Search(L"calc ");
    ASSERT_EQ(State()->entries.size(), 1u);
    EXPECT_EQ(State()->entries[0].kind, EntryKind::App);
}

// ---- Placement and more window actions ----------------------------------

TEST_F(SwitcherTest, PlacementCommandsActOnTheSelectionAndStayOpen)
{
    Send(Command(CommandIds::OpenSticky));
    switcher.Execute(Id(CommandIds::Select), now, 2);
    switcher.Execute(Id(CommandIds::SnapLeft), now);
    switcher.Execute(Id(CommandIds::SnapBottomRight), now);
    switcher.Execute(Id(CommandIds::Centre), now);
    switcher.Execute(Id(CommandIds::RestorePlacement), now);
    EXPECT_EQ(host.actions.calls, (std::vector<std::string>{"snap0 3", "snap7 3", "centre 3", "restore 3"}));
    EXPECT_NE(State()->state, SwitcherState::Idle);
}

TEST_F(SwitcherTest, MoveToMonitorNumberIsAttachedPerBinding)
{
    Keymap withNumbers = DefaultWindowsKeymap();
    withNumbers.Add("Ctrl+Shift+2", "window.moveToMonitor:2");
    withNumbers.Add("Ctrl+Alt+3", "desktop.goto:3");
    const auto added = RegisterAppCommands(registry, withNumbers);
    ASSERT_EQ(added.size(), 2u);
    EXPECT_EQ(registry.Info(added[0]).scope, CommandScope::WhileOpen);
    EXPECT_EQ(registry.Info(added[1]).scope, CommandScope::Global);
    Send(Command(CommandIds::OpenSticky));
    switcher.MoveSelectedToMonitor(2);
    EXPECT_EQ(host.actions.calls.back(), "monitor2 2");
}

TEST(NumberTarget, ReadsOnlyPlainNumbers)
{
    EXPECT_EQ(NumberTarget("desktop.goto:3", kDesktopGotoPrefix), 3);
    EXPECT_EQ(NumberTarget("window.moveToMonitor:12", kMoveToMonitorPrefix), 12);
    for (const char* id : {"desktop.goto:", "desktop.goto:0", "desktop.goto:01", "desktop.goto:x", "desktop.goto:100",
                           "desktop.goto:-1", "app.focus:3"})
        EXPECT_FALSE(NumberTarget(id, kDesktopGotoPrefix)) << id;
}

TEST_F(SwitcherTest, AlwaysOnTopShowsItsBadgeAtOnce)
{
    Send(Command(CommandIds::OpenSticky));
    switcher.Execute(Id(CommandIds::ToggleTopmost), now);
    ASSERT_EQ(host.actions.calls.back(), "topmost 2");
    EXPECT_TRUE(State()->Selected()->window.topmost);
    switcher.Execute(Id(CommandIds::ToggleTopmost), now);
    EXPECT_FALSE(State()->Selected()->window.topmost);
}

TEST_F(SwitcherTest, CopyTitleAndOpenLocation)
{
    Send(Command(CommandIds::OpenSticky));
    switcher.Execute(Id(CommandIds::CopyTitle), now);
    EXPECT_EQ(host.actions.copied, L"Window 2");
    switcher.Execute(Id(CommandIds::OpenLocation), now);
    EXPECT_EQ(host.actions.shown, L"C:\\app.exe");
    EXPECT_EQ(State()->state, SwitcherState::Idle) << "Explorer comes up instead";
}

TEST_F(SwitcherTest, NewWindowStartsTheAppAgain)
{
    Send(Command(CommandIds::OpenSticky));
    switcher.Execute(Id(CommandIds::NewWindow), now);
    EXPECT_EQ(host.launched, (std::vector<std::wstring>{L"C:\\app.exe"}));
    EXPECT_EQ(State()->state, SwitcherState::Idle);
}

TEST_F(SwitcherTest, CloseOthersKeepsTheSelectedWindow)
{
    host.windows = {Window(1), Window(2), Window(3, L"C:\\other.exe", 200), Window(4)};
    Send(Command(CommandIds::OpenSticky)); // on 2
    switcher.Execute(Id(CommandIds::CloseOthers), now);
    EXPECT_EQ(host.actions.calls, (std::vector<std::string>{"close 1", "close 4"}));
}

TEST_F(SwitcherTest, MinimizeOthersSkipsMinimisedWindows)
{
    host.windows[3].state = AltTabPlus::WindowModel::WindowState::Minimized;
    Send(Command(CommandIds::OpenSticky)); // on 2
    switcher.Execute(Id(CommandIds::MinimizeOthers), now);
    EXPECT_EQ(host.actions.calls, (std::vector<std::string>{"minimize 1", "minimize 3"}));
}

// ---- Switcher presets ----------------------------------------------------

namespace
{
    PresetLook Preset(const char* name, PresetScope scope = PresetScope::WindowsAndTabs)
    {
        PresetLook look;
        look.preset.name  = name;
        look.preset.scope = scope;
        return look;
    }
}

TEST_F(SwitcherTest, PresetCommandsAreRegisteredOncePerPreset)
{
    const auto first = RegisterPresetCommand(registry, "tabs", "Browser tabs");
    ASSERT_NE(first, kNoCommand);
    EXPECT_EQ(RegisterPresetCommand(registry, "tabs", "Browser tabs"), first);
    EXPECT_EQ(registry.Info(first).id, "switcher.open:tabs");
    EXPECT_EQ(registry.Info(first).displayName, "Open Browser tabs");
    EXPECT_TRUE(registry.HasFlag(first, CommandFlags::OpensSwitcher));
    EXPECT_EQ(PresetTarget("switcher.open:tabs"), "tabs");
    EXPECT_FALSE(PresetTarget("switcher.open:"));
}

TEST_F(SwitcherTest, APresetUsesItsLayoutThemeAndSort)
{
    auto look = Preset("byTitle");
    LayoutDefinition layout;
    layout.name      = "preset layout";
    look.layout      = std::make_shared<const LayoutDefinition>(layout);
    auto theme       = std::make_shared<ResolvedTheme>();
    theme->name      = "preset theme";
    look.theme       = theme;
    look.preset.sort = "title";
    switcher.SetPresets({look});
    switcher.OpenPreset("byTitle");
    ASSERT_NE(State()->state, SwitcherState::Idle);
    EXPECT_EQ(State()->layout, look.layout);
    EXPECT_EQ(State()->theme->name, "preset theme");
    EXPECT_EQ(State()->sort, SortMode::Title);
    switcher.Execute(Id(CommandIds::Cancel), now);
    EXPECT_NE(State()->layout, look.layout) << "the next opening is a normal one";
    Send(Command(CommandIds::Open));
    EXPECT_EQ(State()->sort, SortMode::Recent);
}

TEST_F(SwitcherTest, APresetCanFilterToTheCurrentDesktopAndRuleGroup)
{
    host.windows[0].desktopNumber = 1; // in front
    host.windows[1].desktopNumber = 2;
    host.windows[2].desktopNumber = 1;
    host.windows[3].desktopNumber = 1;
    auto look                     = Preset("here");
    look.preset.currentDesktop    = true;
    switcher.SetPresets({look});
    switcher.OpenPreset("here");
    ASSERT_EQ(State()->entries.size(), 3u);
    for (const auto& entry : State()->entries)
        EXPECT_EQ(entry.window.desktopNumber, 1);
}

TEST_F(SwitcherTest, AnAppsPresetListsOnlyApps)
{
    LaunchableApp app;
    app.name   = L"Calculator";
    app.appKey = L"calc";
    host.apps  = {app};
    switcher.SetPresets({Preset("apps", PresetScope::Apps)});
    switcher.OpenPreset("apps");
    EXPECT_EQ(State()->mode, SwitcherMode::Palette);
    ASSERT_EQ(State()->entries.size(), 1u);
    EXPECT_EQ(State()->entries[0].kind, EntryKind::App);
}

TEST_F(SwitcherTest, ACurrentAppPresetShowsOnlyThatApp)
{
    host.windows           = {Window(1), Window(2, L"C:\\other.exe", 200), Window(3)};
    auto look              = Preset("app");
    look.preset.currentApp = true;
    switcher.SetPresets({look});
    switcher.OpenPreset("app");
    EXPECT_EQ(State()->entries.size(), 2u);
}

TEST_F(SwitcherTest, UnknownPresetsDoNothing)
{
    switcher.OpenPreset("missing");
    EXPECT_EQ(State()->state, SwitcherState::Idle);
}

// ---- One overlay per monitor ----------------------------------------------------------------

namespace
{
    // Two side-by-side 1920x1040 monitors; windows 1-3 on the left (main) one, 4-6 on the right.
    class PanelsHost : public LayoutHost
    {
    public:
        static HMONITOR Monitor(int n) { return reinterpret_cast<HMONITOR>(static_cast<std::uintptr_t>(n * 16)); }

        std::map<HWND, HMONITOR> moved; // where MoveToMonitorNumber put a window
        HMONITOR WindowMonitor(HWND hwnd) override
        {
            const auto found = moved.find(hwnd);
            return found == moved.end() ? nullptr : found->second;
        }

        std::shared_ptr<const LayoutGeometry> ComputeGeometry(const LayoutDefinition& layout,
                                                              const std::vector<SwitcherEntry>& entries, int selected,
                                                              bool searchVisible) override
        {
            std::vector<AltTabPlus::WindowModel::MonitorInfo> monitors(2);
            monitors[0].handle = Monitor(1);
            monitors[0].work   = RECT{0, 0, 1920, 1040};
            monitors[0].number = 1;
            monitors[1].handle = Monitor(2);
            monitors[1].work   = RECT{1920, 0, 3840, 1040};
            monitors[1].number = 2;
            return std::make_shared<const LayoutGeometry>(ComputePanels(
                layout, PlanMonitorPanels(entries, selected, monitors, Monitor(1), POINT{}, searchVisible),
                entries.size()));
        }
    };

    class SwitcherPanelsTest : public ::testing::Test
    {
    protected:
        static CommandRegistry BuiltInRegistry()
        {
            CommandRegistry registry;
            RegisterBuiltInCommands(registry);
            return registry;
        }

        void SetUp() override
        {
            for (std::uintptr_t i = 1; i <= 6; ++i)
            {
                WindowInfo window = Window(i);
                window.monitor    = PanelsHost::Monitor(i <= 3 ? 1 : 2);
                host.windows.push_back(window);
            }
            switcher.SetKeymap(
                std::make_shared<const CompiledKeymap>(CompiledKeymap::Compile(DefaultWindowsKeymap(), registry)));
            LayoutDefinition layout  = Catalog().LoadLayout("compact");
            layout.placement.monitor = MonitorRule::Each;
            switcher.SetAppearance(std::make_shared<const LayoutDefinition>(std::move(layout)), nullptr);
            InputEvent open;
            open.type    = InputEventType::Command;
            open.command = registry.Find(CommandIds::OpenSticky).value();
            switcher.OnInput(open, now);
        }

        void Key(std::uint8_t vk)
        {
            InputEvent event;
            event.type = InputEventType::KeyWhileOpen;
            event.vk   = vk;
            event.down = true;
            switcher.OnInput(event, now);
        }
        HWND SelectedHwnd() const { return switcher.Snapshot()->Selected()->window.hwnd; }

        CommandRegistry registry = BuiltInRegistry();
        PanelsHost host;
        Switcher switcher{host, registry};
        Clock::time_point now = Clock::time_point{} + 1h;
    };
}

TEST_F(SwitcherPanelsTest, ArrowsCrossFromOneMonitorToTheNext)
{
    const auto snapshot = switcher.Snapshot();
    ASSERT_TRUE(snapshot->geometry);
    ASSERT_EQ(snapshot->geometry->panels.size(), 2u);
    EXPECT_EQ(snapshot->geometry->panels[1].entries, (std::vector<int>{3, 4, 5}));
    EXPECT_EQ(SelectedHwnd(), Handle(2)) << "sticky opens on the previous window, as usual";
    Key(VK_RIGHT);
    EXPECT_EQ(SelectedHwnd(), Handle(3));
    Key(VK_RIGHT);
    EXPECT_EQ(SelectedHwnd(), Handle(4)) << "on to the right monitor's nearest card";
    Key(VK_LEFT);
    EXPECT_EQ(SelectedHwnd(), Handle(3)) << "and back";
    Key(VK_TAB);
    EXPECT_EQ(SelectedHwnd(), Handle(4)) << "Tab still goes down the whole list";
}

TEST_F(SwitcherPanelsTest, DraggingACardToAnotherMonitorMovesItsWindow)
{
    host.moved[Handle(1)] = PanelsHost::Monitor(2);
    switcher.MoveEntryToMonitor(0, 2, now);
    ASSERT_FALSE(host.actions.calls.empty());
    EXPECT_EQ(host.actions.calls.back().rfind("monitor2", 0), 0u) << host.actions.calls.back();
    EXPECT_EQ(SelectedHwnd(), Handle(1)) << "the moved window is selected";
    const auto geometry = switcher.Snapshot()->geometry;
    ASSERT_TRUE(geometry);
    EXPECT_EQ(geometry->PanelOf(0).first, 1) << "it shows on its new monitor's overlay";
    switcher.MoveEntryToMonitor(99, 1, now); // a stale index does nothing
}

// ---- No open windows, only recently closed ones -------------------------------------------------

TEST_F(SwitcherFilterTest, OpensWithOnlyClosedWindowsToShow)
{
    host.windows = {};
    host.closed.Add(ToClosedWindow(Titled(9, L"Old notes"), L"Notes", host.WallClock()));
    switcher.SetListOptions({}, SortMode::Recent, true);
    Send(Command(CommandIds::Open)); // used to crash
    ASSERT_EQ(Titles(), (std::vector<std::wstring>{L"Old notes"}));
    EXPECT_EQ(State()->selected, 0);
}

TEST_F(SwitcherFilterTest, HistoryShowWorksWithNoOpenWindows)
{
    host.windows = {};
    switcher.Execute(Id(CommandIds::HistoryShow), now);
    EXPECT_EQ(State()->state, SwitcherState::Idle) << "nothing closed either: nothing to show";

    host.closed.Add(ToClosedWindow(Titled(9, L"Old notes"), L"Notes", host.WallClock()));
    switcher.Execute(Id(CommandIds::HistoryShow), now);
    EXPECT_NE(State()->state, SwitcherState::Idle);
    EXPECT_EQ(Titles(), (std::vector<std::wstring>{L"Old notes"}));
}

// ---- Settings that apply without a restart ------------------------------------------------------

TEST_F(SwitcherTest, BehaviourSettingsApplyTheNextTimeItOpens)
{
    SwitcherOptions changed;
    changed.showDelay         = 0ms;
    changed.stickyIdleTimeout = 10s;
    changed.hintMode          = SwitcherOptions::HintMode::Always;
    changed.hintAlphabet      = L"xyz";
    switcher.SetBehaviour(changed);

    Send(Command(CommandIds::OpenSticky));
    EXPECT_EQ(State()->state, SwitcherState::Visible) << "no show delay";
    EXPECT_TRUE(State()->hintsShown);
    for (const auto& entry : State()->entries)
        EXPECT_EQ(entry.hintLabel.find_first_not_of(L"xyz"), std::wstring::npos);
    Advance(11s);
    EXPECT_EQ(State()->state, SwitcherState::Idle) << "the new sticky timeout";
}

TEST_F(SwitcherTest, ChangingHintLettersKeepsTheLabelsOnScreenWorking)
{
    SwitcherOptions always;
    always.hintMode = SwitcherOptions::HintMode::Always;
    switcher.SetBehaviour(always);
    Send(Command(CommandIds::OpenSticky));
    ASSERT_EQ(State()->entries[2].hintLabel, L"d");
    always.hintAlphabet = L"xyz";
    switcher.SetBehaviour(always);
    Send(Key('D'));
    EXPECT_EQ(host.activated, Handle(3));
}

// ---- Fast search, typos and pinyin ---------------------------------------------------------------

namespace
{
    class FastSearchTest : public SwitcherTest
    {
    protected:
        void SetUp() override
        {
            SwitcherTest::SetUp();
            host.windows[0].title = L"Chart";
            host.windows[1].title = L"Notes";
            host.windows[2].title = L"Chrome";
            host.windows[3].title = L"Writer";
        }
        InputEvent Fast(char letter, bool first = false)
        {
            InputEvent event;
            event.type        = first ? InputEventType::Command : InputEventType::KeyWhileOpen;
            event.command     = Id(CommandIds::FastSearch);
            event.vk          = static_cast<std::uint8_t>(letter);
            event.down        = true;
            event.anchor.ctrl = Side::Right;
            event.fastSearch  = true;
            return event;
        }
    };
}

TEST_F(FastSearchTest, ALetterAndReleaseSwitchesWithoutShowing)
{
    Send(Fast('N', true));
    EXPECT_EQ(State()->state, SwitcherState::Opening) << "quick typing never shows the overlay";
    EXPECT_EQ(State()->search, L"n");
    now += 50ms;
    Send(Released());
    EXPECT_EQ(host.activated, Handle(2));
    for (const auto& snapshot : host.published)
        EXPECT_FALSE(snapshot->OverlayVisible());
}

TEST_F(FastSearchTest, SkipsTheWindowTheUserIsIn)
{
    Send(Fast('C', true));
    Send(Fast('H'));
    EXPECT_EQ(SelectedHwnd(), Handle(3)) << "Chart is in front already";
}

TEST_F(FastSearchTest, LettersTypeEvenWhenTheKeymapBindsThem)
{
    Keymap vim = DefaultWindowsKeymap();
    vim.Add("W", CommandIds::CloseWindow);
    switcher.SetKeymap(std::make_shared<const CompiledKeymap>(CompiledKeymap::Compile(vim, registry)));
    Send(Fast('W', true));
    Send(Fast('R'));
    EXPECT_TRUE(host.actions.calls.empty());
    EXPECT_EQ(State()->search, L"wr");
    Send(Released());
    EXPECT_EQ(host.activated, Handle(4));
}

TEST_F(FastSearchTest, NothingFoundSwitchesNowhere)
{
    Send(Fast('Z', true));
    Send(Fast('Z'));
    Send(Released());
    EXPECT_EQ(host.activations, 0);
    EXPECT_EQ(State()->state, SwitcherState::Idle);
}

TEST_F(FastSearchTest, ShowsAfterTheDelayAndStaysOpenWhenRunAsACommand)
{
    Send(Fast('C', true));
    Advance(150ms);
    EXPECT_TRUE(State()->OverlayVisible());
    Send(Released());
    switcher.Execute(Id(CommandIds::FastSearch), now);
    EXPECT_TRUE(State()->sticky);
}

TEST_F(FastSearchTest, ChineseTitlesByPinyin)
{
    host.windows[1].title = L"\u5fae\u4fe1";
    for (const char* typed : {"WEIXIN", "WX"})
    {
        for (const char* c = typed; *c; ++c)
            Send(Fast(*c, c == typed));
        EXPECT_EQ(SelectedHwnd(), Handle(2)) << typed;
        Send(Released());
    }
}

TEST_F(FastSearchTest, MisspeltNamesAreFound)
{
    for (const char* c = "CHORME"; *c; ++c)
        Send(Fast(*c, State()->state == SwitcherState::Idle));
    EXPECT_EQ(SelectedHwnd(), Handle(3));
}

// ---- Prediction, app list, several windows, sets, game mode -----------------------------

namespace
{
    class SwitchingTest : public SwitcherTest
    {
    protected:
        // Editor (two windows), browser, mail, editor's second window last.
        void SetUp() override
        {
            SwitcherTest::SetUp();
            host.windows  = {Window(1, L"C:\\editor.exe"), Window(2, L"C:\\browser.exe"), Window(3, L"C:\\mail.exe"),
                             Window(4, L"C:\\editor.exe"), Window(5, L"C:\\browser.exe")};
            host.memoryOn = true;
        }
        void Use(std::function<void(SwitcherOptions&)> change)
        {
            change(options);
            switcher.SetBehaviour(options);
        }
        std::vector<int> Listed() const
        {
            std::vector<int> numbers;
            for (const auto& entry : State()->entries)
                numbers.push_back(static_cast<int>(reinterpret_cast<std::uintptr_t>(entry.window.hwnd) / 16));
            return numbers;
        }
        void Run(std::string_view id) { switcher.Execute(Id(id), now); }
        void Cancel() { Run(CommandIds::Cancel); }
    };
}

TEST_F(SwitchingTest, PredictionStartsWhereTheUserUsuallyGoes)
{
    Use([](SwitcherOptions& o) { o.predict = true; });
    for (int i = 0; i < 3; ++i)
    {
        Send(Command(CommandIds::Open));
        EXPECT_EQ(SelectedHwnd(), Handle(2)) << "no habit yet: the last window";
        Send(Key(VK_TAB)); // the mail
        Send(Released());
    }
    Send(Command(CommandIds::Open));
    EXPECT_EQ(SelectedHwnd(), Handle(3));
    EXPECT_EQ(Listed(), (std::vector<int>{1, 2, 3, 4, 5})) << "the order never changes";
    Cancel();
    host.windows.erase(host.windows.begin() + 2);
    Send(Command(CommandIds::Open));
    EXPECT_EQ(SelectedHwnd(), Handle(2)) << "the mail is closed";
}

TEST_F(SwitchingTest, NothingIsLearnedWhilePredictionIsOff)
{
    for (int i = 0; i < 4; ++i)
    {
        Send(Command(CommandIds::Open));
        Send(Key(VK_TAB));
        Send(Released());
    }
    EXPECT_TRUE(host.memory.PredictNext(L"C:\\editor.exe", L"C:\\browser.exe", host.WallClock()).empty());
}

TEST_F(SwitchingTest, OneEntryPerAppOpensIntoItsWindows)
{
    Use([](SwitcherOptions& o) { o.oneEntryPerApp = true; });
    Send(Command(CommandIds::Open));
    EXPECT_EQ(Listed(), (std::vector<int>{1, 2, 3}));
    EXPECT_EQ(State()->entries[0].windowCount, 2);
    EXPECT_EQ(State()->entries[2].windowCount, 0);
    EXPECT_EQ(SelectedHwnd(), Handle(2));
    Run(CommandIds::GroupExpand);
    EXPECT_EQ(Listed(), (std::vector<int>{1, 2, 3, 5}));
    EXPECT_EQ(SelectedHwnd(), Handle(2));
    Run(CommandIds::Last);
    EXPECT_EQ(SelectedHwnd(), Handle(5)) << "still in the browser: it stays open";
    Run(CommandIds::GroupCollapse);
    EXPECT_EQ(Listed(), (std::vector<int>{1, 2, 3}));
    EXPECT_EQ(SelectedHwnd(), Handle(2));
}

TEST_F(SwitchingTest, OneEntryPerAppStartsOnTheOtherApp)
{
    std::swap(host.windows[1], host.windows[3]); // the editor's other window was used last
    Use([](SwitcherOptions& o) { o.oneEntryPerApp = true; });
    Send(Command(CommandIds::Open));
    EXPECT_EQ(SelectedHwnd(), Handle(3)) << "the mail, not the editor again";
}

TEST_F(SwitchingTest, RestingOnAnAppShowsItsWindowsAndLeavingHidesThem)
{
    Use([](SwitcherOptions& o) { o.oneEntryPerApp = true; });
    Send(Command(CommandIds::Open));
    Advance(150ms);
    Advance(700ms);
    EXPECT_EQ(State()->entries.size(), 4u);
    Run(CommandIds::First);
    EXPECT_EQ(Listed(), (std::vector<int>{1, 2, 3}));
    EXPECT_EQ(SelectedHwnd(), Handle(1));
}

TEST_F(SwitchingTest, SearchFindsEveryWindowInTheAppList)
{
    Use([](SwitcherOptions& o) { o.oneEntryPerApp = true; });
    Send(Command(CommandIds::Open));
    switcher.SetSearchText(L"window", now);
    EXPECT_EQ(State()->entries.size(), 5u);
}

TEST_F(SwitchingTest, ActionsApplyToEverySelectedWindow)
{
    Send(Command(CommandIds::Open));
    Run(CommandIds::Mark); // 2
    EXPECT_TRUE(State()->entries[1].marked);
    Run(CommandIds::Last);
    Run(CommandIds::Mark); // 5
    Run(CommandIds::First);
    Run(CommandIds::Minimize);
    EXPECT_EQ(host.actions.calls, (std::vector<std::string>{"minimize 2", "minimize 5"}));
    host.actions.calls.clear();
    Run(CommandIds::Tile);
    EXPECT_EQ(host.actions.calls, (std::vector<std::string>{"tile 2", "tile 5"}));
    host.actions.calls.clear();
    // A card's own close button means that card.
    switcher.Execute(Id(CommandIds::CloseWindow), now, 2);
    EXPECT_EQ(host.actions.calls, (std::vector<std::string>{"close 3"}));
    host.actions.calls.clear();
    Run(CommandIds::Mark); // 3 joins them
    Run(CommandIds::Activate);
    EXPECT_EQ(host.activated, Handle(3));
    EXPECT_EQ(host.actions.calls, (std::vector<std::string>{"behind3 2", "behind2 5"})) << "all come forward";
    Send(Command(CommandIds::Open));
    EXPECT_FALSE(State()->entries[1].marked) << "a new opening starts afresh";
}

TEST_F(SwitchingTest, SelectAllThenNone)
{
    Send(Command(CommandIds::Open));
    Run(CommandIds::MarkAll);
    for (const auto& entry : State()->entries)
        EXPECT_TRUE(entry.marked);
    Run(CommandIds::MarkAll);
    for (const auto& entry : State()->entries)
        EXPECT_FALSE(entry.marked);
    Run(CommandIds::Tile);
    EXPECT_TRUE(host.actions.calls.empty()) << "one window has nothing to be beside";
}

TEST_F(SwitchingTest, AWindowSetComesForwardTogether)
{
    Send(Command(CommandIds::Open));
    Run(CommandIds::Mark); // 2
    Run(CommandIds::Next);
    Run(CommandIds::Mark); // 3
    Run(CommandIds::SetToggle);
    EXPECT_GT(State()->entries[1].set, 0);
    EXPECT_EQ(State()->entries[1].set, State()->entries[2].set);
    EXPECT_FALSE(State()->entries[1].marked);
    Cancel();

    Send(Command(CommandIds::Open));
    Send(Released());
    EXPECT_EQ(host.activated, Handle(2));
    EXPECT_EQ(host.actions.calls, (std::vector<std::string>{"behind2 3"}));

    host.actions.calls.clear();
    host.gone = {Handle(3)};
    host.windows.erase(host.windows.begin() + 2);
    Send(Command(CommandIds::Open));
    Send(Released());
    EXPECT_TRUE(host.actions.calls.empty());
}

TEST_F(SwitchingTest, UndoingAWindowSet)
{
    Send(Command(CommandIds::Open));
    Run(CommandIds::MarkAll);
    Run(CommandIds::SetToggle);
    Run(CommandIds::SetToggle); // on one of its windows, nothing selected
    for (const auto& entry : State()->entries)
        EXPECT_EQ(entry.set, 0);
}

TEST_F(SwitchingTest, GameModeSwitchesAtOnce)
{
    Use([](SwitcherOptions& o) { o.gameMode = true; });
    host.fullscreen = true;
    host.inputOpen  = true;
    Send(Command(CommandIds::Open));
    EXPECT_EQ(host.activated, Handle(2));
    EXPECT_FALSE(host.inputOpen);
    EXPECT_EQ(State()->state, SwitcherState::Idle);
    host.fullscreen = false;
    Send(Command(CommandIds::Open));
    EXPECT_EQ(State()->state, SwitcherState::Opening) << "only over a fullscreen app";
}

TEST_F(SwitchingTest, TheDesktopEntryIsLastAndNeverTheStart)
{
    Use([](SwitcherOptions& o) { o.desktopEntry = true; });
    int shown = 0;
    registry.SetHandler(Id(CommandIds::ShowDesktop), [&](const CommandContext&) { ++shown; });
    Send(Command(CommandIds::OpenReverse, true));
    ASSERT_EQ(State()->entries.size(), 6u);
    EXPECT_EQ(SelectedHwnd(), Handle(5));
    Run(CommandIds::Last);
    Send(Released());
    EXPECT_EQ(shown, 1);
    EXPECT_EQ(host.activations, 0);
}

TEST_F(SwitchingTest, ASavedPositionPlacesTheSelectedWindow)
{
    Send(Command(CommandIds::Open));
    switcher.PlaceSelected({"Reading", 0.2, 0, 0.6, 1});
    EXPECT_EQ(host.actions.calls, (std::vector<std::string>{"place Reading 2"}));
}

TEST_F(SwitchingTest, SoundShowsAndMutesAsAWhole)
{
    host.windows[1].processId = 20;
    host.windows[4].processId = 50;
    Send(Command(CommandIds::Open));
    EXPECT_EQ(host.audioReads, 1);
    const std::vector<AudioSession> playing = {{77, L"C:\\browser.exe", true, false},
                                               {78, L"c:\\BROWSER.exe", false, true}};
    switcher.OnAudioChanged(playing, now); // a helper process plays the browser's sound
    EXPECT_EQ(State()->entries[1].sound, Sound::Playing);
    EXPECT_EQ(State()->entries[4].sound, Sound::Playing);
    EXPECT_EQ(State()->entries[0].sound, Sound::None);
    Run(CommandIds::ToggleMute);
    EXPECT_EQ(host.muted, (std::vector<std::string>{"mute 77", "mute 78"})) << "audible: mute all of it";
    host.muted.clear();
    switcher.OnAudioChanged({{77, L"C:\\browser.exe", true, true}}, now);
    EXPECT_EQ(State()->entries[1].sound, Sound::Muted);
    Run(CommandIds::ToggleMute);
    EXPECT_EQ(host.muted, (std::vector<std::string>{"unmute 77"}));
    host.muted.clear();
    Run(CommandIds::First);
    Run(CommandIds::ToggleMute);
    EXPECT_TRUE(host.muted.empty()) << "the editor makes no sound";
}

TEST_F(SwitchingTest, MuteWorksWithTheBadgesOff)
{
    Use([](SwitcherOptions& o) { o.soundBadges = false; });
    Send(Command(CommandIds::Open));
    EXPECT_EQ(host.audioReads, 0);
    Run(CommandIds::ToggleMute);
    EXPECT_EQ(host.audioReads, 1);
    switcher.OnAudioChanged({{77, L"C:\\browser.exe", true, false}}, now);
    EXPECT_EQ(host.muted, (std::vector<std::string>{"mute 77"}));
    EXPECT_EQ(State()->entries[1].sound, Sound::None);
}

TEST_F(SwitchingTest, PeekIsForThisOpeningUnlessTheSettingIsOn)
{
    Send(Command(CommandIds::OpenSticky, true));
    EXPECT_FALSE(State()->peek);
    Run(CommandIds::Peek);
    EXPECT_TRUE(State()->peek);
    EXPECT_EQ(State()->peekDelay.count(), 0) << "asked for: at once";
    Cancel();
    Use([](SwitcherOptions& o) { o.peek = true; });
    Send(Command(CommandIds::OpenSticky, true));
    Advance(150ms);
    EXPECT_TRUE(State()->peek);
    EXPECT_GT(State()->peekDelay.count(), 0);
    Run(CommandIds::Peek);
    EXPECT_FALSE(State()->peek);
}

TEST(AudioSessions, AWindowsOwnSoundComesFirst)
{
    std::vector<::AltTabPlus::WindowModel::WindowInfo> windows(2);
    windows[0].processId = 1;
    windows[1].processId = 2;
    windows[0].exePath = windows[1].exePath  = L"C:\\player.exe";
    const std::vector<AudioSession> sessions = {{1, L"C:\\player.exe", true, false}};
    EXPECT_EQ(SoundOf(SessionsOf(windows[0], windows, sessions)), Sound::Playing);
    EXPECT_EQ(SoundOf(SessionsOf(windows[1], windows, sessions)), Sound::None) << "another copy of the app plays it";
    windows[1].exePath.clear();
    EXPECT_EQ(SoundOf(SessionsOf(windows[1], windows, std::vector<AudioSession>{{9, L"", true, false}})), Sound::None);
}

TEST(AudioServiceIntegration, ReadsTheMixer)
{
    AudioService service;
    std::promise<std::size_t> read;
    ASSERT_TRUE(service.Start([&](std::vector<AudioSession> sessions) { read.set_value(sessions.size()); }));
    service.Read();
    auto result = read.get_future();
    ASSERT_EQ(result.wait_for(5s), std::future_status::ready);
    std::cout << result.get() << " sessions\n";
}
