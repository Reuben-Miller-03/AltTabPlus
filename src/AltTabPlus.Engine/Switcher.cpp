#include "Switcher.h"

#include <algorithm>
#include <map>
#include <unordered_map>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Search/Fold.h"
#include "AltTabPlus.Search/FuzzyMatch.h"
#include "OverlayModel.h"

namespace AltTabPlus::Engine
{
    using namespace Input;

    namespace
    {
        // Windows that belong to the same app (for "switch within app" and "close app").
        bool IsEmpty(const ModifierSpec& spec) noexcept
        {
            return spec == ModifierSpec{};
        }

        using Search::FilterKind;

        bool ContainsFolded(std::wstring_view text, const std::wstring& foldedNeedle)
        {
            return foldedNeedle.empty() || Search::FoldText(text, true).find(foldedNeedle) != std::wstring::npos;
        }

        // Whether an entry passes every filter typed into the search. `values` are the filters'
        // values, folded.
        bool PassesFilters(const SwitcherEntry& entry, const Search::ParsedQuery& query,
                           const std::vector<std::wstring>& values)
        {
            for (std::size_t i = 0; i < query.filters.size(); ++i)
            {
                const auto& filter = query.filters[i];
                const auto& window = entry.window;
                switch (filter.kind)
                {
                case FilterKind::Monitor:
                    if (window.monitorNumber != filter.number)
                        return false;
                    break;
                case FilterKind::Desktop:
                    if (!(filter.number > 0 && window.desktopNumber == filter.number) &&
                        !(!window.desktopName.empty() && ContainsFolded(window.desktopName, values[i])))
                        return false;
                    break;
                case FilterKind::App:
                    if (!ContainsFolded(EntryAppName(entry), values[i]) &&
                        !ContainsFolded(window.processName, values[i]) &&
                        !ContainsFolded(AppDisplayName(window), values[i]))
                        return false;
                    break;
                case FilterKind::Tabs:
                    if (entry.kind != EntryKind::Tab)
                        return false;
                    break;
                case FilterKind::Closed:
                    if (entry.kind != EntryKind::Closed)
                        return false;
                    break;
                }
            }
            return true;
        }

        std::wstring ChipLabel(const Search::QueryFilter& filter)
        {
            using Common::Localization::Format;
            using Common::Localization::Tr;
            switch (filter.kind)
            {
            case FilterKind::Monitor:
                return Format(Tr("chip.monitor", L"Monitor {0}"), {std::to_wstring(filter.number)});
            case FilterKind::Desktop: return Format(Tr("chip.desktop", L"Desktop: {0}"), {filter.value});
            case FilterKind::App:     return Format(Tr("chip.app", L"App: {0}"), {filter.value});
            case FilterKind::Tabs:    return Tr("chip.tabs", L"Tabs only");
            case FilterKind::Closed:  return Tr("chip.closed", L"Recently closed");
            }
            return {};
        }

        std::wstring SortLabel(SortMode sort)
        {
            using Common::Localization::Tr;
            switch (sort)
            {
            case SortMode::Recent:  return {};
            case SortMode::App:     return Tr("chip.sortApp", L"Sorted by app");
            case SortMode::Monitor: return Tr("chip.sortMonitor", L"Sorted by monitor");
            case SortMode::Desktop: return Tr("chip.sortDesktop", L"Sorted by desktop");
            case SortMode::Title:   return Tr("chip.sortTitle", L"Sorted by title");
            }
            return {};
        }

        int CompareNoCase(const std::wstring& a, const std::wstring& b) noexcept
        {
            return _wcsicmp(a.c_str(), b.c_str());
        }

        SortMode SortFromName(const std::string& name)
        {
            return name == "app"       ? SortMode::App
                   : name == "monitor" ? SortMode::Monitor
                   : name == "desktop" ? SortMode::Desktop
                   : name == "title"   ? SortMode::Title
                                       : SortMode::Recent;
        }
    }

    Switcher::Switcher(ISwitcherHost& host, CommandRegistry& registry, SwitcherOptions options)
        : m_host(host), m_registry(registry), m_options(options), m_hints(options.hintAlphabet)
    {
        Register(CommandIds::Open, &Switcher::OnOpen);
        Register(CommandIds::OpenReverse, &Switcher::OnOpenReverse);
        Register(CommandIds::OpenCurrentApp, &Switcher::OnOpenCurrentApp);
        Register(CommandIds::OpenSticky, &Switcher::OnOpenSticky);
        Register(CommandIds::OpenPalette, &Switcher::OnOpenPalette);
        Register(CommandIds::HistoryShow, &Switcher::OnHistoryShow);
        Register(CommandIds::FastSearch, &Switcher::OnFastSearch);
        Register(CommandIds::Next, &Switcher::OnNext);
        Register(CommandIds::Previous, &Switcher::OnPrevious);
        Register(CommandIds::Left, &Switcher::OnLeft);
        Register(CommandIds::Right, &Switcher::OnRight);
        Register(CommandIds::Up, &Switcher::OnUp);
        Register(CommandIds::Down, &Switcher::OnDown);
        Register(CommandIds::First, &Switcher::OnFirst);
        Register(CommandIds::Last, &Switcher::OnLast);
        Register(CommandIds::PageUp, &Switcher::OnPageUp);
        Register(CommandIds::PageDown, &Switcher::OnPageDown);
        Register(CommandIds::Activate, &Switcher::OnActivate);
        Register(CommandIds::Cancel, &Switcher::OnCancel);
        Register(CommandIds::CloseWindow, &Switcher::OnCloseWindow);
        Register(CommandIds::CloseApp, &Switcher::OnCloseApp);
        Register(CommandIds::Minimize, &Switcher::OnMinimize);
        Register(CommandIds::ToggleMaximize, &Switcher::OnToggleMaximize);
        Register(CommandIds::TerminateProcess, &Switcher::OnTerminate);
        Register(CommandIds::MoveToPrevMonitor, &Switcher::OnMoveToPreviousMonitor);
        Register(CommandIds::MoveToNextMonitor, &Switcher::OnMoveToNextMonitor);
        Register(CommandIds::TogglePin, &Switcher::OnTogglePin);
        const std::pair<std::string_view, SnapTarget> snaps[] = {
            {CommandIds::SnapLeft, SnapTarget::LeftHalf},
            {CommandIds::SnapRight, SnapTarget::RightHalf},
            {CommandIds::SnapTop, SnapTarget::TopHalf},
            {CommandIds::SnapBottom, SnapTarget::BottomHalf},
            {CommandIds::SnapTopLeft, SnapTarget::TopLeft},
            {CommandIds::SnapTopRight, SnapTarget::TopRight},
            {CommandIds::SnapBottomLeft, SnapTarget::BottomLeft},
            {CommandIds::SnapBottomRight, SnapTarget::BottomRight},
            {CommandIds::SnapLeftThird, SnapTarget::LeftThird},
            {CommandIds::SnapCentreThird, SnapTarget::CentreThird},
            {CommandIds::SnapRightThird, SnapTarget::RightThird},
            {CommandIds::SnapLeftTwoThirds, SnapTarget::LeftTwoThirds},
            {CommandIds::SnapRightTwoThirds, SnapTarget::RightTwoThirds},
        };
        for (const auto& [id, target] : snaps)
        {
            if (const auto index = m_registry.Find(id))
                m_registry.SetHandler(*index,
                                      [this, target](const CommandContext& context)
                                      {
                                          SetPointerSelection(context.target >= 0);
                                          if (context.target >= 0)
                                              MoveTo(context.target);
                                          OnSnap(target);
                                      });
        }
        Register(CommandIds::ToggleMute, &Switcher::OnToggleMute);
        Register(CommandIds::Peek, &Switcher::OnPeek);
        Register(CommandIds::Mark, &Switcher::OnMark);
        Register(CommandIds::MarkAll, &Switcher::OnMarkAll);
        Register(CommandIds::Tile, &Switcher::OnTile);
        Register(CommandIds::SetToggle, &Switcher::OnSetToggle);
        Register(CommandIds::Centre, &Switcher::OnCentre);
        Register(CommandIds::RestorePlacement, &Switcher::OnRestorePlacement);
        Register(CommandIds::ToggleTopmost, &Switcher::OnToggleTopmost);
        Register(CommandIds::CopyTitle, &Switcher::OnCopyTitle);
        Register(CommandIds::MinimizeOthers, &Switcher::OnMinimizeOthers);
        Register(CommandIds::NewWindow, &Switcher::OnNewWindow);
        Register(CommandIds::OpenLocation, &Switcher::OnOpenLocation);
        Register(CommandIds::CloseOthers, &Switcher::OnCloseOthers);
        Register(CommandIds::CheatSheet, &Switcher::OnCheatSheet);
        Register(CommandIds::SearchDeleteChar, &Switcher::OnDeleteChar);
        Register(CommandIds::SearchDeleteWord, &Switcher::OnDeleteWord);
        Register(CommandIds::SearchClear, &Switcher::OnClearSearch);
        Register(CommandIds::SearchFocus, &Switcher::OnSearchFocus);
        Register(CommandIds::ToggleHints, &Switcher::OnToggleHints);
        Register(CommandIds::Select, &Switcher::OnSelect);
        Register(CommandIds::AutoArrange, &Switcher::OnAutoArrange);
        Register(CommandIds::MonitorOnly, &Switcher::OnMonitorOnly);
        Register(CommandIds::GroupExpand, &Switcher::OnGroupExpand);
        Register(CommandIds::GroupCollapse, &Switcher::OnGroupCollapse);
        Register(CommandIds::SortCycle, &Switcher::OnSortCycle);
        Register(CommandIds::FilterApp, &Switcher::OnFilterApp);
        Register(CommandIds::FilterDesktop, &Switcher::OnFilterDesktop);
        Register(CommandIds::FilterTabs, &Switcher::OnFilterTabs);
        Register(CommandIds::FilterClosed, &Switcher::OnFilterClosed);
        Register(CommandIds::FilterClear, &Switcher::OnFilterClear);
        for (int n = 1; n <= 9; ++n)
        {
            RegisterSelect(n);
        }
        m_dirty = true;
        Publish();
    }

    void Switcher::Register(std::string_view id, void (Switcher::*handler)())
    {
        if (auto index = m_registry.Find(id))
        {
            m_registry.SetHandler(*index,
                                  [this, handler](const CommandContext& context)
                                  {
                                      // Commands with a target come from the pointer; the
                                      // template's `focused` state is only for the keyboard.
                                      SetPointerSelection(context.target >= 0);
                                      if (context.target >= 0)
                                      {
                                          MoveTo(context.target); // a click on a card acts on that card
                                      }
                                      (this->*handler)();
                                  });
        }
    }

    void Switcher::RegisterSelect(int n)
    {
        if (auto index = m_registry.Find(SelectIndexId(n)))
        {
            m_registry.SetHandler(*index,
                                  [this, n](const CommandContext&)
                                  {
                                      SetPointerSelection(false);
                                      MoveTo(n - 1);
                                  });
        }
    }

    void Switcher::SetKeymap(std::shared_ptr<const CompiledKeymap> keymap)
    {
        m_keymap = std::move(keymap);
        m_dirty  = true;
        Publish();
    }

    void Switcher::SetAppearance(std::shared_ptr<const Customization::LayoutDefinition> layout,
                                 std::shared_ptr<const Customization::ResolvedTheme> theme,
                                 std::shared_ptr<const Customization::LayoutDefinition> portraitLayout)
    {
        m_mainLayout     = std::move(layout);
        m_portraitLayout = std::move(portraitLayout);
        m_layout         = PickLayout();
        m_theme          = std::move(theme);
        m_geometryStale  = true;
        m_dirty          = true;
        Publish();
    }

