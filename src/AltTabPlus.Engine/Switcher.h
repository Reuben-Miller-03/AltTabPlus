#pragma once

#include <Windows.h>

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Input/InputEvent.h"
#include "AltTabPlus.Input/Keymap.h"
#include "AltTabPlus.Integrations/TabStore.h"
#include "AltTabPlus.Search/FuzzyMatch.h"
#include "AltTabPlus.Search/Query.h"
#include "AltTabPlus.Search/ScreenText.h"
#include "AppRules.h"
#include "AltTabPlus.WindowModel/WindowInfo.h"
#include "AltTabPlus.Customization/Presets.h"
#include "HintLabels.h"
#include "Pinyin.h"
#include "History.h"
#include "Palette.h"
#include "SearchMemory.h"
#include "StateSnapshot.h"
#include "WindowActions.h"

namespace AltTabPlus::Engine
{
    using Clock = std::chrono::steady_clock;

    struct SwitcherOptions
    {
        // Releasing Alt sooner than this switches without ever showing the overlay (quick-switch).
        std::chrono::milliseconds showDelay{100};
        // Grid navigation when the host gives no layout geometry (tests, or no layout set).
        int gridColumns = 6;
        int pageRows    = 3;
        // Safety nets.
        std::chrono::milliseconds missedReleaseGrace{500}; // anchor keys up but no Released event
        std::chrono::milliseconds stickyIdleTimeout{120'000};
        std::chrono::milliseconds ignoreFocusAfterAction{1'000};
        std::chrono::milliseconds tickInterval{250}; // safety checks while open

        // Hint keys.
        enum class HintMode
        {
            Off,
            OnKey,  // shown by the hints.toggle command
            Always, // shown every time; hints.toggle switches to searching
        };
        HintMode hintMode = HintMode::OnKey;
        bool monitorOnly  = false; // start with only the switcher's monitor's windows
        std::wstring hintAlphabet{HintLabels::kDefaultAlphabet};

        // Tabs of other apps as entries.
        enum class TabMode
        {
            Off,
            Recent,  // the `recentTabs` most recently used tabs, each after its window
            All,     // every tab, after its window
            ByApp,   // every tab, with each app's windows and tabs together
            Grouped, // windows with a tab count; group.expand (or resting on one) shows its tabs
        };
        TabMode tabMode = TabMode::Off;
        int recentTabs  = 3;
        // Grouped: resting the selection on a window this long shows its tabs (0 = only on command).
        std::chrono::milliseconds springLoad{600};

        // Search (settings search.*).
        struct SearchOptions
        {
            Search::MatchMode mode = Search::MatchMode::Fuzzy;
            bool foldAccents       = true;
            bool typos             = true; // small spelling mistakes, when nothing matches as typed
            bool pinyin            = true; // Chinese titles and app names by their pinyin
            // Fields searched besides the title and app name.
            bool processName = true;
            bool exePath     = false;
            bool monitor     = true;  // the monitor's model name
            bool desktop     = true;  // the virtual desktop's name
            bool ruleGroup   = true;  // a rule's group name
            bool windowTitle = false; // a tab's window title
            bool screenText  = false; // the text on each window's screen, for windows nothing else matched
            double recency   = 0.3;   // search.ranking.recency
            double frequency = 0.0;   // search.ranking.frequency (0 = off)
            bool learn       = true;  // remember which window was picked for a query
            bool unified     = false; // apps, desktops and closed windows in the results too
        };
        SearchOptions search;
        SortMode sort   = SortMode::Recent; // switcher.sort
        bool showClosed = false;            // history.inSwitcher: closed windows after the list

        bool predict        = false;              // start on the window the user usually goes to next
        bool oneEntryPerApp = false;              // list apps; group.expand (or resting on one) shows its windows
        bool desktopEntry   = false;              // "Show desktop" at the end of the list
        bool soundBadges    = true;               // read which apps play sound when the switcher opens
        bool peek           = false;              // show the selected window full size without pressing window.peek
        std::chrono::milliseconds peekDelay{400}; // ... after the selection rested this long
        bool gameMode = false;                    // over a fullscreen app, switch straight to the last window
    };

    // A switcher preset with its layout and theme loaded (null: the normal ones).
    struct PresetLook
    {
        Customization::SwitcherPreset preset;
        std::shared_ptr<const Customization::LayoutDefinition> layout;
        std::shared_ptr<const Customization::ResolvedTheme> theme;
    };

    // What the switcher needs from the rest of the engine. Faked in tests.
    class ISwitcherHost
    {
    public:
        virtual ~ISwitcherHost() = default;

        virtual std::vector<WindowModel::WindowInfo> CurrentWindows() = 0; // MRU order
        virtual void SetInputOpen(bool open)                          = 0; // InputSystem::SetSwitcherOpen
        // The open switcher no longer closes when its keys are released (InputSystem::MakeSwitcherSticky).
        virtual void MakeInputSticky() {}
        virtual bool AnchorHeld(const Input::ModifierSpec& anchor) = 0; // any anchor key physically down
        virtual void Activate(HWND hwnd)                           = 0;
        virtual IWindowActions& Actions()                          = 0;
        // The text last read off a window's screen; null when there's none (search.fields.screenText).
        virtual const Search::ScreenText* TextOf(HWND) { return nullptr; }
        virtual HWND OverlayWindow() = 0; // nullptr while there's no UI
        // A game, video or presentation fills the screen (for SwitcherOptions::gameMode).
        virtual bool FullscreenAppInFront() { return false; }
        // Read which apps play sound (Switcher::OnAudioChanged brings the answer), or mute some.
        virtual void ReadAudio() {}
        virtual void SetMuted(std::vector<DWORD> /*processes*/, bool /*muted*/) {}
        virtual bool WindowExists(HWND /*hwnd*/) { return true; }
        virtual void ScheduleTick(std::chrono::milliseconds delay) = 0; // replaces any pending tick
        virtual void Publish(SnapshotPtr snapshot)                 = 0;
        // The text a key press types in the foreground app's keyboard layout ("" for none).
        virtual std::wstring KeyText(const Input::InputEvent& /*event*/) { return {}; }
        // The app's icon if it's already loaded, else null (and the host may start loading it,
        // then call Switcher::OnIconsLoaded).
        virtual std::shared_ptr<const WindowModel::AppIcon> Icon(const WindowModel::WindowInfo& /*window*/)
        {
            return nullptr;
        }
        // Places the entries with the layout on the switcher's monitor. Null = no geometry
        // (navigation then falls back to SwitcherOptions::gridColumns).
        // The monitor the overlay opens on (by the layout's placement rule).
        virtual HMONITOR SwitcherMonitor() { return nullptr; }
        // The monitor a window is on now (after moving it; null = unknown).
        virtual HMONITOR WindowMonitor(HWND /*hwnd*/) { return nullptr; }
        // A layout just for this monitor (a profile's monitorOverrides), or null.
        virtual std::shared_ptr<const Customization::LayoutDefinition> MonitorLayout(HMONITOR /*monitor*/)
        {
            return nullptr;
        }
        // Taller than it is wide (for the portrait layout).
        virtual bool IsPortrait(HMONITOR /*monitor*/) { return false; }
        // Forget the canvas positions the user arranged (canvas.autoArrange).
        virtual void ResetCanvas() {}
        // Tabs. What's known about each window's tabs (null: tabs are off).
        virtual const Integrations::TabStore* Tabs() { return nullptr; }
        // The switcher is opening with these windows: read the tabs of those whose list is old.
        // Answers arrive later through Switcher::OnTabsChanged; nothing waits.
        virtual void RefreshTabs(const std::vector<WindowModel::WindowInfo>& /*windows*/) {}
        // Select a tab in its window (after the window was activated), or close it.
        virtual void ActivateTab(const WindowModel::WindowInfo& /*window*/, const std::wstring& /*tabId*/) {}
        virtual void CloseTab(const WindowModel::WindowInfo& /*window*/, const std::wstring& /*tabId*/) {}
        // The command palette's apps (whatever is known now; may be empty while a scan runs) and
        // virtual desktops (`current` = the current desktop's number, 0 if unknown).
        virtual std::vector<LaunchableApp> PaletteApps() { return {}; }
        // Actions of the plugins connected now (Automation.h).
        virtual std::vector<PaletteAction> PaletteActions() { return {}; }
        virtual std::vector<WindowModel::DesktopInfo> PaletteDesktops(int& current)
        {
            current = 0;
            return {};
        }
        virtual void Launch(const std::wstring& /*appKey*/) {}
        // Go from one virtual desktop to another (numbers as in DesktopInfo).
        virtual void GoToDesktop(int /*from*/, int /*to*/) {}
        // What the search learned (learned shortcuts, frequency); null = nothing is learned.
        // MemoryChanged() after the switcher changed it, so the host can save it.
        virtual SearchMemory* Memory() { return nullptr; }
        // Recently closed windows, newest first (History.h, BuildClosedEntries).
        virtual std::vector<SwitcherEntry> ClosedEntries() { return {}; }
        virtual void MemoryChanged() {}
        virtual std::chrono::system_clock::time_point WallClock() { return std::chrono::system_clock::now(); }
        virtual std::shared_ptr<const Customization::LayoutGeometry> ComputeGeometry(
            const Customization::LayoutDefinition& /*layout*/, const std::vector<SwitcherEntry>& /*entries*/,
            int /*selected*/, bool /*searchVisible*/)
        {
            return nullptr;
        }
    };

    // The switcher state machine: turns input events and commands into
    // selection changes, window actions and activation, and publishes a StateSnapshot after
    // every change. Single-threaded (engine thread). Time comes in as a parameter so tests
    // control it.
    class Switcher
    {
    public:
        // Attaches handlers for every switcher command to `registry` (which must outlive this).
        Switcher(ISwitcherHost& host, Input::CommandRegistry& registry, SwitcherOptions options = {});

        void SetKeymap(std::shared_ptr<const Input::CompiledKeymap> keymap);
        // Per-app rules: names, tints, icons, groups, pins and fixed positions (hiding is the
        // tracker's job). Applies the next time the switcher opens.
        void SetRules(std::shared_ptr<const AppRules> rules) { m_rules = std::move(rules); }
        // The layout drives navigation and its "behaviour" (show delay, sticky, wrap-around);
        // both are passed through to snapshots for the UI.
        void SetAppearance(std::shared_ptr<const Customization::LayoutDefinition> layout,
                           std::shared_ptr<const Customization::ResolvedTheme> theme,
                           std::shared_ptr<const Customization::LayoutDefinition> portraitLayout = nullptr);
        // The layout the command palette uses (null: the main one).
        void SetPaletteLayout(std::shared_ptr<const Customization::LayoutDefinition> layout)
        {
            m_paletteLayout = std::move(layout);
        }

        void OnInput(const Input::InputEvent& event, Clock::time_point now);
        void OnTick(Clock::time_point now);
        void OnWindowsChanged(Clock::time_point now);
        void OnForegroundChanged(HWND foreground, Clock::time_point now);
        // Icons the host was loading are ready: fill them into the entries.
        void OnIconsLoaded();
        // Asks the host for the icons of windows that are open, before the switcher needs them: then
        // it opens with them instead of filling them in while the user looks.
        void PreloadIcons(const std::vector<WindowModel::WindowInfo>& windows);
        // New tab lists arrived. The open switcher shows them if the user hasn't moved yet, and
        // among search results in any case; otherwise they wait for the next opening.
        void OnTabsChanged(Clock::time_point now);
        void OnAudioChanged(std::vector<AudioSession> sessions, Clock::time_point now);
        void SetTabOptions(SwitcherOptions::TabMode mode, int recentTabs,
                           std::chrono::milliseconds springLoad = std::chrono::milliseconds(600));
        // Search, sort and history settings. Apply the next time the switcher opens.
        void SetListOptions(SwitcherOptions::SearchOptions search, SortMode sort, bool showClosed);
        // The General, Windows and hint key settings: show delay, sticky timeout, hint mode and
        // letters, this monitor only. Apply the next time the switcher opens.
        void SetBehaviour(const SwitcherOptions& options);
        // window.moveToMonitor:<n> (registered per binding, so the engine attaches it).
        void MoveSelectedToMonitor(int number);
        // window.place:<name> (registered per position, so the engine attaches it).
        void PlaceSelected(const CustomPosition& position);
        // A card dragged onto another monitor's overlay (per-monitor layouts): moves that entry's
        // window to monitor `number` (1-based, reading order) and selects it.
        void MoveEntryToMonitor(int entry, int number, Clock::time_point now);
        // Switcher presets. OpenPreset runs from the preset's command,
        // like the built-in openers; pressed again while open, it steps through the list.
        void SetPresets(std::vector<PresetLook> presets);
        void OpenPreset(std::string_view name);
        // Something the layout depends on changed (e.g. a canvas position): lay out again.
        void InvalidateGeometry();
        // The overlay's text box changed (text input mode, see search.focus).
        void SetSearchText(std::wstring text, Clock::time_point now);

        // Runs a command directly (e.g. from a UI click). `target` aims it at one entry (see
        // CommandContext::target): that entry is selected first.
        void Execute(Input::CommandIndex command, Clock::time_point now, int target = -1);

        SwitcherState State() const noexcept { return m_state; }
        SnapshotPtr Snapshot() const { return m_snapshot; }

    private:
        void Register(std::string_view id, void (Switcher::*handler)());
        void RegisterSelect(int n);

        // `forClosed`: opened to list the recently closed windows, so having no open ones is fine.
        void Open(SwitcherMode mode, bool reverse, bool sticky, const Input::ModifierSpec& anchor,
                  bool forClosed = false);
        void Show();
        void ActivateSelection();
        void Close();
        void Move(int delta, bool wrap);
        void Navigate(Customization::NavDirection direction, int fallbackDelta);
        void Page(int direction);
        const Customization::LayoutGeometry* Geometry();
        std::chrono::milliseconds ShowDelay() const;
        bool WrapAround() const;
        void MoveTo(int index);
        void SetPointerSelection(bool pointer);
        void BuildEntries(const std::vector<WindowModel::WindowInfo>& windows);
        void Filter();
        void SetSearch(std::wstring text);
        void RebuildEntries(bool keepSelection);
        HWND SelectedWindow() const;
        const SwitcherEntry* SelectedEntry() const;
        // Finds an entry by window and tab ("" = the window itself), -1 if it isn't shown.
        int IndexOf(HWND hwnd, const std::wstring& tabId) const;
        void AddTabs(); // tab entries into m_allEntries, by m_options.tabMode
        void NoteAction();
        // A window moved to another monitor: per-monitor layouts show it on its new one.
        void NoteMonitorMove(HWND hwnd);

        // Command handlers
        void OnOpen() { Open(SwitcherMode::AllWindows, false, false, m_eventAnchor); }
        void OnOpenReverse() { Open(SwitcherMode::AllWindows, true, false, m_eventAnchor); }
        void OnOpenCurrentApp() { Open(SwitcherMode::CurrentApp, false, false, m_eventAnchor); }
        void OnOpenSticky() { Open(SwitcherMode::AllWindows, false, true, m_eventAnchor); }
        void OnOpenPalette() { Open(SwitcherMode::Palette, false, true, m_eventAnchor); }
        void OnHistoryShow();
        void OnFastSearch();
        void OnNext() { Move(+1, WrapAround()); }
        void OnPrevious() { Move(-1, WrapAround()); }
        void OnLeft() { Navigate(Customization::NavDirection::Left, -1); }
        void OnRight() { Navigate(Customization::NavDirection::Right, +1); }
        void OnUp() { Navigate(Customization::NavDirection::Up, -m_options.gridColumns); }
        void OnDown() { Navigate(Customization::NavDirection::Down, +m_options.gridColumns); }
        void OnFirst() { MoveTo(0); }
        void OnLast() { MoveTo(static_cast<int>(m_entries.size()) - 1); }
        void OnPageUp() { Page(-1); }
        void OnPageDown() { Page(+1); }
        void OnActivate();
        void OnCancel();
        void OnCloseWindow();
        void OnCloseApp();
        void OnMinimize();
        void OnToggleMaximize();
        void OnTerminate();
        void OnMoveToPreviousMonitor();
        void OnMoveToNextMonitor();
        void OnTogglePin();
        void OnMark();
        void OnToggleMute();
        void OnPeek();
        void ApplySound();
        void ToggleMute(const std::vector<HWND>& targets);
        void OnMarkAll();
        void OnTile();
        void OnSetToggle();
        void OnSnap(SnapTarget target);
        void OnCentre();
        void OnRestorePlacement();
        void OnToggleTopmost();
        void OnCopyTitle();
        void OnMinimizeOthers();
        void OnNewWindow();
        void OnOpenLocation();
        void OnCloseOthers();
        void OnCheatSheet();
        void OnDeleteChar();
        void OnDeleteWord();
        void OnClearSearch();
        void OnSearchFocus();
        void OnToggleHints();
        void OnSelect() {} // the target is selected before any handler runs
        void OnAutoArrange();
        void OnMonitorOnly();
        void OnGroupExpand();
        void OnGroupCollapse();
        void OnSortCycle();
        void OnFilterApp();
        void OnFilterDesktop();
        void OnFilterTabs();
        void OnFilterClosed();
        void OnFilterClear();
        void ToggleFilter(Search::FilterKind kind, const std::wstring& value);
        void Learn(const SwitcherEntry& entry); // the user chose this entry
        void Expand(HWND window);               // grouped mode: show this window's tabs (null: none)
        void Group();
        void CollapseApps();              // one entry per app, in m_entries
        void ExpandApp(std::wstring app); // show this app's windows (empty: fold them away)
        void AddDesktopEntry();
        // The windows an action applies to: every selected one, or the one the selection is on.
        std::vector<HWND> Targets() const;
        bool ActOnTargets(const std::function<bool(HWND)>& action);
        // The windows that come forward with `window`: the selected ones and its window set.
        std::vector<HWND> Companions(HWND window) const;
        HWND PredictedWindow() const;
        bool TypeHint(const std::wstring& text);

        // The command palette.
        void EnterPalette(std::optional<WindowModel::WindowInfo> target);
        void LeavePalette();
        void RunPaletteItem();
        void RequestPaletteIcons();
        const WindowModel::WindowInfo* SelectedTarget() const; // the window a command acts on

        void Publish();

        ISwitcherHost& m_host;
        Input::CommandRegistry& m_registry;
        SwitcherOptions m_options;
        std::shared_ptr<const Input::CompiledKeymap> m_keymap;
        std::shared_ptr<const AppRules> m_rules;
        // The layout to use, and the ones it's chosen from each time the switcher opens.
        std::shared_ptr<const Customization::LayoutDefinition> m_mainLayout;
        std::shared_ptr<const Customization::LayoutDefinition> m_portraitLayout;
        std::shared_ptr<const Customization::LayoutDefinition> m_paletteLayout;
        std::vector<PresetLook> m_presets;
        std::optional<PresetLook> m_pendingPreset; // OpenPreset → Open
        std::optional<PresetLook> m_preset;        // the preset this opening uses
        int m_presetDesktop = 0;                   // the preset's "current desktop" filter (0: none)
        std::optional<WindowModel::WindowInfo> m_paletteTarget;
        bool m_paletteFromSwitcher       = false; // ">" typed in the switcher: Backspace goes back to it
        SwitcherMode m_modeBeforePalette = SwitcherMode::AllWindows;
        int m_currentDesktop             = 0;
        std::shared_ptr<const Customization::LayoutDefinition> PickLayout();
        WindowModel::WindowInfo IconSource(const WindowModel::WindowInfo& window) const;
        std::shared_ptr<const Customization::LayoutDefinition> m_layout;
        std::shared_ptr<const Customization::ResolvedTheme> m_theme;
        std::shared_ptr<const Customization::LayoutGeometry> m_geometry;
        bool m_geometryStale   = true; // entries changed since m_geometry was computed
        int m_geometrySelected = -1;   // the selection it was computed for (filmstrip depends on it)

        SwitcherState m_state = SwitcherState::Idle;
        SwitcherMode m_mode   = SwitcherMode::AllWindows;
        bool m_sticky         = false;
        Input::ModifierSpec m_anchor;
        Input::ModifierSpec m_eventAnchor;       // anchor of the event being handled
        std::uint8_t m_anchorHold      = 0;      // hold key anchoring the switcher (0 = none)
        std::uint8_t m_eventAnchorHold = 0;      // hold-key anchor of the event being handled
        std::vector<SwitcherEntry> m_allEntries; // every window, display order (pinned first)
        std::vector<SwitcherEntry> m_entries;    // what's shown: all, or the search results best first
        // Unified results: apps and desktops, built the first time a search needs them.
        std::vector<SwitcherEntry> m_extraEntries;
        bool m_extrasBuilt = false;
        std::vector<SwitcherEntry> m_closedEntries; // recently closed windows, newest first
        std::vector<double> m_frequency;            // per m_allEntries: the frequency weight
        std::vector<SearchChip> m_chips;
        SortMode m_sort = SortMode::Recent;
        std::wstring m_search;
        Pinyin m_pinyin;
        bool m_textInput = false;
        // Opened by the fast search key (HookFilter::SetFastSearch): letters type before they are
        // shortcuts, the best match is always selected, and the show delay still applies.
        bool m_fastSearch                  = false;
        const Input::InputEvent* m_fastKey = nullptr; // the key that is opening it
        HintLabels m_hints;
        bool m_hintAlphabetChanged = false; // m_hints is rebuilt at the next opening
        bool m_hintsShown          = false;
        bool m_monitorOnly         = false;
        HMONITOR m_monitor         = nullptr;
        std::wstring m_hintTyped;
        std::vector<HWND> m_mruOrder; // the same windows in MRU order
        std::wstring m_appKey;        // the current app, for CurrentApp mode
        int m_selected          = -1;
        bool m_pointerSelection = false;     // the selection was last moved with the mouse
        bool m_touched          = false;     // the user moved or typed since the switcher opened
        HWND m_expanded         = nullptr;   // grouped tab mode: the window whose tabs are shown
        Clock::time_point m_selectedSince{}; // when the selection last moved (spring-loading)
        bool m_dirty              = false;   // something changed since the last published snapshot
        HWND m_previousForeground = nullptr; // the window that was active when the switcher opened
        std::unordered_set<HWND> m_pinned;
        std::unordered_set<HWND> m_marked;    // selected together, while the switcher is open
        std::unordered_map<HWND, int> m_sets; // window sets: window → set number, for this session
        int m_lastSet = 0;
        std::vector<AudioSession> m_audio; // as last read, while the switcher is open
        std::vector<HWND> m_muteWhenRead;  // window.toggleMute before the sound was read
        std::optional<bool> m_peek;        // window.peek pressed: on or off for this opening
        std::wstring m_expandedApp;        // one entry per app: the app whose windows are shown
        std::wstring m_beforeApp;          // the app used before the current one
        bool m_showCheatSheet = false;
        std::optional<DWORD> m_confirmTerminate;
        std::wstring m_confirmTerminateName;

        Clock::time_point m_now{};
        Clock::time_point m_openedAt{};
        Clock::time_point m_visibleSince{};
        Clock::time_point m_lastInput{};
        Clock::time_point m_lastAction{};
        std::optional<Clock::time_point> m_anchorMissingSince;

        std::uint64_t m_version = 0;
        SnapshotPtr m_snapshot;
    };
}
