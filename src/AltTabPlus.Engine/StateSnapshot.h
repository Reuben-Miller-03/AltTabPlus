#pragma once

#include <Windows.h>

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "AudioSessions.h"
#include "AltTabPlus.Customization/Layout.h"
#include "AltTabPlus.Customization/Theme.h"
#include "AltTabPlus.Input/Keymap.h"
#include "AltTabPlus.Search/FuzzyMatch.h"
#include "AltTabPlus.WindowModel/Icons.h"
#include "AltTabPlus.WindowModel/WindowInfo.h"
#include "Palette.h"

namespace AltTabPlus::Engine
{
    // The switcher's states. Activating and Closing happen synchronously inside the engine,
    // so observers only ever see these three states.
    enum class SwitcherState : std::uint8_t
    {
        Idle,    // not showing
        Opening, // opened by a shortcut; overlay held back for the show delay (quick-switch window)
        Visible, // overlay showing; Tab/arrows/mouse navigate
    };

    enum class SwitcherMode : std::uint8_t
    {
        AllWindows,
        CurrentApp, // Alt+`: only the current app's windows
        Palette,    // the command palette: things to do instead of windows (see Palette.h)
    };

    // What an entry stands for. Only windows
    // and tabs have a window handle; the rest carry a PaletteItem saying what choosing them does.
    enum class EntryKind : std::uint8_t
    {
        Window,
        Tab,     // a tab of `window`; window.title is the tab's title
        Command, // the command palette: a command (on the target window, or on none)
        App,     // an app to start (from the Start menu's list)
        Desktop, // a virtual desktop to go to
        Closed,  // a recently closed window: choosing it starts its app again
    };

    // How the list is ordered while the search is empty (setting switcher.sort).
    enum class SortMode : std::uint8_t
    {
        Recent, // most recently used first (Windows' order)
        App,    // by app name
        Monitor,
        Desktop,
        Title, // alphabetical by title
    };

    // A chip above the list saying how it's filtered: a filter typed into
    // the search, "This monitor only" or the sort order. Clicking one removes it: the UI posts
    // `searchWithout` as the new search text, or runs `command` when that is set.
    struct SearchChip
    {
        std::wstring label;
        std::wstring searchWithout;
        std::string command;
        bool operator==(const SearchChip&) const = default;
    };

    struct SwitcherEntry
    {
        EntryKind kind = EntryKind::Window;
        WindowModel::WindowInfo window; // for a tab, its window (with the tab's title)
        std::wstring tabId;             // Tab: the tab's id (Integrations::TabInfo::id)
        std::wstring windowTitle;       // Tab: its window's own title
        int tabCount    = 0;            // Window, grouped tab mode: how many tabs it has (0 = not known)
        int windowCount = 0;            // Window, one entry per app: how many windows the app has (0 = not grouped)
        bool pinned     = false;
        bool marked     = false;       // selected together with others (window.mark): actions apply to all of them
        Sound sound     = Sound::None; // the app plays sound, or is muted
        int set         = 0;           // the window set it belongs to (set.toggle), 0 = none
        // The app's icon, once loaded (icons load in the background, so it can be null at first).
        std::shared_ptr<const WindowModel::AppIcon> icon;
        // Characters the search matched, for highlighting (empty when not searching).
        std::vector<Search::Range> titleMatches;
        std::vector<Search::Range> appNameMatches;
        std::wstring excerpt;   // found by the text on its screen: a few words around the match
        std::wstring hintLabel; // its hint key label (shown while hints are on)
        // Its section when the layout groups windows (by app, monitor or desktop), in display
        // order, and the section's title.
        int group = 0;
        std::wstring groupLabel;
        // From per-app rules: a name instead of the app's, a card tint, a group name.
        std::wstring displayName;
        std::optional<WindowModel::Color> accent;
        std::wstring ruleGroup;
        int position = 0; // a rule's fixed place in the list (1 = first), 0 = none
        // Set for everything that isn't a window or a tab (window.hwnd is null): what choosing
        // it does.
        std::shared_ptr<const PaletteItem> palette;
        // Closed: when the window was closed (system clock, for "5 min ago").
        std::chrono::system_clock::time_point closedAt{};

        bool IsWindowLike() const noexcept { return kind == EntryKind::Window || kind == EntryKind::Tab; }
    };

    // Everything the UI needs to draw the switcher, as an immutable value.
    // The engine publishes a new one after every change; the UI
    // renders whichever it has and never calls back into engine state.
    struct StateSnapshot
    {
        std::uint64_t version = 0;
        SwitcherState state   = SwitcherState::Idle;
        SwitcherMode mode     = SwitcherMode::AllWindows;
        bool sticky           = false;
        // When the switcher opened and when it became due to show (after the show delay), for
        // measuring the time to the overlay's first frame.
        std::chrono::steady_clock::time_point openedAt{};
        std::chrono::steady_clock::time_point visibleSince{};

        std::vector<SwitcherEntry> entries; // display order
        int selected     = -1;              // index into entries, -1 = none
        int totalEntries = 0;               // before search filtered them
        // The selection was last moved with the mouse, so it doesn't get the keyboard-focus look
        // (layout v2 `focused` state), like a browser's :focus-visible.
        bool pointerSelection = false;

        std::wstring search;           // the search text; entries are the matching windows, best first
        std::vector<SearchChip> chips; // filters in effect, in the order they were typed
        SortMode sort    = SortMode::Recent;
        bool textInput   = false; // typing goes to a real text box in the overlay (IME); see search.focus
        bool hintsShown  = false; // letters pick windows by their hint label instead of searching
        bool monitorOnly = false; // only the windows on the switcher's monitor
        std::wstring hintTyped;   // the start of a two-letter hint typed so far
        bool showCheatSheet = false;
        // Show the selected window at its real place on the desktop, once the selection has rested
        // for peekDelay (window.peek and the appearance.peek setting).
        bool peek = false;
        std::chrono::milliseconds peekDelay{0};

        // Set while "End process" waits for confirmation (Enter confirms, Escape cancels).
        std::optional<DWORD> confirmTerminateProcessId;
        std::wstring confirmTerminateName;

        // The active keymap, for the cheat sheet and shortcut hints.
        std::shared_ptr<const Input::CompiledKeymap> keymap;
        // The active layout and theme (shared between snapshots; replaced when they change).
        std::shared_ptr<const Customization::LayoutDefinition> layout;
        std::shared_ptr<const Customization::ResolvedTheme> theme;
        // Where the overlay and each entry go, in DIPs (items line up with `entries`). Null
        // while idle or when there's no layout.
        std::shared_ptr<const Customization::LayoutGeometry> geometry;

        // One monitor's part of a per-monitor switcher (PanelSnapshot): which panel, the index in
        // the whole list of each of these entries (empty: these are the whole list), and how many
        // entries all the panels show together (empty: not a panel's snapshot).
        int panel = 0;
        std::vector<int> panelEntries;
        std::optional<std::size_t> allPanelsEntries;

        bool OverlayVisible() const noexcept { return state == SwitcherState::Visible; }
        // An entry's index in the whole list (what commands and clicks name).
        int EntryIndex(int index) const noexcept
        {
            return panelEntries.empty() || index < 0 || static_cast<std::size_t>(index) >= panelEntries.size()
                       ? index
                       : panelEntries[static_cast<std::size_t>(index)];
        }
        const SwitcherEntry* Selected() const noexcept
        {
            return selected >= 0 && static_cast<std::size_t>(selected) < entries.size() ? &entries[selected] : nullptr;
        }
    };

    using SnapshotPtr = std::shared_ptr<const StateSnapshot>;
}