    // The portrait layout on a portrait monitor, else the main one.
    std::shared_ptr<const Customization::LayoutDefinition> Switcher::PickLayout()
    {
        if (m_monitor)
        {
            if (auto layout = m_host.MonitorLayout(m_monitor))
                return layout; // a profile's layout for this particular monitor comes first
        }
        const bool portrait = m_portraitLayout && m_monitor && m_host.IsPortrait(m_monitor);
        return portrait ? m_portraitLayout : m_mainLayout;
    }

    std::chrono::milliseconds Switcher::ShowDelay() const
    {
        if (m_layout && m_layout->behaviour.showDelayMs >= 0)
        {
            return std::chrono::milliseconds(m_layout->behaviour.showDelayMs);
        }
        return m_options.showDelay;
    }

    bool Switcher::WrapAround() const
    {
        return !m_layout || m_layout->behaviour.wrapAround;
    }

    // ---- Entry points -----------------------------------------------------------------------

    void Switcher::OnInput(const InputEvent& event, Clock::time_point now)
    {
        m_now             = now;
        m_lastInput       = now;
        m_eventAnchor     = event.anchor;
        m_eventAnchorHold = event.anchorHold;

        switch (event.type)
        {
        case InputEventType::Command:
            m_fastKey = event.fastSearch ? &event : nullptr;
            m_registry.Execute({event.command, {}, event.repeat});
            m_fastKey = nullptr;
            break;
        case InputEventType::KeyWhileOpen:
        {
            if (m_state == SwitcherState::Idle || !m_keymap)
            {
                break;
            }
            // While hints are shown, their letters pick windows even if a keymap binds them
            // (e.g. vim's h/j/k/l).
            if (m_hintsShown)
            {
                const std::wstring text = m_host.KeyText(event);
                if (m_hints.InAlphabet(text))
                {
                    TypeHint(text);
                    break;
                }
            }
            if (event.fastSearch && m_fastSearch)
            {
                // Typing is what this mode is for: no letter is a shortcut, whatever the keymap says.
                if (const std::wstring text = m_host.KeyText(event); !text.empty())
                {
                    SetSearch(m_search + text);
                    break;
                }
            }
            // The fast search key isn't in the event's modifiers, so there's no anchor to ignore.
            const CommandIndex command =
                m_keymap->LookupWhileOpen(event.vk, event.modifiers, event.fastSearch ? ModifierSpec{} : event.anchor);
            if (command == kNoCommand)
            {
                // Not a shortcut: the key types into the search.
                std::wstring text = m_host.KeyText(event);
                if (!text.empty())
                {
                    m_confirmTerminate.reset();
                    SetSearch(m_search + text);
                }
                break;
            }
            // A pending "End process?" only survives its own confirm/cancel keys.
            const auto& id = m_registry.Info(command).id;
            if (m_confirmTerminate && id != CommandIds::Activate && id != CommandIds::Cancel)
            {
                m_confirmTerminate.reset();
                m_dirty = true;
            }
            m_registry.Execute({command, {}, event.repeat});
            break;
        }
        case InputEventType::Released:
            if (m_state != SwitcherState::Idle && !m_sticky)
            {
                ActivateSelection();
            }
            else if (m_state != SwitcherState::Idle && !m_textInput)
            {
                // It became sticky (the palette) just as the keys came up, and the hook let go
                // before it heard: take the keyboard back.
                m_host.SetInputOpen(true);
            }
            break;
        case InputEventType::None: break;
        }
        Publish();
    }

    void Switcher::Execute(CommandIndex command, Clock::time_point now, int target)
    {
        m_now             = now;
        m_lastInput       = now;
        m_eventAnchor     = {};
        m_eventAnchorHold = 0;
        if (target >= static_cast<int>(m_entries.size()))
        {
            return; // the list changed under the click
        }
        CommandContext context;
        context.command = command;
        context.target  = target;
        m_registry.Execute(context);
        Publish();
    }

    void Switcher::SetSearchText(std::wstring text, Clock::time_point now)
    {
        m_now       = now;
        m_lastInput = now;
        if (m_state == SwitcherState::Idle)
        {
            return;
        }
        SetSearch(std::move(text));
        Publish();
    }

    // A rule's custom icon file stands in for the app (its shell icon is the icon itself).
    WindowModel::WindowInfo Switcher::IconSource(const WindowModel::WindowInfo& window) const
    {
        if (!m_rules || m_rules->Empty())
            return window;
        const RuleEffects effects = m_rules->For(window);
        if (effects.icon.empty())
            return window;
        WindowModel::WindowInfo source = window;
        source.appUserModelId.clear();
        source.exePath = effects.icon;
        return source;
    }

    void Switcher::PreloadIcons(const std::vector<WindowModel::WindowInfo>& windows)
    {
        for (const auto& window : windows)
            m_host.Icon(IconSource(window));
    }

    void Switcher::OnIconsLoaded()
    {
        if (m_mode == SwitcherMode::Palette)
        {
            RequestPaletteIcons();
            Publish();
            return;
        }
        RequestPaletteIcons(); // unified results: apps near the top
        for (auto* list : {&m_allEntries, &m_entries, &m_closedEntries})
        {
            for (auto& entry : *list)
            {
                if (!entry.icon && (!entry.palette || entry.kind == EntryKind::Closed))
                {
                    if (auto icon = m_host.Icon(entry.palette ? entry.window : IconSource(entry.window)))
                    {
                        entry.icon = std::move(icon);
                        m_dirty    = true;
                    }
                }
            }
        }
        Publish();
    }

    void Switcher::OnTick(Clock::time_point now)
    {
        m_now = now;
        if (m_state == SwitcherState::Idle)
        {
            return;
        }

        auto next = m_options.tickInterval;
        if (m_state == SwitcherState::Opening)
        {
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_openedAt);
            if (elapsed >= ShowDelay())
            {
                Show();
            }
            else
            {
                next = std::min(next, ShowDelay() - elapsed);
            }
        }

        // Grouped tabs: resting on a window with tabs opens them (Witch's "spring-loading").
        if (m_state == SwitcherState::Visible && m_options.tabMode == SwitcherOptions::TabMode::Grouped &&
            m_options.springLoad.count() > 0)
        {
            const auto* entry = SelectedEntry();
            if (entry && entry->kind == EntryKind::Window && entry->tabCount > 1 && entry->windowCount < 2 &&
                m_expanded != entry->window.hwnd)
            {
                const auto rested = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_selectedSince);
                if (rested >= m_options.springLoad)
                    Expand(entry->window.hwnd);
                else
                    next = std::min(next, m_options.springLoad - rested);
            }
        }

        // One entry per app: the same for an app's windows.
        if (m_state == SwitcherState::Visible && m_options.springLoad.count() > 0)
        {
            const auto* entry = SelectedEntry();
            if (entry && entry->windowCount > 1 && m_expandedApp != AppKey(entry->window))
            {
                const auto rested = std::chrono::duration_cast<std::chrono::milliseconds>(now - m_selectedSince);
                if (rested >= m_options.springLoad)
                    ExpandApp(AppKey(entry->window));
                else
                    next = std::min(next, m_options.springLoad - rested);
            }
        }

        if (!m_sticky)
        {
            // Safety net: the keys that hold the switcher open are up, but the Released
            // event never came (e.g. the hook was dropped). Act as if it had. A hold key (Caps
            // Lock in CapsLock+Tab) is swallowed by the hook, so Windows never sees it as down
            // and only the hook can tell when it's released.
            if (m_anchorHold == 0 && !m_host.AnchorHeld(m_anchor))
            {
                if (!m_anchorMissingSince)
                {
                    m_anchorMissingSince = now;
                }
                else if (now - *m_anchorMissingSince >= m_options.missedReleaseGrace)
                {
                    ATP_LOG_WARN("Switcher: modifiers released without a release event; switching anyway");
                    ActivateSelection();
                    Publish();
                    return;
                }
            }
            else
            {
                m_anchorMissingSince.reset();
            }
        }
        else if (now - m_lastInput >= m_options.stickyIdleTimeout)
        {
            ATP_LOG_INFO("Switcher: sticky mode idle too long; closing");
            Close();
            Publish();
            return;
        }

        m_host.ScheduleTick(next);
        Publish();
    }

    void Switcher::OnWindowsChanged(Clock::time_point now)
    {
        m_now = now;
        if (m_state == SwitcherState::Idle || m_mode == SwitcherMode::Palette)
        {
            return; // the palette lists commands and apps, not windows
        }
        RebuildEntries(true);
        if (m_allEntries.empty()) // no results for a search is fine; no windows at all isn't
        {
            Close();
        }
        Publish();
    }

    void Switcher::OnForegroundChanged(HWND foreground, Clock::time_point now)
    {
        m_now = now;
        if (m_state == SwitcherState::Idle || !foreground || foreground == m_previousForeground ||
            foreground == m_host.OverlayWindow())
        {
            return;
        }
        // Our own actions (closing the active window, …) move focus; only react to the user's.
        if (now - m_lastAction < m_options.ignoreFocusAfterAction)
        {
            return;
        }
        Close(); // focus moved elsewhere (e.g. a click): cancel like Windows does
        Publish();
    }

    // ---- State changes ----------------------------------------------------------------------

    void Switcher::Open(SwitcherMode mode, bool reverse, bool sticky, const ModifierSpec& anchor, bool forClosed)
    {
        auto preset = std::exchange(m_pendingPreset, std::nullopt);
        if (m_state != SwitcherState::Idle)
        {
            Move(reverse ? -1 : +1, true); // the opening shortcut again: step through the list
            return;
        }
        m_preset           = std::move(preset);
        const auto* filter = m_preset ? &m_preset->preset : nullptr;
        if (std::exchange(m_hintAlphabetChanged, false))
            m_hints = HintLabels(m_options.hintAlphabet);

        m_monitor = m_host.SwitcherMonitor();
        // Per-monitor override: the portrait layout on a portrait monitor.
        m_layout             = PickLayout();
        m_monitorOnly        = (m_options.monitorOnly || (filter && filter->currentMonitor)) && m_monitor != nullptr &&
                               mode != SwitcherMode::Palette;
        const auto windows   = m_host.CurrentWindows();
        m_previousForeground = windows.empty() ? nullptr : windows.front().hwnd;
        // Game mode: straight to the last window, with no overlay to draw over the game.
        if (m_options.gameMode && mode == SwitcherMode::AllWindows && !sticky && !forClosed && !reverse && !m_preset &&
            !m_fastKey && windows.size() > 1 && m_host.FullscreenAppInFront())
        {
            m_host.SetInputOpen(false);
            m_host.Activate(windows[1].hwnd);
            NoteAction();
            return;
        }
        m_mode                = mode;
        m_paletteFromSwitcher = false;
        m_paletteTarget.reset();
        if (mode == SwitcherMode::Palette)
        {
            // Commands act on the window that was in front.
            if (!windows.empty())
                m_paletteTarget = windows.front();
            if (m_paletteLayout)
                m_layout = m_paletteLayout;
        }
        if (m_preset && m_preset->layout)
            m_layout = m_preset->layout;
        m_appKey = windows.empty() ? std::wstring() : AppKey(windows.front());
        m_beforeApp.clear();
        for (const auto& window : windows)
        {
            if (const std::wstring app = AppKey(window); app != m_appKey)
            {
                m_beforeApp = app;
                break;
            }
        }
        // By whether the window exists, not by the list: it may be on another virtual desktop.
        std::erase_if(m_sets, [this](const auto& item) { return !m_host.WindowExists(item.first); });
        m_marked.clear();
        m_expandedApp.clear();
        m_sort = filter && !filter->sort.empty() ? SortFromName(filter->sort) : m_options.sort;
        // "Only the desktop that's showing": the desktop of the window that was in front.
        m_presetDesktop = 0;
        if (filter && filter->currentDesktop && !windows.empty())
            m_presetDesktop = windows.front().desktopNumber;
        m_closedEntries.clear();
        if (mode != SwitcherMode::Palette)
        {
            m_closedEntries = m_host.ClosedEntries();
            for (auto& entry : m_closedEntries)
                entry.icon = m_host.Icon(entry.window);
        }
        m_extraEntries.clear();
        m_extrasBuilt   = false;
        m_touched       = false;
        m_expanded      = nullptr;
        m_selectedSince = m_now;
        if (m_options.tabMode != SwitcherOptions::TabMode::Off && mode != SwitcherMode::Palette)
        {
            m_host.RefreshTabs(windows); // answers come later; the overlay doesn't wait
        }
        m_audio.clear();
        m_muteWhenRead.clear();
        m_peek.reset();
        if (m_options.soundBadges && mode != SwitcherMode::Palette)
            m_host.ReadAudio(); // the same
        m_entries.clear();
        BuildEntries(windows);
        if (m_entries.empty() && !(forClosed && !m_closedEntries.empty()))
        {
            m_host.SetInputOpen(false); // nothing to switch to
            return;
        }

        // Start on the previous window (second in MRU order among the shown ones), even when
        // pinned windows sort ahead of it; reverse starts at the end.
        if (mode == SwitcherMode::Palette)
        {
            m_selected = 0;
        }
        else if (reverse)
        {
            m_selected = static_cast<int>(m_entries.size()) - 1;
            if (m_selected > 0 && m_entries.back().kind == EntryKind::Command)
                --m_selected; // the last window, not "Show desktop"
        }
        else
        {
            // With no open windows the list can still hold closed ones: start on the first.
            HWND previous = m_mruOrder.empty() ? nullptr : m_mruOrder.size() > 1 ? m_mruOrder[1] : m_mruOrder.front();
            if (const HWND predicted = PredictedWindow())
                previous = predicted;
            m_selected = 0;
            if (m_options.oneEntryPerApp && mode == SwitcherMode::AllWindows)
            {
                // The previous app: its entry stands for all its windows.
                const auto window =
                    std::find_if(windows.begin(), windows.end(), [&](const auto& w) { return w.hwnd == previous; });
                std::wstring app = window == windows.end() ? std::wstring() : AppKey(*window);
                if (app == m_appKey)
                    app = m_beforeApp;
                for (const auto& entry : m_entries)
                {
                    if (!app.empty() && entry.kind == EntryKind::Window && AppKey(entry.window) == app)
                    {
                        previous = entry.window.hwnd;
                        break;
                    }
                }
            }
            for (std::size_t i = 0; i < m_entries.size(); ++i)
            {
                if (m_entries[i].window.hwnd == previous && m_entries[i].kind == EntryKind::Window)
                {
                    m_selected = static_cast<int>(i);
                }
            }
        }

        m_hintsShown = m_options.hintMode == SwitcherOptions::HintMode::Always && mode != SwitcherMode::Palette;
        m_hintTyped.clear();
        m_state = SwitcherState::Opening;
        // Nothing to release: behave as sticky. Some layouts (Canvas) are always sticky.
        m_sticky = sticky || (IsEmpty(anchor) && m_eventAnchorHold == 0) || (m_layout && m_layout->behaviour.sticky);
        m_anchor = anchor;
        m_anchorHold = m_eventAnchorHold;
        m_openedAt   = m_now;
        m_anchorMissingSince.reset();
        m_showCheatSheet = false;
        m_confirmTerminate.reset();
        m_dirty = true;
        m_host.SetInputOpen(true);

        if (ShowDelay().count() <= 0 || mode == SwitcherMode::Palette)
        {
            Show(); // the palette is asked for on purpose: no quick-switch to wait for
        }
        else
        {
            m_host.ScheduleTick(ShowDelay());
        }
    }

    void Switcher::Show()
    {
        m_state        = SwitcherState::Visible;
        m_visibleSince = m_now;
        m_dirty        = true;
        m_host.ScheduleTick(m_options.tickInterval);
    }

    void Switcher::ActivateSelection()
    {
        const auto* selected = SelectedEntry();
        if (m_mode == SwitcherMode::Palette || (selected && selected->palette))
        {
            RunPaletteItem(); // an app, desktop or closed window among the results
            return;
        }
        const HWND target = SelectedWindow();
        std::optional<std::pair<WindowModel::WindowInfo, std::wstring>> tab;
        if (selected && selected->kind == EntryKind::Tab)
        {
            tab.emplace(selected->window, selected->tabId);
        }
        if (selected)
        {
            Learn(*selected);
        }
        const std::vector<HWND> companions = target ? Companions(target) : std::vector<HWND>();
        // Release the keyboard and hide the overlay before switching, like Windows: observers
        // see the closed state before the target window comes forward.
        Close();
        Publish();
        if (target)
        {
            m_host.Activate(target);
            // The others go right behind it, in the order they had.
            HWND front = target;
            for (const HWND other : companions)
            {
                if (m_host.Actions().StackBehind(other, front))
                    front = other;
            }
        }
        if (tab)
        {
            // The window first: bringing a window forward only works right after the user's
            // input, and selecting the tab goes through the Integrations thread.
            m_host.ActivateTab(tab->first, tab->second);
        }
        NoteAction();
    }

    void Switcher::Close()
    {
        m_state  = SwitcherState::Idle;
        m_sticky = false;
        m_allEntries.clear();
        m_entries.clear();
        m_search.clear();
        m_textInput  = false;
        m_fastSearch = false;
        m_pinyin.Trim();
        m_hintsShown = false;
        m_hintTyped.clear();
        m_mruOrder.clear();
        m_selected         = -1;
        m_pointerSelection = false;
        m_showCheatSheet   = false;
        m_confirmTerminate.reset();
        m_anchorMissingSince.reset();
        m_geometry.reset();
        m_geometryStale = true;
        m_dirty         = true;
        m_expanded      = nullptr;
        m_expandedApp.clear();
        m_marked.clear();
        m_extraEntries.clear();
        m_extrasBuilt = false;
        m_closedEntries.clear();
        m_chips.clear();
        if (m_mode == SwitcherMode::Palette)
        {
            m_mode   = SwitcherMode::AllWindows;
            m_layout = PickLayout();
        }
        m_paletteTarget.reset();
        m_paletteFromSwitcher = false;
        if (m_preset)
        {
            m_preset.reset();
            m_layout = PickLayout();
        }
        m_host.SetInputOpen(false);
    }

    void Switcher::SetPresets(std::vector<PresetLook> presets)
    {
        m_presets = std::move(presets);
    }

    void Switcher::OpenPreset(std::string_view name)
    {
        const auto found = std::find_if(m_presets.begin(), m_presets.end(),
                                        [name](const PresetLook& look) { return look.preset.name == name; });
        if (found == m_presets.end())
        {
            ATP_LOG_WARN("No switcher preset \"{}\"", std::string(name));
            return;
        }
        using Customization::PresetScope;
        const auto& preset      = found->preset;
        const bool palette      = preset.scope == PresetScope::Apps || preset.scope == PresetScope::Palette;
        const SwitcherMode mode = palette             ? SwitcherMode::Palette
                                  : preset.currentApp ? SwitcherMode::CurrentApp
                                                      : SwitcherMode::AllWindows;
        m_pendingPreset         = *found;
        Open(mode, false, palette, m_eventAnchor);
        Publish(); // called from the engine's handler, outside OnInput/Execute
    }

    void Switcher::Move(int delta, bool wrap)
    {
        if (m_entries.empty())
        {
            return;
        }
        const int count = static_cast<int>(m_entries.size());
        int target      = m_selected + delta;
        target          = wrap ? ((target % count) + count) % count : std::clamp(target, 0, count - 1);
        MoveTo(target);
    }

    void Switcher::Navigate(Customization::NavDirection direction, int fallbackDelta)
    {
        const auto* geometry = Geometry();
        if (!geometry || m_selected < 0 || geometry->items.empty())
        {
            Move(fallbackDelta, false);
            return;
        }
        MoveTo(geometry->Neighbour(m_selected, direction)); // -1 at an edge: stay put
    }

    void Switcher::Page(int direction)
    {
        const auto* geometry = Geometry();
        const int size = geometry ? std::max(1, geometry->PageSize()) : m_options.gridColumns * m_options.pageRows;
        Move(direction * size, false);
    }

    // Recomputed lazily: only when the entries changed (or, for the filmstrip, the selection).
    const Customization::LayoutGeometry* Switcher::Geometry()
    {
        if (!m_layout || m_state == SwitcherState::Idle)
        {
            return nullptr; // (an empty list still has geometry: the "no results" overlay)
        }
        const bool selectionMatters = m_layout->arrangement == Customization::Arrangement::Filmstrip ||
                                      m_layout->arrangement == Customization::Arrangement::Carousel;
        if (m_geometryStale || (selectionMatters && m_geometrySelected != m_selected))
        {
            m_geometry = m_host.ComputeGeometry(*m_layout, m_entries, m_selected, !m_search.empty() || m_textInput);
            m_geometryStale    = false;
            m_geometrySelected = m_selected;
        }
        return m_geometry.get();
    }

    void Switcher::SetPointerSelection(bool pointer)
    {
        if (m_pointerSelection != pointer)
        {
            m_pointerSelection = pointer;
            m_dirty            = true;
        }
    }

    void Switcher::MoveTo(int index)
    {
        if (index < 0 || index >= static_cast<int>(m_entries.size()) || index == m_selected)
        {
            return;
        }
        m_touched       = true;
        m_selected      = index;
        m_selectedSince = m_now;
        if (m_expanded && m_entries[static_cast<std::size_t>(index)].window.hwnd != m_expanded)
        {
            // Leaving an open group folds it away; the selection stays on the same entry.
            const HWND hwnd          = m_entries[static_cast<std::size_t>(index)].window.hwnd;
            const std::wstring tabId = m_entries[static_cast<std::size_t>(index)].tabId;
            m_expanded               = nullptr;
            RebuildEntries(false);
            if (const int again = IndexOf(hwnd, tabId); again >= 0)
                m_selected = again;
        }
        if (!m_expandedApp.empty() && AppKey(m_entries[static_cast<std::size_t>(m_selected)].window) != m_expandedApp)
        {
            // Leaving an open app folds its windows away too.
            const auto& entry        = m_entries[static_cast<std::size_t>(m_selected)];
            const auto palette       = entry.palette;
            const HWND hwnd          = entry.window.hwnd;
            const std::wstring tabId = entry.tabId;
            const std::wstring title = entry.window.title;
            m_expandedApp.clear();
            RebuildEntries(false);
            for (std::size_t i = 0; i < m_entries.size(); ++i)
            {
                // Items that aren't windows have no handle: "Show desktop" is found by what it does.
                const auto& again = m_entries[i];
                if (palette ? again.palette && again.palette->command == palette->command && again.window.title == title
                            : !again.palette && again.window.hwnd == hwnd && again.tabId == tabId)
                {
                    m_selected = static_cast<int>(i);
                    break;
                }
            }
        }
        if (m_state == SwitcherState::Visible &&
            (m_options.oneEntryPerApp || m_options.tabMode == SwitcherOptions::TabMode::Grouped) &&
            m_options.springLoad.count() > 0)
        {
            m_host.ScheduleTick(std::min(m_options.springLoad, m_options.tickInterval));
        }
        m_dirty = true;
    }

    void Switcher::BuildEntries(const std::vector<WindowModel::WindowInfo>& windows)
    {
        m_allEntries.clear();
        m_mruOrder.clear();
        if (m_mode == SwitcherMode::Palette)
        {
            PaletteInput input;
            input.commands       = &m_registry;
            input.target         = m_paletteTarget;
            input.apps           = m_host.PaletteApps();
            input.desktops       = m_host.PaletteDesktops(m_currentDesktop);
            input.currentDesktop = m_currentDesktop;
            input.actions        = m_host.PaletteActions();
            m_allEntries         = BuildPaletteEntries(input);
            if (m_preset && m_preset->preset.scope == Customization::PresetScope::Apps)
                std::erase_if(m_allEntries, [](const SwitcherEntry& e) { return e.kind != EntryKind::App; });
            Filter();
            return;
        }
        for (const auto& window : windows)
        {
            if (m_mode == SwitcherMode::CurrentApp && AppKey(window) != m_appKey)
            {
                continue;
            }
            if (m_monitorOnly && window.monitor != m_monitor)
            {
                continue;
            }
            m_mruOrder.push_back(window.hwnd);
            SwitcherEntry entry;
            entry.window = window;
            entry.pinned = m_pinned.count(window.hwnd) != 0;
            entry.marked = m_marked.count(window.hwnd) != 0;
            if (const auto set = m_sets.find(window.hwnd); set != m_sets.end())
                entry.set = set->second;
            if (m_rules && !m_rules->Empty())
            {
                const RuleEffects effects = m_rules->For(window);
                entry.pinned |= effects.pin;
                entry.displayName = effects.displayName;
                entry.accent      = effects.accent;
                entry.ruleGroup   = effects.group;
                entry.position    = effects.position;
            }
            entry.icon = m_host.Icon(IconSource(window));
            m_allEntries.push_back(std::move(entry));
        }
        // Sort modes; within equal keys, most recently used first.
        const auto byKey = [this](auto key)
        {
            std::stable_sort(m_allEntries.begin(), m_allEntries.end(),
                             [&](const SwitcherEntry& a, const SwitcherEntry& b) { return key(a, b); });
        };
        switch (m_sort)
        {
        case SortMode::Recent: break;
        case SortMode::App:
            byKey([](const SwitcherEntry& a, const SwitcherEntry& b)
                  { return CompareNoCase(EntryAppName(a), EntryAppName(b)) < 0; });
            break;
        case SortMode::Monitor:
            byKey([](const SwitcherEntry& a, const SwitcherEntry& b)
                  { return a.window.monitorNumber < b.window.monitorNumber; });
            break;
        case SortMode::Desktop:
            byKey([](const SwitcherEntry& a, const SwitcherEntry& b)
                  { return a.window.desktopNumber < b.window.desktopNumber; });
            break;
        case SortMode::Title:
            byKey([](const SwitcherEntry& a, const SwitcherEntry& b)
                  { return CompareNoCase(a.window.title, b.window.title) < 0; });
            break;
        }
        std::stable_partition(m_allEntries.begin(), m_allEntries.end(),
                              [](const SwitcherEntry& e) { return e.pinned; });
        // Rules with a fixed position go to that place (lowest position first).
        std::vector<SwitcherEntry> placed;
        for (auto it = m_allEntries.begin(); it != m_allEntries.end();)
        {
            if (it->position > 0)
            {
                placed.push_back(std::move(*it));
                it = m_allEntries.erase(it);
            }
            else
            {
                ++it;
            }
        }
        std::stable_sort(placed.begin(), placed.end(),
                         [](const SwitcherEntry& a, const SwitcherEntry& b) { return a.position < b.position; });
        for (auto& entry : placed)
        {
            const auto at = std::min(static_cast<std::size_t>(entry.position - 1), m_allEntries.size());
            m_allEntries.insert(m_allEntries.begin() + static_cast<std::ptrdiff_t>(at), std::move(entry));
        }
        AddTabs();
        if (m_preset)
        {
            // What the preset lists.
            using Customization::PresetScope;
            const auto& preset = m_preset->preset;
            std::erase_if(m_allEntries,
                          [&](const SwitcherEntry& e)
                          {
                              if (preset.scope == PresetScope::Windows && e.kind != EntryKind::Window)
                                  return true;
                              if (preset.scope == PresetScope::Tabs && e.kind != EntryKind::Tab)
                                  return true;
                              if (m_presetDesktop > 0 && e.window.desktopNumber != m_presetDesktop)
                                  return true;
                              return !preset.ruleGroup.empty() &&
                                     CompareNoCase(e.ruleGroup, Common::ToUtf16(preset.ruleGroup)) != 0;
                          });
            std::erase_if(m_mruOrder,
                          [this](HWND hwnd)
                          {
                              return std::none_of(m_allEntries.begin(), m_allEntries.end(),
                                                  [hwnd](const SwitcherEntry& e) { return e.window.hwnd == hwnd; });
                          });
        }
        // Frequency: worked out once per opening, not per key press.
        m_frequency.assign(m_allEntries.size(), 1.0);
        if (auto* memory = m_host.Memory(); memory && m_options.search.frequency > 0)
        {
            const auto now = m_host.WallClock();
            for (std::size_t i = 0; i < m_allEntries.size(); ++i)
                m_frequency[i] =
                    memory->FrequencyWeight(AppKey(m_allEntries[i].window), now, m_options.search.frequency);
        }
        m_hints.Assign(m_mruOrder);
        for (auto& entry : m_allEntries)
        {
            if (entry.kind == EntryKind::Window)
            {
                entry.hintLabel = std::wstring(m_hints.LabelFor(entry.window.hwnd));
            }
        }
        Filter();
    }

    // Tab entries go right after their window. A window's selected tab
    // isn't listed: the window entry stands for it.
    void Switcher::AddTabs()
    {
        using TabMode = SwitcherOptions::TabMode;
        using Customization::PresetScope;
        // A "tabs" preset lists every tab; a "windows" preset none.
        TabMode mode = m_options.tabMode;
        if (m_preset && m_preset->preset.scope == PresetScope::Windows)
            mode = TabMode::Off;
        else if (m_preset && m_preset->preset.scope == PresetScope::Tabs && mode != TabMode::Off)
            mode = TabMode::All;
        const auto* store = mode == TabMode::Off ? nullptr : m_host.Tabs();
        if (!store)
        {
            return;
        }
        const auto tabEntry = [](const SwitcherEntry& parent, const Integrations::TabStore::Tab& tab)
        {
            SwitcherEntry entry = parent;
            entry.kind          = EntryKind::Tab;
            entry.tabId         = tab.info.id;
            entry.windowTitle   = parent.window.title;
            entry.window.title  = tab.info.title;
            if (tab.info.icon)
                entry.icon = tab.info.icon; // the site's
            entry.pinned   = false;
            entry.marked   = false; // actions on several act on windows
            entry.set      = 0;
            entry.position = 0;
            entry.hintLabel.clear();
            return entry;
        };
        std::vector<Integrations::TabStore::Tab> recent;
        if (mode == TabMode::Recent)
        {
            recent = store->RecentTabs(m_mruOrder, static_cast<std::size_t>(std::max(0, m_options.recentTabs)));
        }
        std::vector<SwitcherEntry> entries;
        entries.reserve(m_allEntries.size() + recent.size());
        for (auto& window : m_allEntries)
        {
            const HWND hwnd = window.window.hwnd;
            if (mode == TabMode::Grouped)
            {
                window.tabCount = static_cast<int>(store->AllTabs(hwnd).size());
                entries.push_back(window);
                if (hwnd != m_expanded)
                    continue;
            }
            else
            {
                entries.push_back(window);
            }
            const auto tabs = mode == TabMode::Recent ? recent : store->OtherTabs(hwnd);
            for (const auto& tab : tabs)
            {
                if (tab.window == hwnd)
                {
                    entries.push_back(tabEntry(window, tab));
                }
            }
        }
        if (mode == TabMode::ByApp)
        {
            // Each app's windows and tabs together, apps in the order their first window comes.
            std::map<std::wstring, std::size_t> firstOfApp;
            for (std::size_t i = 0; i < entries.size(); ++i)
            {
                firstOfApp.emplace(AppKey(entries[i].window), i);
            }
            std::stable_sort(entries.begin(), entries.end(), [&](const SwitcherEntry& a, const SwitcherEntry& b)
                             { return firstOfApp[AppKey(a.window)] < firstOfApp[AppKey(b.window)]; });
        }
        m_allEntries = std::move(entries);
    }

    void Switcher::OnTabsChanged(Clock::time_point now)
    {
        m_now = now;
        if (m_state == SwitcherState::Idle || m_mode == SwitcherMode::Palette ||
            m_options.tabMode == SwitcherOptions::TabMode::Off)
        {
            return;
        }
        // The list doesn't move under someone picking from it. Search results do take them in:
        // people type straight after opening, and the tab they want may be a moment behind. What's
        // selected stays selected.
        if (m_touched && m_search.empty())
        {
            return;
        }
        RebuildEntries(true);
        Publish();
    }

    void Switcher::SetTabOptions(SwitcherOptions::TabMode mode, int recentTabs, std::chrono::milliseconds springLoad)
    {
        m_options.tabMode    = mode;
        m_options.recentTabs = recentTabs;
        m_options.springLoad = springLoad;
    }

    void Switcher::SetListOptions(SwitcherOptions::SearchOptions search, SortMode sort, bool showClosed)
    {
        m_options.search     = search;
        m_options.sort       = sort;
        m_options.showClosed = showClosed;
    }

    void Switcher::SetBehaviour(const SwitcherOptions& options)
    {
        m_options.showDelay         = options.showDelay;
        m_options.stickyIdleTimeout = options.stickyIdleTimeout;
        m_options.hintMode          = options.hintMode;
        m_options.monitorOnly       = options.monitorOnly;
        m_options.predict           = options.predict;
        m_options.oneEntryPerApp    = options.oneEntryPerApp;
        m_options.desktopEntry      = options.desktopEntry;
        m_options.gameMode          = options.gameMode;
        m_options.soundBadges       = options.soundBadges;
        m_options.peek              = options.peek;
        m_options.peekDelay         = options.peekDelay;
        if (m_options.hintAlphabet != options.hintAlphabet)
        {
            // Labels on screen keep working until the switcher closes.
            m_options.hintAlphabet = options.hintAlphabet;
            m_hintAlphabetChanged  = true;
        }
    }

    void Switcher::Expand(HWND window)
    {
        if (m_expanded == window)
            return;
        m_expanded = window;
        RebuildEntries(true);
    }

    void Switcher::OnGroupExpand()
    {
        const auto* entry = SelectedEntry();
        if (entry && entry->windowCount > 1 && m_expandedApp != AppKey(entry->window))
        {
            m_touched = true;
            ExpandApp(AppKey(entry->window));
            return;
        }
        if (m_options.tabMode != SwitcherOptions::TabMode::Grouped || !entry || entry->kind != EntryKind::Window ||
            entry->tabCount < 2)
        {
            return;
        }
        m_touched = true;
        Expand(entry->window.hwnd);
    }

    void Switcher::OnGroupCollapse()
    {
        if (!m_expanded && !m_expandedApp.empty())
        {
            m_touched = true;
            ExpandApp({});
            return;
        }
        if (!m_expanded)
            return;
        const HWND window = m_expanded;
        m_touched         = true;
        Expand(nullptr);
        if (const int index = IndexOf(window, {}); index >= 0)
            m_selected = index; // back on the window when a tab of it was selected
    }

    // m_entries = what matches the search, best first: the filters typed
    // into it narrow the list, then the rest of the text ranks what's left.
    void Switcher::Filter()
    {
        m_geometryStale    = true;
        const bool palette = m_mode == SwitcherMode::Palette;
        Search::ParsedQuery query;
        if (palette)
            query.text = m_search;
        else
            query = Search::ParseQuery(m_search);
        m_chips.clear();
        std::vector<std::wstring> values;
        for (const auto& filter : query.filters)
        {
            m_chips.push_back({ChipLabel(filter), filter.without, {}});
            values.push_back(Search::FoldText(filter.value, true));
        }

        // What can be shown: the windows (and tabs), or the closed ones for "closed:".
        const bool closedOnly = query.Has(FilterKind::Closed);
        std::vector<const SwitcherEntry*> pool;
        pool.reserve(m_allEntries.size());
        for (const auto& entry : closedOnly ? m_closedEntries : m_allEntries)
        {
            if (PassesFilters(entry, query, values))
                pool.push_back(&entry);
        }
        if (query.text.empty())
        {
            m_entries.clear();
            m_entries.reserve(pool.size() + m_closedEntries.size());
            for (const auto* entry : pool)
                m_entries.push_back(*entry);
            if (palette)
            {
                RequestPaletteIcons();
            }
            else if (query.filters.empty())
            {
                CollapseApps();
                Group();
                if (m_options.showClosed && m_mode == SwitcherMode::AllWindows && !m_closedEntries.empty())
                {
                    // Recently closed windows as the last section.
                    const int group = m_entries.empty() ? 0 : m_entries.back().group + 1;
                    for (auto entry : m_closedEntries)
                    {
                        entry.group      = group;
                        entry.groupLabel = Common::Localization::Tr("chip.closed", L"Recently closed");
                        m_entries.push_back(std::move(entry));
                    }
                }
                AddDesktopEntry();
            }
            return;
        }

        // Unified results: apps, desktops and closed windows rank with the windows, a
        // little below them when the match is as good.
        const std::size_t windowCount = pool.size();
        if (!palette && m_options.search.unified && query.filters.empty())
        {
            if (!m_extrasBuilt)
            {
                PaletteInput input;
                input.apps           = m_host.PaletteApps();
                input.desktops       = m_host.PaletteDesktops(m_currentDesktop);
                input.currentDesktop = m_currentDesktop;
                m_extraEntries       = BuildPaletteEntries(input);
                m_extrasBuilt        = true;
            }
            for (const auto& entry : m_extraEntries)
                pool.push_back(&entry);
            for (const auto& entry : m_closedEntries)
                pool.push_back(&entry);
        }

        // Ranking inputs. The extra fields point into the entries themselves: nothing is copied.
        const auto& options = m_options.search;
        std::unordered_map<HWND, int> recencyOf;
        recencyOf.reserve(m_mruOrder.size());
        for (std::size_t i = 0; i < m_mruOrder.size(); ++i)
            recencyOf.emplace(m_mruOrder[i], static_cast<int>(i));
        const SearchMemory* memory = options.learn ? m_host.Memory() : nullptr;
        const auto* choice         = memory && !palette ? memory->ChoiceFor(query.text) : nullptr;

        std::vector<std::wstring> appNames;
        appNames.reserve(pool.size());
        std::vector<std::wstring_view> extras;
        constexpr std::size_t kMaxExtras = 6;
        extras.reserve(pool.size() * (kMaxExtras + 2));               // and the pinyin of the title and app name
        std::vector<std::pair<std::size_t, std::size_t>> extraRanges; // offset and count per candidate
        extraRanges.reserve(pool.size());
        for (const auto* entry : pool)
        {
            appNames.push_back(EntryAppName(*entry));
            const std::size_t offset = extras.size();
            const auto add           = [&](bool on, const std::wstring& field)
            {
                if (on && !field.empty())
                    extras.push_back(field);
            };
            const auto& window = entry->window;
            if (options.pinyin)
            {
                const std::wstring* const fields[] = {&window.title, &appNames.back()};
                for (const auto* field : fields)
                {
                    if (const auto pinyin = m_pinyin.Of(*field); !pinyin.empty())
                        extras.push_back(pinyin);
                }
            }
            add(options.processName, window.processName);
            add(options.exePath, window.exePath);
            add(options.monitor, window.monitorName);
            add(options.desktop, window.desktopName);
            add(options.ruleGroup, entry->ruleGroup);
            add(options.windowTitle && entry->kind == EntryKind::Tab, entry->windowTitle);
            extraRanges.emplace_back(offset, extras.size() - offset);
        }

        const bool fromAll = !closedOnly;
        std::vector<Search::Candidate> candidates;
        candidates.reserve(pool.size());
        for (std::size_t i = 0; i < pool.size(); ++i)
        {
            const SwitcherEntry& entry = *pool[i];
            Search::Candidate candidate;
            candidate.title   = entry.window.title;
            candidate.appName = appNames[i];
            candidate.extras =
                std::span<const std::wstring_view>(extras.data() + extraRanges[i].first, extraRanges[i].second);
            if (entry.IsWindowLike() && !palette)
            {
                const auto found  = recencyOf.find(entry.window.hwnd);
                candidate.recency = found == recencyOf.end() ? static_cast<int>(m_mruOrder.size()) : found->second;
                if (fromAll && i < windowCount)
                {
                    const auto index = static_cast<std::size_t>(pool[i] - m_allEntries.data());
                    if (index < m_frequency.size())
                        candidate.weight = m_frequency[index];
                }
                if (choice)
                    candidate.priority = SearchMemory::Fit(*choice, AppKey(entry.window), entry.window.title);
            }
            else
            {
                // Palette items rank by their own order (window commands first); unified extras
                // come after every window with the same score.
                candidate.recency = static_cast<int>(i);
                if (i >= windowCount)
                    candidate.weight = 0.9;
            }
            candidates.push_back(candidate);
        }
        Search::RankOptions rankOptions;
        rankOptions.mode            = options.mode;
        rankOptions.recencyStrength = options.recency;
        rankOptions.typos           = options.typos;
        const Search::Pattern pattern(query.text, options.foldAccents);
        const auto hits = Search::Rank(pattern, candidates, rankOptions);
        m_entries.clear();
        m_entries.reserve(hits.size());
        for (const auto& hit : hits)
        {
            SwitcherEntry entry  = *pool[static_cast<std::size_t>(hit.index)];
            entry.titleMatches   = hit.title;
            entry.appNameMatches = hit.appName;
            m_entries.push_back(std::move(entry));
        }
        // Then windows with the words on their screen, in the order they were used. Not in fast
        // search, which switches on what's typed and shouldn't land on a surprise.
        if (options.screenText && !palette && !closedOnly && !m_fastSearch && !pattern.Empty())
        {
            std::vector<bool> found(pool.size());
            for (const auto& hit : hits)
                found[static_cast<std::size_t>(hit.index)] = true;
            for (std::size_t i = 0; i < windowCount; ++i)
            {
                if (found[i] || pool[i]->kind != EntryKind::Window)
                    continue;
                const auto* text = m_host.TextOf(pool[i]->window.hwnd);
                if (auto excerpt = text ? text->Find(pattern) : std::nullopt)
                {
                    SwitcherEntry entry = *pool[i];
                    entry.excerpt       = std::move(*excerpt);
                    m_entries.push_back(std::move(entry));
                }
            }
        }
        if (palette || windowCount < pool.size())
            RequestPaletteIcons();
    }

    // The selection stays on the same window while it's still a result; otherwise the best
    // result is selected.
    void Switcher::SetSearch(std::wstring text)
    {
        if (text == m_search)
        {
            return;
        }
        // ">" at the start turns the switcher into the command palette for the selected window.
        if (m_mode != SwitcherMode::Palette && m_search.empty() && text.starts_with(L'>'))
        {
            const auto* selectedEntry = SelectedEntry();
            EnterPalette(selectedEntry ? std::optional(selectedEntry->window) : std::nullopt);
            text.erase(0, 1);
            if (text.empty())
            {
                return;
            }
        }
        const bool palette       = m_mode == SwitcherMode::Palette;
        const auto* before       = palette ? nullptr : SelectedEntry();
        const HWND selected      = before ? before->window.hwnd : nullptr;
        const std::wstring tabId = before ? before->tabId : std::wstring();
        m_search                 = std::move(text);
        m_touched                = true;
        Filter();
        const int index = selected ? IndexOf(selected, tabId) : -1;
        m_selected      = index >= 0 ? index : m_entries.empty() ? -1 : 0;
        m_dirty         = true;
        if (m_fastSearch)
        {
            // The best match, but not the window the user is already in when there's another.
            m_selected = m_entries.empty() ? -1 : 0;
            if (m_entries.size() > 1 && m_entries[0].kind == EntryKind::Window &&
                m_entries[0].window.hwnd == m_previousForeground)
                m_selected = 1;
        }
        else if (m_state == SwitcherState::Opening)
        {
            Show(); // typing shows the overlay straight away
        }
    }

    void Switcher::RebuildEntries(bool keepSelection)
    {
        const auto* before       = SelectedEntry();
        const HWND selected      = before ? before->window.hwnd : nullptr;
        const std::wstring tabId = before ? before->tabId : std::wstring();
        const int oldSelected    = m_selected;
        BuildEntries(m_host.CurrentWindows());
        m_selected = m_entries.empty() ? -1 : std::clamp(oldSelected, 0, static_cast<int>(m_entries.size()) - 1);
        if (keepSelection && selected && m_mode != SwitcherMode::Palette)
        {
            int index = IndexOf(selected, tabId);
            if (index < 0)
            {
                index = IndexOf(selected, {}); // the tab is gone: its window
            }
            if (index >= 0)
            {
                m_selected = index;
            }
        }
        m_dirty = true;
    }

    const SwitcherEntry* Switcher::SelectedEntry() const
    {
        return m_selected >= 0 && static_cast<std::size_t>(m_selected) < m_entries.size()
                   ? &m_entries[static_cast<std::size_t>(m_selected)]
                   : nullptr;
    }

    int Switcher::IndexOf(HWND hwnd, const std::wstring& tabId) const
    {
        for (std::size_t i = 0; i < m_entries.size(); ++i)
        {
            if (m_entries[i].window.hwnd == hwnd && m_entries[i].tabId == tabId)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    HWND Switcher::SelectedWindow() const
    {
        if (m_selected < 0 || static_cast<std::size_t>(m_selected) >= m_entries.size())
        {
            return nullptr;
        }
        const auto& entry = m_entries[static_cast<std::size_t>(m_selected)];
        return entry.palette ? entry.palette->window : entry.window.hwnd;
    }

    // The window the selection stands for: the window itself, or the one a palette command
    // acts on. Null when there's none.
    const WindowModel::WindowInfo* Switcher::SelectedTarget() const
    {
        if (m_selected < 0 || static_cast<std::size_t>(m_selected) >= m_entries.size())
        {
            return nullptr;
        }
        const auto& entry = m_entries[static_cast<std::size_t>(m_selected)];
        if (!entry.palette)
        {
            return &entry.window;
        }
        return entry.palette->window && m_paletteTarget && m_paletteTarget->hwnd == entry.palette->window
                   ? &*m_paletteTarget
                   : nullptr;
    }

    void Switcher::NoteAction()
    {
        m_lastAction = m_now;
    }

    // ---- Command handlers -------------------------------------------------------------------

    void Switcher::OnActivate()
    {
        if (m_confirmTerminate)
        {
            m_host.Actions().TerminateProcess(*m_confirmTerminate);
            m_confirmTerminate.reset();
            m_dirty = true;
            NoteAction();
            if (m_mode == SwitcherMode::Palette)
            {
                Close(); // the palette's job is done
            }
            return;
        }
        ActivateSelection();
    }

    void Switcher::OnCancel()
    {
        if (m_confirmTerminate)
        {
            m_confirmTerminate.reset(); // cancel the confirmation, keep the switcher open
            m_dirty = true;
            return;
        }
        if (!m_search.empty())
        {
            SetSearch({}); // first Escape clears the search, the next one closes
            return;
        }
        const bool tookFocus = m_textInput;
        const HWND previous  = m_previousForeground;
        Close();
        if (tookFocus && previous)
        {
            Publish();
            m_host.Activate(previous); // the overlay had the focus: give it back
            NoteAction();
        }
    }

    void Switcher::OnCloseWindow()
    {
        if (const auto* entry = SelectedEntry(); entry && entry->kind == EntryKind::Tab)
        {
            // Close the tab, and take it off the list now rather than after the next read.
            m_host.CloseTab(entry->window, entry->tabId);
            const HWND hwnd          = entry->window.hwnd;
            const std::wstring tabId = entry->tabId;
            const auto closed = std::find_if(m_allEntries.begin(), m_allEntries.end(), [&](const SwitcherEntry& e)
                                             { return e.window.hwnd == hwnd && e.tabId == tabId; });
            if (closed != m_allEntries.end())
            {
                // Its frequency weight goes too, so the others keep their own.
                const auto index = closed - m_allEntries.begin();
                if (index < std::ssize(m_frequency))
                    m_frequency.erase(m_frequency.begin() + index);
                m_allEntries.erase(closed);
            }
            m_entries.erase(m_entries.begin() + m_selected);
            m_selected      = std::min(m_selected, static_cast<int>(m_entries.size()) - 1);
            m_geometryStale = true;
            m_dirty         = true;
            NoteAction();
            return;
        }
        ActOnTargets([this](HWND hwnd) { return m_host.Actions().Close(hwnd); });
    }

    void Switcher::OnCloseApp()
    {
        const auto* target = SelectedTarget();
        if (!target || !target->hwnd)
        {
            return;
        }
        const std::wstring app = AppKey(*target);
        if (m_mode == SwitcherMode::Palette)
        {
            for (const auto& window : m_host.CurrentWindows())
            {
                if (AppKey(window) == app)
                    m_host.Actions().Close(window.hwnd);
            }
        }
        else
        {
            for (const auto& entry : m_entries)
            {
                if (entry.kind == EntryKind::Window && AppKey(entry.window) == app)
                    m_host.Actions().Close(entry.window.hwnd);
            }
        }
        NoteAction();
    }

    void Switcher::OnMinimize()
    {
        ActOnTargets([this](HWND hwnd) { return m_host.Actions().Minimize(hwnd); });
    }

    void Switcher::OnToggleMaximize()
    {
        ActOnTargets([this](HWND hwnd) { return m_host.Actions().ToggleMaximize(hwnd); });
    }

    void Switcher::OnTerminate()
    {
        const auto* target = SelectedTarget();
        if (!target || !target->hwnd)
        {
            return;
        }
        const auto& window     = *target;
        m_confirmTerminate     = window.processId;
        m_confirmTerminateName = window.processName.empty() ? window.title : window.processName;
        m_dirty                = true;
    }

    void Switcher::OnMoveToPreviousMonitor()
    {
        ActOnTargets(
            [this](HWND hwnd)
            {
                m_host.Actions().MoveToMonitor(hwnd, MonitorDirection::Previous);
                NoteMonitorMove(hwnd);
                return true;
            });
    }

    void Switcher::OnMoveToNextMonitor()
    {
        ActOnTargets(
            [this](HWND hwnd)
            {
                m_host.Actions().MoveToMonitor(hwnd, MonitorDirection::Next);
                NoteMonitorMove(hwnd);
                return true;
            });
    }

    void Switcher::OnTogglePin()
    {
        const HWND hwnd = SelectedWindow();
        if (!hwnd)
        {
            return;
        }
        if (!m_pinned.erase(hwnd))
        {
            m_pinned.insert(hwnd);
        }
        RebuildEntries(true);
    }

    // ---- Placement and more window actions --------------------------------
    // The switcher stays open after placing a window, like after minimising one, so several
    // windows can be arranged in one go.

    void Switcher::OnSnap(SnapTarget target)
    {
        if (HWND hwnd = SelectedWindow())
        {
            m_host.Actions().Snap(hwnd, target);
            NoteAction();
        }
    }

    void Switcher::OnCentre()
    {
        ActOnTargets([this](HWND hwnd) { return m_host.Actions().Centre(hwnd); });
    }

    void Switcher::OnRestorePlacement()
    {
        ActOnTargets([this](HWND hwnd) { return m_host.Actions().RestorePlacement(hwnd); });
    }

    void Switcher::PlaceSelected(const CustomPosition& position)
    {
        if (m_state == SwitcherState::Idle)
            return;
        if (HWND hwnd = SelectedWindow())
        {
            m_host.Actions().SnapTo(hwnd, position);
            NoteAction();
        }
    }

    // ---- Several windows at once, and window sets ------------------

    std::vector<HWND> Switcher::Targets() const
    {
        const HWND selected = SelectedWindow();
        // A click on a card's button means that card, unless it's one of the selected ones.
        if (m_marked.empty() || m_mode == SwitcherMode::Palette || (m_pointerSelection && !m_marked.contains(selected)))
            return selected ? std::vector<HWND>{selected} : std::vector<HWND>{};
        std::vector<HWND> targets;
        for (const auto& entry : m_allEntries)
        {
            if (entry.kind == EntryKind::Window && m_marked.contains(entry.window.hwnd))
                targets.push_back(entry.window.hwnd);
        }
        return targets;
    }

    bool Switcher::ActOnTargets(const std::function<bool(HWND)>& action)
    {
        const auto targets = Targets();
        for (const HWND hwnd : targets)
            action(hwnd);
        if (!targets.empty())
            NoteAction();
        return !targets.empty();
    }

    std::vector<HWND> Switcher::Companions(HWND window) const
    {
        const auto set = m_sets.find(window);
        std::vector<HWND> companions;
        for (const HWND hwnd : m_mruOrder)
        {
            const auto other = m_sets.find(hwnd);
            if (hwnd != window && (m_marked.contains(hwnd) ||
                                   (set != m_sets.end() && other != m_sets.end() && other->second == set->second)))
                companions.push_back(hwnd);
        }
        return companions;
    }

    void Switcher::OnMark()
    {
        const auto* entry = SelectedEntry();
        if (m_state == SwitcherState::Idle || !entry || entry->kind != EntryKind::Window)
            return;
        const HWND hwnd = entry->window.hwnd;
        const bool mark = !m_marked.erase(hwnd);
        if (mark)
            m_marked.insert(hwnd);
        for (auto* list : {&m_allEntries, &m_entries})
        {
            for (auto& item : *list)
            {
                if (item.kind == EntryKind::Window && item.window.hwnd == hwnd)
                    item.marked = mark;
            }
        }
        m_touched = true;
        m_dirty   = true;
        if (m_state == SwitcherState::Opening)
            Show();
    }

    // ---- Sound and peek ------------------------------------------------------------

    void Switcher::ApplySound()
    {
        std::vector<WindowModel::WindowInfo> windows;
        if (!m_audio.empty())
        {
            for (const auto& entry : m_allEntries)
            {
                if (entry.kind == EntryKind::Window)
                    windows.push_back(entry.window);
            }
        }
        for (auto* list : {&m_allEntries, &m_entries})
        {
            for (auto& entry : *list)
                entry.sound = m_audio.empty() || entry.kind != EntryKind::Window
                                  ? Sound::None
                                  : SoundOf(SessionsOf(entry.window, windows, m_audio));
        }
    }

    void Switcher::OnAudioChanged(std::vector<AudioSession> sessions, Clock::time_point now)
    {
        if (m_state == SwitcherState::Idle || m_mode == SwitcherMode::Palette)
            return;
        m_now   = now;
        m_audio = std::move(sessions);
        if (!m_muteWhenRead.empty())
        {
            const auto waiting = std::exchange(m_muteWhenRead, {});
            ToggleMute(waiting);
        }
        if (m_options.soundBadges)
        {
            ApplySound();
            m_dirty = true;
        }
        Publish();
    }

    void Switcher::ToggleMute(const std::vector<HWND>& targets)
    {
        std::vector<WindowModel::WindowInfo> windows;
        for (const auto& entry : m_allEntries)
        {
            if (entry.kind == EntryKind::Window)
                windows.push_back(entry.window);
        }
        std::vector<AudioSession> sessions;
        for (const auto& window : windows)
        {
            if (std::find(targets.begin(), targets.end(), window.hwnd) == targets.end())
                continue;
            const auto own = SessionsOf(window, windows, m_audio);
            sessions.insert(sessions.end(), own.begin(), own.end());
        }
        if (sessions.empty())
            return; // it has no sound to mute
        std::vector<DWORD> processes;
        for (const auto& session : sessions)
            processes.push_back(session.processId);
        // Anything audible is muted first; only when all of it is muted does it come back.
        const bool mute = std::any_of(sessions.begin(), sessions.end(), [](const auto& s) { return !s.muted; });
        m_host.SetMuted(std::move(processes), mute);
    }

    void Switcher::OnToggleMute()
    {
        const auto targets = Targets();
        if (targets.empty())
            return;
        NoteAction();
        if (!m_audio.empty())
        {
            ToggleMute(targets);
            return;
        }
        m_muteWhenRead = targets; // not read yet, or the badges are off
        m_host.ReadAudio();
    }

    void Switcher::OnPeek()
    {
        if (m_state == SwitcherState::Idle || m_mode == SwitcherMode::Palette)
            return;
        m_peek    = !m_peek.value_or(m_options.peek);
        m_touched = true;
        m_dirty   = true;
        if (m_state == SwitcherState::Opening)
            Show();
    }

    void Switcher::OnMarkAll()
    {
        if (m_state == SwitcherState::Idle || m_mode == SwitcherMode::Palette)
            return;
        const auto isWindow = [](const SwitcherEntry& e) { return e.kind == EntryKind::Window; };
        const bool all      = std::all_of(m_entries.begin(), m_entries.end(),
                                          [&](const SwitcherEntry& e) { return !isWindow(e) || e.marked; });
        m_marked.clear();
        for (auto& entry : m_entries)
        {
            entry.marked = isWindow(entry) && !all;
            if (entry.marked)
                m_marked.insert(entry.window.hwnd);
        }
        for (auto& entry : m_allEntries)
            entry.marked = isWindow(entry) && m_marked.contains(entry.window.hwnd);
        m_touched = true;
        m_dirty   = true;
        if (m_state == SwitcherState::Opening)
            Show();
    }

    void Switcher::OnTile()
    {
        const auto targets = Targets();
        if (targets.size() < 2)
            return; // one window has nothing to be beside
        m_host.Actions().Tile(targets);
        NoteAction();
    }

    void Switcher::OnSetToggle()
    {
        const HWND selected = SelectedWindow();
        if (m_state == SwitcherState::Idle || !selected || m_mode == SwitcherMode::Palette)
            return;
        const auto targets = Targets();
        if (targets.size() >= 2)
        {
            ++m_lastSet;
            for (const HWND hwnd : targets)
                m_sets[hwnd] = m_lastSet;
            m_marked.clear();
        }
        else if (const auto set = m_sets.find(selected); set != m_sets.end())
        {
            const int number = set->second;
            std::erase_if(m_sets, [number](const auto& item) { return item.second == number; });
        }
        else
        {
            return;
        }
        // A set needs two windows: one left over from an older set is on its own again.
        std::unordered_map<int, int> sizes;
        for (const auto& [hwnd, number] : m_sets)
            ++sizes[number];
        std::erase_if(m_sets, [&](const auto& item) { return sizes[item.second] < 2; });
        RebuildEntries(true);
    }

    HWND Switcher::PredictedWindow() const
    {
        auto* memory = m_options.predict && m_mode == SwitcherMode::AllWindows ? m_host.Memory() : nullptr;
        if (!memory)
            return nullptr;
        const std::wstring app = memory->PredictNext(m_appKey, m_beforeApp, m_host.WallClock());
        if (app.empty())
            return nullptr;
        for (const HWND hwnd : m_mruOrder)
        {
            for (const auto& entry : m_allEntries)
            {
                if (hwnd != m_previousForeground && entry.window.hwnd == hwnd && entry.kind == EntryKind::Window &&
                    AppKey(entry.window) == app)
                    return hwnd;
            }
        }
        return nullptr; // it isn't open
    }

    // ---- One entry per app, and "Show desktop" -------------------------------------

    void Switcher::CollapseApps()
    {
        if (!m_options.oneEntryPerApp || m_mode != SwitcherMode::AllWindows)
            return;
        std::unordered_map<std::wstring, int> counts;
        for (const auto& entry : m_entries)
        {
            if (entry.kind == EntryKind::Window)
                ++counts[AppKey(entry.window)];
        }
        // An app's entry is its most recently used window, whatever the list is sorted by.
        std::unordered_map<std::wstring, HWND> latest;
        for (const HWND hwnd : m_mruOrder)
        {
            for (const auto& entry : m_entries)
            {
                if (entry.kind == EntryKind::Window && entry.window.hwnd == hwnd)
                    latest.try_emplace(AppKey(entry.window), hwnd);
            }
        }
        std::vector<SwitcherEntry> apps;
        for (auto& entry : m_entries)
        {
            const std::wstring app = AppKey(entry.window);
            const int count        = counts[app];
            if (entry.kind != EntryKind::Window && entry.kind != EntryKind::Tab)
            {
                apps.push_back(std::move(entry));
            }
            else if (count < 2 || app == m_expandedApp)
            {
                apps.push_back(std::move(entry));
            }
            else if (entry.window.hwnd == latest[app])
            {
                if (entry.kind == EntryKind::Window)
                    entry.windowCount = count;
                apps.push_back(std::move(entry));
            }
        }
        m_entries = std::move(apps);
    }

    void Switcher::ExpandApp(std::wstring app)
    {
        if (m_expandedApp == app)
            return;
        const std::wstring before = m_expandedApp;
        m_expandedApp             = std::move(app);
        RebuildEntries(true);
        if (!m_expandedApp.empty())
            return;
        for (std::size_t i = 0; i < m_entries.size(); ++i)
        {
            if (m_entries[i].kind == EntryKind::Window && AppKey(m_entries[i].window) == before)
                m_selected = static_cast<int>(i); // back on the app when another of its windows was selected
        }
    }

    void Switcher::AddDesktopEntry()
    {
        if (!m_options.desktopEntry || m_mode != SwitcherMode::AllWindows || m_preset || m_allEntries.empty())
            return;
        using Common::Localization::Tr;
        PaletteItem item;
        item.command = std::string(CommandIds::ShowDesktop);
        SwitcherEntry entry;
        entry.kind         = EntryKind::Command;
        entry.window.title = Tr("command.desktop.show.name", L"Show desktop");
        entry.displayName  = Tr("entry.desktop", L"Desktop");
        entry.palette      = std::make_shared<const PaletteItem>(std::move(item));
        if (!m_entries.empty())
        {
            entry.group      = m_entries.back().group; // a section title of its own would say the same
            entry.groupLabel = m_entries.back().groupLabel;
        }
        m_entries.push_back(std::move(entry));
    }

    void Switcher::MoveSelectedToMonitor(int number)
    {
        if (m_state == SwitcherState::Idle)
            return;
        ActOnTargets(
            [this, number](HWND hwnd)
            {
                m_host.Actions().MoveToMonitorNumber(hwnd, number);
                NoteMonitorMove(hwnd);
                return true;
            });
    }

    void Switcher::MoveEntryToMonitor(int entry, int number, Clock::time_point now)
    {
        m_now       = now;
        m_lastInput = now;
        if (m_state == SwitcherState::Idle || entry < 0 || static_cast<std::size_t>(entry) >= m_entries.size())
            return;
        MoveTo(entry);
        MoveSelectedToMonitor(number);
        Publish();
    }

    void Switcher::NoteMonitorMove(HWND hwnd)
    {
        const HMONITOR monitor = m_host.WindowMonitor(hwnd);
        if (!monitor)
            return;
        for (auto* list : {&m_allEntries, &m_entries})
        {
            for (auto& entry : *list)
            {
                if (entry.window.hwnd == hwnd)
                    entry.window.monitor = monitor;
            }
        }
        m_geometryStale = true;
        m_dirty         = true;
    }

    void Switcher::OnToggleTopmost()
    {
        const HWND hwnd = SelectedWindow();
        if (!hwnd || !m_host.Actions().ToggleTopmost(hwnd))
            return;
        // The badge changes now; the tracker only re-reads styles when the switcher next opens.
        for (auto* list : {&m_allEntries, &m_entries})
        {
            for (auto& entry : *list)
            {
                if (entry.window.hwnd == hwnd)
                    entry.window.topmost = !entry.window.topmost;
            }
        }
        if (m_paletteTarget && m_paletteTarget->hwnd == hwnd)
            m_paletteTarget->topmost = !m_paletteTarget->topmost;
        m_dirty = true;
        NoteAction();
    }

    void Switcher::OnCopyTitle()
    {
        const auto* entry = SelectedEntry();
        if (!entry)
            return;
        // A tab's own title for a tab; the window's for anything else with a window.
        const auto* target       = SelectedTarget();
        const std::wstring title = entry->kind == EntryKind::Tab || entry->kind == EntryKind::Closed
                                       ? entry->window.title
                                   : target ? target->title
                                            : std::wstring();
        if (!title.empty())
        {
            m_host.Actions().CopyToClipboard(title);
            NoteAction();
        }
    }

    void Switcher::OnMinimizeOthers()
    {
        const HWND keep = SelectedWindow();
        if (!keep)
            return;
        for (const auto& window : m_host.CurrentWindows())
        {
            if (window.hwnd != keep && window.hwnd != m_host.OverlayWindow() &&
                window.state != WindowModel::WindowState::Minimized)
                m_host.Actions().Minimize(window.hwnd);
        }
        NoteAction();
    }

    void Switcher::OnNewWindow()
    {
        const auto* target = SelectedTarget();
        if (!target)
            return;
        const std::wstring app = AppKey(*target);
        if (app.empty())
            return;
        m_host.Launch(app);
        NoteAction();
        Close(); // the new window comes up in front; the switcher's job is done
    }

    void Switcher::OnOpenLocation()
    {
        const auto* target = SelectedTarget();
        if (!target || target->exePath.empty())
            return;
        m_host.Actions().ShowInExplorer(target->exePath);
        NoteAction();
        Close();
    }

    void Switcher::OnCloseOthers()
    {
        const auto* target = SelectedTarget();
        if (!target || !target->hwnd)
            return;
        const std::wstring app = AppKey(*target);
        const HWND keep        = target->hwnd;
        for (const auto& window : m_host.CurrentWindows())
        {
            if (window.hwnd != keep && AppKey(window) == app)
                m_host.Actions().Close(window.hwnd);
        }
        NoteAction();
    }

    void Switcher::OnCheatSheet()
    {
        if (m_state != SwitcherState::Idle)
        {
            m_showCheatSheet = !m_showCheatSheet;
            m_dirty          = true;
        }
    }

    void Switcher::OnDeleteChar()
    {
        if (m_search.empty())
        {
            if (m_paletteFromSwitcher)
            {
                LeavePalette(); // deleting the ">" goes back to the windows
            }
            return;
        }
        std::wstring text = m_search;
        text.pop_back();
        if (!text.empty() && IS_HIGH_SURROGATE(text.back()))
        {
            text.pop_back(); // don't leave half a character behind
        }
        SetSearch(std::move(text));
    }

    void Switcher::OnDeleteWord()
    {
        std::wstring text = m_search;
        while (!text.empty() && text.back() == L' ')
            text.pop_back();
        while (!text.empty() && text.back() != L' ')
            text.pop_back();
        SetSearch(std::move(text));
    }

    void Switcher::OnClearSearch()
    {
        SetSearch({});
    }

    // Text input mode: the overlay takes the keyboard focus and a real text box receives the
    // typing, so IMEs work. The hook stops swallowing keys; the overlay sends the switcher's
    // shortcuts back as commands.
    void Switcher::OnSearchFocus()
    {
        if (m_state == SwitcherState::Idle || m_textInput)
        {
            return;
        }
        if (m_state == SwitcherState::Opening)
        {
            Show();
        }
        m_textInput = true;
        m_sticky    = true;
        m_anchorMissingSince.reset();
        m_geometryStale = true; // the search bar appears
        m_dirty         = true;
        m_host.SetInputOpen(false);
        Publish();
        if (HWND overlay = m_host.OverlayWindow())
        {
            m_host.Activate(overlay);
        }
        NoteAction();
    }

    void Switcher::OnToggleHints()
    {
        if (m_state == SwitcherState::Idle || m_options.hintMode == SwitcherOptions::HintMode::Off ||
            m_mode == SwitcherMode::Palette)
        {
            return;
        }
        m_hintsShown = !m_hintsShown;
        m_hintTyped.clear();
        if (m_state == SwitcherState::Opening)
        {
            Show();
        }
        m_dirty = true;
    }

    // A letter typed while hints are shown: switch once it completes a label; start over if no
    // label begins that way.
    bool Switcher::TypeHint(const std::wstring& text)
    {
        m_hintTyped += text;
        m_dirty = true;
        if (const auto window = m_hints.Find(m_hintTyped))
        {
            m_hintTyped.clear();
            for (std::size_t i = 0; i < m_entries.size(); ++i)
            {
                if (m_entries[i].window.hwnd == *window)
                {
                    m_selected = static_cast<int>(i);
                    ActivateSelection();
                    return true;
                }
            }
            return false; // its window is filtered out by the search
        }
        if (!m_hints.IsPrefix(m_hintTyped))
        {
            m_hintTyped.clear();
        }
        if (m_state == SwitcherState::Opening)
        {
            Show();
        }
        return false;
    }

    void Switcher::InvalidateGeometry()
    {
        m_geometryStale = true;
        m_dirty         = true;
        Publish();
    }

    // Sections for layouts that group windows. Search results stay one
    // ranked list. Sections keep the order their first window has in the list (so the current
    // app, monitor or desktop comes first), and windows keep their order within them.
    void Switcher::Group()
    {
        const auto groupBy = m_layout ? m_layout->groupBy : Customization::GroupBy::None;
        if (groupBy == Customization::GroupBy::None)
        {
            return;
        }
        std::vector<std::wstring> keys;
        std::vector<std::wstring> labels;
        std::vector<int> groupOf(m_entries.size());
        for (std::size_t i = 0; i < m_entries.size(); ++i)
        {
            const auto& window = m_entries[i].window;
            std::wstring key;
            std::wstring label;
            switch (groupBy)
            {
            case Customization::GroupBy::App:
                if (!m_entries[i].ruleGroup.empty())
                {
                    key   = L"rule:" + m_entries[i].ruleGroup; // a rule merges apps into one group
                    label = m_entries[i].ruleGroup;
                }
                else
                {
                    key   = AppKey(window);
                    label = EntryAppName(m_entries[i]);
                }
                break;
            case Customization::GroupBy::Monitor:
                key = std::to_wstring(window.monitorNumber);
                label =
                    window.monitorNumber > 0
                        ? Common::Localization::Format(Common::Localization::Tr("chip.monitor", L"Monitor {0}"), {key})
                        : std::wstring();
                break;
            case Customization::GroupBy::Desktop:
                key   = std::to_wstring(window.desktopNumber);
                label = window.desktopName;
                break;
            case Customization::GroupBy::None: break;
            }
            const auto found = std::find(keys.begin(), keys.end(), key);
            if (found == keys.end())
            {
                keys.push_back(key);
                labels.push_back(label);
            }
            groupOf[i] = static_cast<int>(std::distance(keys.begin(), std::find(keys.begin(), keys.end(), key)));
        }
        std::vector<std::size_t> order(m_entries.size());
        for (std::size_t i = 0; i < order.size(); ++i)
            order[i] = i;
        std::stable_sort(order.begin(), order.end(),
                         [&](std::size_t a, std::size_t b) { return groupOf[a] < groupOf[b]; });
        std::vector<SwitcherEntry> grouped;
        grouped.reserve(m_entries.size());
        for (const std::size_t i : order)
        {
            SwitcherEntry entry = std::move(m_entries[i]);
            entry.group         = groupOf[i];
            entry.groupLabel    = labels[static_cast<std::size_t>(groupOf[i])];
            grouped.push_back(std::move(entry));
        }
        m_entries = std::move(grouped);
    }

    void Switcher::OnMonitorOnly()
    {
        if (m_state == SwitcherState::Idle || !m_monitor || m_mode == SwitcherMode::Palette)
        {
            return;
        }
        m_monitorOnly = !m_monitorOnly;
        RebuildEntries(true);
        if (m_state == SwitcherState::Opening)
        {
            Show();
        }
    }

    void Switcher::OnAutoArrange()
    {
        m_host.ResetCanvas();
        m_geometryStale = true;
        m_dirty         = true;
    }

    // ---- Filters and sorting -----------------------------------------

    void Switcher::OnSortCycle()
    {
        if (m_state == SwitcherState::Idle || m_mode == SwitcherMode::Palette)
            return;
        constexpr SortMode order[] = {SortMode::Recent, SortMode::App, SortMode::Monitor, SortMode::Desktop,
                                      SortMode::Title};
        const auto at              = std::find(std::begin(order), std::end(order), m_sort);
        m_sort                     = at + 1 == std::end(order) ? order[0] : *(at + 1);
        m_touched                  = true;
        RebuildEntries(true);
        if (m_state == SwitcherState::Opening)
            Show();
    }

    // The filter commands type (or remove) the filter in the search, so it shows as a chip and
    // the user can edit it like anything they typed.
    void Switcher::ToggleFilter(Search::FilterKind kind, const std::wstring& value)
    {
        if (m_state == SwitcherState::Idle || m_mode == SwitcherMode::Palette)
            return;
        const auto query = Search::ParseQuery(m_search);
        const auto* has  = query.Find(kind);
        const auto token = Search::FilterToken(kind, value);
        // The same filter again takes it away; a different value replaces it.
        const bool same = has && (kind == FilterKind::Tabs || kind == FilterKind::Closed ||
                                  Search::FoldText(has->value, true) == Search::FoldText(value, true));
        SetSearch(Search::SetFilter(m_search, kind, same ? std::wstring() : token));
        if (m_state == SwitcherState::Opening)
            Show();
    }

    void Switcher::OnFilterApp()
    {
        const auto* target = SelectedTarget();
        if (!target)
            return;
        std::wstring name = target->processName;
        if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0)
            name.resize(name.size() - 4);
        if (const auto* entry = SelectedEntry(); entry && !entry->displayName.empty())
            name = entry->displayName; // a rule's name is what the card shows
        if (name.empty())
            name = AppDisplayName(*target);
        ToggleFilter(FilterKind::App, name);
    }

    void Switcher::OnFilterDesktop()
    {
        // The desktop the user is on: the one of the window that was in front.
        for (const auto& entry : m_allEntries)
        {
            if (entry.window.hwnd == m_previousForeground && entry.window.desktopNumber > 0)
            {
                ToggleFilter(FilterKind::Desktop, std::to_wstring(entry.window.desktopNumber));
                return;
            }
        }
    }

    void Switcher::OnFilterTabs()
    {
        ToggleFilter(FilterKind::Tabs, {});
    }

    void Switcher::OnFilterClosed()
    {
        ToggleFilter(FilterKind::Closed, {});
    }

    // history.show: the switcher with only the closed windows, waiting for a choice.
    void Switcher::OnHistoryShow()
    {
        if (m_state == SwitcherState::Idle)
            Open(SwitcherMode::AllWindows, false, true, m_eventAnchor, true);
        if (m_state == SwitcherState::Idle || Search::ParseQuery(m_search).Has(FilterKind::Closed))
            return;
        ToggleFilter(FilterKind::Closed, {});
    }

    // Hold the fast search key, type a letter or two, let go. Run any other way (the palette, a
    // shortcut, the command line) it opens the switcher ready for typing.
    void Switcher::OnFastSearch()
    {
        if (m_state != SwitcherState::Idle)
            return;
        const InputEvent* key = m_fastKey;
        Open(SwitcherMode::AllWindows, false, key == nullptr, m_eventAnchor);
        if (m_state == SwitcherState::Idle || !key)
            return;
        m_fastSearch = true;
        if (const std::wstring text = m_host.KeyText(*key); !text.empty())
            SetSearch(text);
    }

    void Switcher::OnFilterClear()
    {
        if (m_state == SwitcherState::Idle || m_mode == SwitcherMode::Palette)
            return;
        SetSearch(Search::ParseQuery(m_search).text);
    }

    // Learned shortcuts and frequency: what the user picked, for next time.
    void Switcher::Learn(const SwitcherEntry& entry)
    {
        auto* memory = m_host.Memory();
        if (!memory || !entry.IsWindowLike())
            return;
        const std::wstring app = AppKey(entry.window);
        memory->NoteActivation(app, m_host.WallClock());
        if (m_options.predict && m_mode == SwitcherMode::AllWindows)
            memory->NoteSwitch(m_appKey, m_beforeApp, app, m_host.WallClock());
        if (m_options.search.learn && m_mode != SwitcherMode::Palette)
        {
            const auto query = Search::ParseQuery(m_search);
            if (!query.text.empty())
                memory->RememberChoice(query.text, app, entry.window.title);
        }
        m_host.MemoryChanged();
    }

    // ---- Command palette ---------------------------------------------------------------------

    void Switcher::EnterPalette(std::optional<WindowModel::WindowInfo> target)
    {
        m_modeBeforePalette   = m_mode;
        m_mode                = SwitcherMode::Palette;
        m_paletteFromSwitcher = true;
        m_paletteTarget       = std::move(target);
        if (m_paletteLayout)
        {
            m_layout = m_paletteLayout;
        }
        m_hintsShown = false;
        m_hintTyped.clear();
        m_showCheatSheet = false;
        m_confirmTerminate.reset();
        if (!m_sticky)
        {
            // Releasing Alt mustn't run whatever is selected: the palette waits for Enter.
            m_sticky = true;
            m_anchorMissingSince.reset();
            m_host.MakeInputSticky();
        }
        m_search.clear();
        BuildEntries({});
        m_selected      = m_entries.empty() ? -1 : 0;
        m_geometryStale = true;
        m_dirty         = true;
        if (m_state == SwitcherState::Opening)
        {
            Show();
        }
    }

    void Switcher::LeavePalette()
    {
        const HWND target     = m_paletteTarget ? m_paletteTarget->hwnd : nullptr;
        m_mode                = m_modeBeforePalette;
        m_paletteFromSwitcher = false;
        m_paletteTarget.reset();
        m_layout = PickLayout();
        m_search.clear();
        BuildEntries(m_host.CurrentWindows());
        m_selected = m_entries.empty() ? -1 : 0;
        for (std::size_t i = 0; target && i < m_entries.size(); ++i)
        {
            if (m_entries[i].window.hwnd == target)
                m_selected = static_cast<int>(i);
        }
        m_geometryStale = true;
        m_dirty         = true;
    }

    void Switcher::RunPaletteItem()
    {
        if (m_selected < 0 || static_cast<std::size_t>(m_selected) >= m_entries.size() ||
            !m_entries[static_cast<std::size_t>(m_selected)].palette)
        {
            return; // nothing matches the search: Enter does nothing
        }
        const auto item = m_entries[static_cast<std::size_t>(m_selected)].palette;
        switch (item->kind)
        {
        case PaletteKind::Command:
        {
            const auto command = m_registry.Find(item->command);
            if (!command)
            {
                Close();
                break;
            }
            if (!item->window)
            {
                Close(); // not about a window (e.g. pause): close first, then run it
                Publish();
                m_registry.Execute({*command});
                break;
            }
            m_registry.Execute({*command}); // acts on SelectedWindow(), the palette's target
            if (m_state != SwitcherState::Idle && !m_confirmTerminate)
            {
                Close();
            }
            break;
        }
        case PaletteKind::Launch:
            Close();
            Publish();
            m_host.Launch(item->app);
            break;
        case PaletteKind::Desktop:
        {
            const int from = m_currentDesktop;
            Close();
            Publish();
            m_host.GoToDesktop(from, item->desktop);
            break;
        }
        }
        NoteAction();
    }

    // Icons only for the items near the top: the app list can be long, and every icon takes a
    // few milliseconds to load.
    void Switcher::RequestPaletteIcons()
    {
        constexpr std::size_t kIcons = 40;
        for (std::size_t i = 0; i < std::min(kIcons, m_entries.size()); ++i)
        {
            auto& entry = m_entries[i];
            if (entry.icon || !entry.palette || entry.window.IconKey().empty())
                continue;
            if (auto icon = m_host.Icon(entry.window))
            {
                for (auto* list : {&m_allEntries, &m_extraEntries, &m_closedEntries})
                {
                    for (auto& all : *list)
                    {
                        if (all.palette == entry.palette)
                            all.icon = icon;
                    }
                }
                entry.icon = std::move(icon);
                m_dirty    = true;
            }
        }
    }

    void Switcher::Publish()
    {
        if (!m_dirty)
        {
            return;
        }
        m_dirty                    = false;
        auto snapshot              = std::make_shared<StateSnapshot>();
        snapshot->version          = ++m_version;
        snapshot->state            = m_state;
        snapshot->mode             = m_mode;
        snapshot->sticky           = m_sticky;
        snapshot->openedAt         = m_openedAt;
        snapshot->visibleSince     = m_visibleSince;
        snapshot->entries          = m_entries;
        snapshot->totalEntries     = static_cast<int>(m_allEntries.size());
        snapshot->selected         = m_selected;
        snapshot->pointerSelection = m_pointerSelection;
        snapshot->showCheatSheet   = m_showCheatSheet;
        snapshot->peek = m_state == SwitcherState::Visible && m_mode != SwitcherMode::Palette && !m_showCheatSheet &&
                         m_peek.value_or(m_options.peek);
        snapshot->peekDelay = m_peek ? std::chrono::milliseconds{0} : m_options.peekDelay;
        snapshot->search    = m_search;
        snapshot->chips     = m_chips;
        snapshot->sort      = m_sort;
        if (m_state != SwitcherState::Idle && m_mode != SwitcherMode::Palette)
        {
            if (m_monitorOnly)
                snapshot->chips.push_back({Common::Localization::Tr("overlay.thisMonitorOnly", L"This monitor only"),
                                           {},
                                           std::string(CommandIds::MonitorOnly)});
            if (m_sort != SortMode::Recent)
                snapshot->chips.push_back({SortLabel(m_sort), {}, std::string(CommandIds::SortCycle)});
        }
        snapshot->textInput                 = m_textInput;
        snapshot->hintsShown                = m_hintsShown;
        snapshot->monitorOnly               = m_monitorOnly;
        snapshot->hintTyped                 = m_hintTyped;
        snapshot->confirmTerminateProcessId = m_confirmTerminate;
        snapshot->confirmTerminateName      = m_confirmTerminate ? m_confirmTerminateName : std::wstring();
        snapshot->keymap                    = m_keymap;
        snapshot->layout                    = m_layout;
        snapshot->theme                     = m_preset && m_preset->theme ? m_preset->theme : m_theme;
        snapshot->geometry                  = Geometry() ? m_geometry : nullptr;
        m_snapshot                          = std::move(snapshot);
        m_host.Publish(m_snapshot);
    }
}
