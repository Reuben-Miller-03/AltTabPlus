#include "EngineCore.h"

#include <future>
#include <map>
#include <set>

#include "Activator.h"
#include "AppConfig.h"
#include "AppShortcuts.h"
#include "MediaProbe.h"
#include "AltTabPlus.Common/Elevation.h"
#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/Timing.h"
#include "AltTabPlus.Common/StringConvert.h"
#include <shellapi.h>

#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Customization/Profiles.h"
#include "AltTabPlus.Input/KeyText.h"
#include "Appearance.h"
#include "AltTabPlus.WindowModel/Desktops.h"
#include "CanvasStore.h"
#include "History.h"
#include "OverlayModel.h"
#include "AltTabPlus.Common/Tracing.h"
#include "AltTabPlus.Common/CrashHandler.h"
#include "AltTabPlus.Integrations/BrowserHost.h"
#include "AltTabPlus.Integrations/ExtensionBridge.h"
#include "AltTabPlus.Integrations/TabService.h"
#include "AltTabPlus.Integrations/TabStore.h"
#include "AltTabPlus.Integrations/UiaTabSource.h"
#include "AltTabPlus.WindowModel/WinEventSource.h"
#include "AltTabPlus.WindowModel/Win32WindowSystem.h"
#include "AltTabPlus.WindowModel/WindowTracker.h"
#include "StartApps.h"
#include "SystemRegistry.h"
#include "WindowActions.h"

namespace AltTabPlus::Engine
{
    using namespace std::chrono_literals;

    namespace
    {
        // The command palette's list: its cards show what to do and what it's about, with a search
        // box that's always there. Previews, hints and close buttons make no sense for commands.
        std::shared_ptr<const Customization::LayoutDefinition> PaletteLayout(Customization::LayoutDefinition layout)
        {
            using Customization::CardElement;
            std::erase_if(layout.card.elements,
                          [](CardElement element)
                          {
                              return element != CardElement::Icon && element != CardElement::Title &&
                                     element != CardElement::AppName;
                          });
            if (layout.card.elements.empty())
                layout.card.elements = {CardElement::Icon, CardElement::Title, CardElement::AppName};
            layout.search.mode = Customization::SearchMode::Always;
            layout.search.placeholder =
                Common::ToUtf8(Common::Localization::Tr("palette.placeholder", L"Type a command, an app or a desktop"));
            layout.previews.quality = Customization::PreviewQuality::Icon;
            layout.previews.maxLive = 0;
            layout.groupBy          = Customization::GroupBy::None;
            layout.behaviour.sticky = true;
            return std::make_shared<const Customization::LayoutDefinition>(std::move(layout));
        }

        bool Down(int vk) noexcept
        {
            return (GetAsyncKeyState(vk) & 0x8000) != 0;
        }
    }

    // ---- The switcher's view of the real world ------------------------------------------------

    class EngineCore::Host final : public ISwitcherHost
    {
    public:
        Host(EngineCore& engine, WindowModel::WindowTracker& tracker)
            : m_engine(engine), m_tracker(tracker),
              m_canvas(engine.m_options.customizationFolder.empty()
                           ? CanvasStore()
                           : CanvasStore(engine.m_options.customizationFolder / L"canvas.json"))
        {
            m_apps.Refresh(); // so the command palette has its apps the first time it opens
        }

        CanvasStore& Canvas() noexcept { return m_canvas; }
        void ResetCanvas() override { m_canvas.Clear(); }

        // The tracked windows, with their monitor and virtual desktop filled in.
        std::vector<WindowModel::WindowInfo> CurrentWindows() override
        {
            auto windows        = m_tracker.Snapshot();
            const auto monitors = WindowModel::EnumerateMonitors();
            const auto desktops = m_desktops.Desktops();
            const auto current  = m_desktops.Current();
            RefreshMonitorNames(monitors);
            for (auto& window : windows)
            {
                for (const auto& monitor : monitors)
                {
                    if (monitor.handle == window.monitor)
                        window.monitorNumber = monitor.number;
                }
                if (const auto name = m_monitorNames.find(window.monitor); name != m_monitorNames.end())
                    window.monitorName = name->second;
                if (const auto id = m_desktops.DesktopOf(window.hwnd))
                {
                    for (const auto& desktop : desktops)
                    {
                        if (desktop.id == *id)
                        {
                            window.desktopNumber = desktop.number;
                            window.desktopName   = desktop.name;
                        }
                    }
                    window.onOtherDesktop = current && *current != *id;
                }
            }
            return windows;
        }

        std::shared_ptr<const Customization::LayoutDefinition> MonitorLayout(HMONITOR monitor) override
        {
            if (m_engine.m_monitorLayouts.empty())
                return nullptr;
            const auto names = WindowModel::MonitorNames(monitor);
            for (const auto& [pattern, layout] : m_engine.m_monitorLayouts)
            {
                for (const auto& name : names)
                {
                    if (Customization::WildcardMatch(pattern, name))
                        return layout;
                }
            }
            return nullptr;
        }

        bool IsPortrait(HMONITOR monitor) override
        {
            MONITORINFO info{sizeof(info)};
            return GetMonitorInfoW(monitor, &info) &&
                   info.rcMonitor.bottom - info.rcMonitor.top > info.rcMonitor.right - info.rcMonitor.left;
        }

        HMONITOR WindowMonitor(HWND hwnd) override { return MonitorFromWindow(hwnd, MONITOR_DEFAULTTONULL); }

        HMONITOR SwitcherMonitor() override
        {
            return ChooseMonitor(m_engine.m_layout ? m_engine.m_layout->placement.monitor
                                                   : Customization::MonitorRule::Foreground);
        }

        void SetInputOpen(bool open) override
        {
            m_engine.m_input.SetSwitcherOpen(open);
            if (!open)
                m_iconQueue.RetryFailed(); // an app may have an icon by the next opening
        }
        void MakeInputSticky() override { m_engine.m_input.MakeSwitcherSticky(); }
        const Search::ScreenText* TextOf(HWND window) override;

        std::vector<LaunchableApp> PaletteApps() override { return m_apps.Get(); }

        std::vector<PaletteAction> PaletteActions() override
        {
            std::vector<PaletteAction> actions;
            for (const auto& [id, action] : m_engine.m_pluginActions)
                actions.push_back(action);
            return actions;
        }

        std::vector<WindowModel::DesktopInfo> PaletteDesktops(int& current) override
        {
            current              = 0;
            auto desktops        = m_desktops.Desktops();
            const auto currentId = m_desktops.Current();
            for (const auto& desktop : desktops)
            {
                if (currentId && desktop.id == *currentId)
                    current = desktop.number;
            }
            return desktops;
        }

        void Launch(const std::wstring& appKey) override { LaunchApp(appKey); }

        // Windows has no documented way to switch desktops, so this presses its own shortcut
        // (Ctrl+Win+Left/Right) once per step. Our hook ignores injected keys.
        void GoToDesktop(int from, int to) override
        {
            if (from <= 0 || to <= 0 || from == to)
            {
                return;
            }
            const WORD arrow = to > from ? VK_RIGHT : VK_LEFT;
            const int steps  = std::abs(to - from);
            std::vector<INPUT> inputs;
            const auto key = [&inputs](WORD vk, bool up)
            {
                INPUT input{};
                input.type       = INPUT_KEYBOARD;
                input.ki.wVk     = vk;
                input.ki.dwFlags = (up ? KEYEVENTF_KEYUP : 0) |
                                   (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_LWIN ? KEYEVENTF_EXTENDEDKEY : 0);
                inputs.push_back(input);
            };
            key(VK_LCONTROL, false);
            key(VK_LWIN, false);
            for (int i = 0; i < steps; ++i)
            {
                key(arrow, false);
                key(arrow, true);
            }
            key(VK_LWIN, true);
            key(VK_LCONTROL, true);
            if (SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT)) != inputs.size())
            {
                ATP_LOG_WARN("Couldn't switch to desktop {} (error {})", to, GetLastError());
            }
        }

        // Read on the engine thread (not in the hook), where the async key state is accurate.
        bool AnchorHeld(const Input::ModifierSpec& anchor) override
        {
            using Input::Side;
            return (anchor.ctrl != Side::None && (Down(VK_LCONTROL) || Down(VK_RCONTROL))) ||
                   (anchor.alt != Side::None && (Down(VK_LMENU) || Down(VK_RMENU))) ||
                   (anchor.shift != Side::None && (Down(VK_LSHIFT) || Down(VK_RSHIFT))) ||
                   (anchor.win != Side::None && (Down(VK_LWIN) || Down(VK_RWIN)));
        }

        void Activate(HWND hwnd) override
        {
            Common::Tracing::ScopedDuration trace("Engine.Activate");
            WindowModel::Win32WindowSystem system;
            const HWND target = WindowModel::ActivationTarget(system, hwnd);
            // Quick-switch activation < 30 ms; logs a warning when slower.
            Common::ScopedTimer timer("Activate", std::chrono::milliseconds(30));
            const auto result = AltTabPlus::Engine::Activate(m_activationApi, target);
            if (!Succeeded(result))
            {
                ATP_LOG_WARN("Switching to window failed: {}", ToString(result));
            }
        }

        IWindowActions& Actions() override { return m_actions; }
        HWND OverlayWindow() override { return m_engine.m_overlay.load(); }
        bool FullscreenAppInFront() override
        {
            QUERY_USER_NOTIFICATION_STATE state{};
            return SUCCEEDED(SHQueryUserNotificationState(&state)) &&
                   (state == QUNS_RUNNING_D3D_FULL_SCREEN || state == QUNS_BUSY);
        }
        bool WindowExists(HWND hwnd) override { return IsWindow(hwnd) != FALSE; }
        void ScheduleTick(std::chrono::milliseconds delay) override { m_engine.ScheduleTick(delay); }
        void Publish(SnapshotPtr snapshot) override { m_engine.PublishSnapshot(snapshot); }

        std::wstring KeyText(const Input::InputEvent& event) override
        {
            return m_keyText.Translate(event.textVk ? event.textVk : event.vk, event.modifiers,
                                       Input::KeyboardLayoutOf(GetForegroundWindow()));
        }

        // Icons load on the engine thread after the current work, a few at a time, so opening
        // the switcher never waits for them.
        std::shared_ptr<const WindowModel::AppIcon> Icon(const WindowModel::WindowInfo& window) override
        {
            const std::wstring& key = window.IconKey();
            if (auto icon = m_icons.Get(key))
            {
                return icon;
            }
            if (m_iconQueue.Add(window) && !m_loadScheduled)
            {
                PostLoad();
            }
            return nullptr;
        }

        void LoadPending();

        SearchMemory* Memory() override;
        void MemoryChanged() override;
        std::vector<SwitcherEntry> ClosedEntries() override;

        const Integrations::TabStore* Tabs() override;
        void RefreshTabs(const std::vector<WindowModel::WindowInfo>& windows) override;
        void ReadAudio() override
        {
            if (AudioService* audio = m_engine.Audio())
                audio->Read();
        }
        void SetMuted(std::vector<DWORD> processes, bool muted) override
        {
            if (AudioService* audio = m_engine.Audio())
                audio->SetMuted(std::move(processes), muted);
        }
        void ActivateTab(const WindowModel::WindowInfo& window, const std::wstring& tabId) override;
        void CloseTab(const WindowModel::WindowInfo& window, const std::wstring& tabId) override;

        std::shared_ptr<const Customization::LayoutGeometry> ComputeGeometry(
            const Customization::LayoutDefinition& layout, const std::vector<SwitcherEntry>& entries, int selected,
            bool searchVisible) override
        {
            const auto theme  = m_engine.m_theme; // kept alive while the geometry is computed
            const bool canvas = layout.arrangement == Customization::Arrangement::Canvas;
            if (layout.placement.monitor == Customization::MonitorRule::Each)
            {
                POINT cursor{};
                GetCursorPos(&cursor);
                auto panels = PlanMonitorPanels(entries, selected, WindowModel::EnumerateMonitors(),
                                                ChooseMonitor(layout.placement.monitor), cursor, searchVisible);
                for (auto& panel : panels)
                {
                    panel.input.typography = theme ? &theme->typography : nullptr;
                    for (std::size_t i = 0; canvas && i < panel.entries.size(); ++i)
                    {
                        panel.input.items[i].canvasPosition =
                            m_canvas.Get(AppKey(entries[static_cast<std::size_t>(panel.entries[i])].window));
                    }
                }
                return std::make_shared<const Customization::LayoutGeometry>(
                    Customization::ComputePanels(layout, panels, entries.size()));
            }
            auto input       = MeasureGeometryInput(entries, selected, searchVisible, layout.placement.monitor);
            input.typography = theme ? &theme->typography : nullptr;
            if (canvas)
            {
                for (std::size_t i = 0; i < entries.size(); ++i)
                {
                    input.items[i].canvasPosition = m_canvas.Get(AppKey(entries[i].window));
                }
            }
            return std::make_shared<const Customization::LayoutGeometry>(Customization::ComputeLayout(layout, input));
        }

    private:
        static constexpr int kIconSize = 64; // pixels; big enough for 48 DIP icons at 125%

        void PostLoad();

        EngineCore& m_engine;
        WindowModel::WindowTracker& m_tracker;
        Win32ActivationApi m_activationApi;
        Win32WindowActions m_actions;
        WindowModel::IconCache m_icons;
        // Model names by monitor. Asking the display configuration takes a while, so it's asked
        // again only when the set of monitors changes.
        void RefreshMonitorNames(const std::vector<WindowModel::MonitorInfo>& monitors)
        {
            bool same = monitors.size() == m_monitorNames.size();
            for (const auto& monitor : monitors)
                same = same && m_monitorNames.count(monitor.handle);
            if (same)
                return;
            m_monitorNames.clear();
            for (const auto& monitor : monitors)
            {
                std::wstring name;
                for (const auto& candidate : WindowModel::MonitorNames(monitor.handle))
                {
                    if (!candidate.starts_with(L"\\\\?\\")) // device paths aren't names
                    {
                        name = candidate;
                        break;
                    }
                }
                m_monitorNames[monitor.handle] = name;
            }
        }

        CanvasStore m_canvas;
        std::map<HMONITOR, std::wstring> m_monitorNames;
        WindowModel::Win32VirtualDesktops m_desktops;
        Input::KeyText m_keyText;
        WindowModel::IconQueue m_iconQueue;
        StartAppsCache m_apps;
        bool m_loadScheduled = false;
    };

    // ---- Engine-thread state and systems ------------------------------------------------------

    struct EngineCore::State
    {
        WindowModel::Win32WindowSystem windowSystem;
        std::unique_ptr<WindowModel::WindowTracker> tracker;
        WindowModel::WinEventSource windowEvents;
        std::unique_ptr<Host> host;
        std::unique_ptr<Switcher> switcher;
        // Tabs: the Integrations thread while tabs are on, and what it found.
        std::unique_ptr<Integrations::TabService> tabs;
        std::vector<std::string> tabSources; // what `tabs` was started with
        // The browser extension provider: the pipe its hosts connect to, while "extension" is on.
        std::shared_ptr<Integrations::ExtensionBridge> extension;
        int extensionCleanup = -1; // Crash::AddEmergencyCleanup id (resets the "ready" event)
        Integrations::TabStore tabStore;
        HWND lastForeground = nullptr;
        std::unordered_map<HWND, Search::ScreenText> screenText; // search.fields.screenText
        std::unique_ptr<AudioService> audio;                     // started the first time the sound is asked for
        // What the search learned (search-history.json), saved shortly after it changes.
        SearchMemory searchMemory;
        bool memorySavePending = false;
        // Recently closed windows; in history.json too when persisted.
        ClosedHistory history;
        SystemRegistry systems;
        std::vector<std::unique_ptr<ISystem>> nodes;
    };

    const Search::ScreenText* EngineCore::Host::TextOf(HWND window)
    {
        const auto& texts = m_engine.m_state->screenText;
        const auto found  = texts.find(window);
        return found == texts.end() ? nullptr : &found->second;
    }

    void EngineCore::Host::LoadPending()
    {
        m_loadScheduled = false;
        // While nobody's waiting, one at a time: a key press never has to wait for more.
        const auto latest = m_engine.Latest();
        const int batch   = latest && latest->state != SwitcherState::Idle ? 4 : 1;
        for (int i = 0; i < batch; ++i)
        {
            const auto window = m_iconQueue.Take();
            if (!window)
            {
                break;
            }
            if (!WindowModel::GetOrLoadIcon(m_icons, *window, kIconSize))
            {
                m_iconQueue.Failed(*window);
                ATP_LOG_DEBUG("No icon for {}", Common::ToUtf8(window->IconKey()));
            }
        }
        if (!m_iconQueue.Empty())
        {
            PostLoad();
        }
        if (m_engine.m_state && m_engine.m_state->switcher)
        {
            m_engine.m_state->switcher->OnIconsLoaded();
        }
    }

    // ---- Search memory ---------------------------------------------------

    namespace
    {
        std::filesystem::path SearchMemoryFile(const EngineCore::Options& options)
        {
            return options.localDataFolder.empty() ? std::filesystem::path()
                                                   : options.localDataFolder / L"search-history.json";
        }
    }

    std::vector<SwitcherEntry> EngineCore::Host::ClosedEntries()
    {
        return BuildClosedEntries(m_engine.m_state->history);
    }

    SearchMemory* EngineCore::Host::Memory()
    {
        return &m_engine.m_state->searchMemory;
    }

    // Saved after the current work, once however many changes came in: picking a window never
    // waits for the disk.
    void EngineCore::Host::MemoryChanged()
    {
        State& state = *m_engine.m_state;
        if (state.memorySavePending || SearchMemoryFile(m_engine.m_options).empty())
            return;
        state.memorySavePending = m_engine.m_thread.Post(
            [engine = &m_engine]
            {
                if (!engine->m_state)
                    return;
                engine->m_state->memorySavePending = false;
                if (!engine->m_state->searchMemory.Save(SearchMemoryFile(engine->m_options),
                                                        std::chrono::system_clock::now()))
                    ATP_LOG_WARN("Couldn't save search-history.json");
            });
    }

    bool EngineCore::SetListOptions(SwitcherOptions::SearchOptions search, SortMode sort, bool showClosed,
                                    bool persistHistory)
    {
        return m_thread.Post(
            [this, search, sort, showClosed, persistHistory]
            {
                m_options.switcher.search     = search;
                m_options.switcher.sort       = sort;
                m_options.switcher.showClosed = showClosed;
                const bool persistChanged     = m_options.persistHistory != persistHistory;
                m_options.persistHistory      = persistHistory;
                if (m_state && m_state->switcher)
                    m_state->switcher->SetListOptions(search, sort, showClosed);
                if (m_state && !search.screenText)
                    m_state->screenText.clear();
                if (m_state && persistChanged)
                    SaveHistory(); // writes the file, or removes it when turned off
            });
    }

    namespace
    {
        std::filesystem::path HistoryFile(const EngineCore::Options& options)
        {
            return options.localDataFolder.empty() ? std::filesystem::path()
                                                   : options.localDataFolder / L"history.json";
        }
    }

    void EngineCore::OnWindowClosed(const WindowModel::WindowInfo& window)
    {
        if (window.hwnd == m_overlay.load())
            return;
        NotePicture(window.hwnd, PictureEvent::Forget);
        m_state->screenText.erase(window.hwnd);
        m_state->history.Add(ToClosedWindow(window, AppDisplayName(window), std::chrono::system_clock::now()));
        if (m_options.persistHistory)
            SaveHistory();
    }

    // history.json exists only while history.persist is on: titles don't stay on disk otherwise.
    void EngineCore::SaveHistory()
    {
        const auto file = HistoryFile(m_options);
        if (file.empty())
            return;
        if (!m_options.persistHistory || m_state->history.Empty())
        {
            std::error_code ignored;
            std::filesystem::remove(file, ignored);
            return;
        }
        if (!m_state->history.Save(file))
            ATP_LOG_WARN("Couldn't save history.json");
    }

    bool EngineCore::ClearHistory()
    {
        return m_thread.Post(
            [this]
            {
                if (!m_state)
                    return;
                m_state->history.Clear();
                SaveHistory();
                ATP_LOG_INFO("Recently closed windows cleared");
            });
    }

    bool EngineCore::ClearSearchMemory()
    {
        return m_thread.Post(
            [this]
            {
                if (!m_state)
                    return;
                m_state->searchMemory.Clear();
                if (const auto file = SearchMemoryFile(m_options); !file.empty())
                {
                    std::error_code ignored;
                    std::filesystem::remove(file, ignored);
                }
                ATP_LOG_INFO("Search memory cleared");
            });
    }

    // ---- Tabs ---------------------------------------------------------------------------------

    const Integrations::TabStore* EngineCore::Host::Tabs()
    {
        const State& state = *m_engine.m_state;
        return state.tabs ? &state.tabStore : nullptr;
    }

    // Lists older than this are read again when the switcher opens.
    constexpr std::chrono::seconds kTabListMaxAge{30};

    void EngineCore::Host::RefreshTabs(const std::vector<WindowModel::WindowInfo>& windows)
    {
        State& state = *m_engine.m_state;
        if (!state.tabs)
            return;
        std::vector<HWND> handles;
        handles.reserve(windows.size());
        for (const auto& window : windows)
            handles.push_back(window.hwnd);
        state.tabStore.Retain(handles); // closed windows' tabs go at once
        const auto now = Clock::now();
        for (const auto& window : windows)
        {
            if (state.tabs->SourceFor(window) && state.tabStore.Stale(window.hwnd, now, kTabListMaxAge))
                state.tabs->Read(window, false);
        }
    }

    void EngineCore::Host::ActivateTab(const WindowModel::WindowInfo& window, const std::wstring& tabId)
    {
        if (State& state = *m_engine.m_state; state.tabs)
            state.tabs->Activate(window, tabId);
    }

    void EngineCore::Host::CloseTab(const WindowModel::WindowInfo& window, const std::wstring& tabId)
    {
        if (State& state = *m_engine.m_state; state.tabs)
            state.tabs->Close(window, tabId);
    }

    AudioService* EngineCore::Audio()
    {
        State& state = *m_state;
        if (!state.audio)
        {
            auto service = std::make_unique<AudioService>();
            if (!service->Start(
                    [this](std::vector<AudioSession> sessions)
                    {
                        m_thread.Post(
                            [this, sessions = std::move(sessions)]() mutable
                            {
                                if (m_state && m_state->switcher)
                                    m_state->switcher->OnAudioChanged(std::move(sessions), Clock::now());
                            });
                    }))
                return nullptr;
            state.audio = std::move(service);
        }
        return state.audio.get();
    }

    void EngineCore::ApplyTabs()
    {
        State& state = *m_state;
        if (state.switcher)
            state.switcher->SetTabOptions(m_options.switcher.tabMode, m_options.switcher.recentTabs,
                                          m_options.switcher.springLoad);
        const bool on = m_options.switcher.tabMode != SwitcherOptions::TabMode::Off && !m_options.tabSources.empty();
        if (on && state.tabs && state.tabSources == m_options.tabSources)
            return;
        if (state.tabs)
            ATP_LOG_INFO("Tabs: stopped");
        StopTabs();
        state.tabStore = {};
        state.tabSources.clear();
        const bool extension = on && std::find(m_options.tabSources.begin(), m_options.tabSources.end(), "extension") !=
                                         m_options.tabSources.end();
        UpdateBrowserHost(extension);
        if (!on)
        {
            UpdateTabStatus();
            return;
        }
        std::vector<std::unique_ptr<Integrations::ITabSource>> sources;
        if (extension)
        {
            // First, so a window the extension reports is read through it, not UI Automation.
            Integrations::ExtensionBridge::Options bridgeOptions;
            bridgeOptions.icons     = m_options.siteIcons;
            bridgeOptions.addresses = m_options.saveAddresses;
            auto bridge             = std::make_shared<Integrations::ExtensionBridge>(bridgeOptions);
            if (bridge->Start([this](std::vector<HWND> windows)
                              { m_thread.Post([this, windows] { OnExtensionChanged(windows); }); }))
            {
                state.extension        = bridge;
                state.extensionCleanup = Common::Crash::AddEmergencyCleanup(
                    [](void* ready) noexcept { ResetEvent(static_cast<HANDLE>(ready)); }, bridge->ReadyEvent());
                sources.push_back(std::make_unique<Integrations::ExtensionTabSource>(std::move(bridge)));
            }
        }
        for (auto& source : Integrations::BuiltInTabSources())
        {
            if (std::find(m_options.tabSources.begin(), m_options.tabSources.end(), source->Info().id) !=
                m_options.tabSources.end())
                sources.push_back(std::move(source));
        }
        auto service       = std::make_unique<Integrations::TabService>(std::move(sources));
        const bool started = service->Start(
            [this](HWND window, Integrations::TabReadResult result, bool justUsed)
            { m_thread.Post([this, window, result, justUsed] { OnTabsRead(window, result, justUsed); }); });
        if (!started)
        {
            ATP_LOG_WARN("Tabs: the Integrations thread didn't start");
            return;
        }
        state.tabs       = std::move(service);
        state.tabSources = m_options.tabSources;
        UpdateTabStatus();
        ATP_LOG_INFO("Tabs: reading {} app(s)", state.tabSources.size());
    }

    void EngineCore::StopTabs()
    {
        State& state = *m_state;
        if (state.tabs)
        {
            state.tabs->Stop();
            state.tabs.reset();
        }
        if (state.extensionCleanup >= 0)
        {
            Common::Crash::RemoveEmergencyCleanup(state.extensionCleanup);
            state.extensionCleanup = -1;
        }
        if (state.extension)
        {
            state.extension->Stop(); // its callback posts to this thread; nothing after this
            state.extension.reset();
        }
    }

    // Register the native messaging host while the extension provider is on, so browsers may
    // start it; take it away when it's off (only ours: UnregisterBrowserHost checks the path).
    void EngineCore::UpdateBrowserHost(bool on)
    {
        const auto folder = LocalDataFolder() / "browser";
        if (on)
        {
            std::string error;
            if (!Integrations::RegisterBrowserHost(folder, Integrations::FindHostExe(), &error))
                ATP_LOG_WARN("Tabs: couldn't register the browser extension's host: {}", error);
        }
        else if (Integrations::IsBrowserHostRegistered(folder))
        {
            Integrations::UnregisterBrowserHost(folder);
            ATP_LOG_INFO("Tabs: unregistered the browser extension's host");
        }
    }

    // The extension reported new tab lists for these windows (or stopped reporting them).
    void EngineCore::OnExtensionChanged(const std::vector<HWND>& windows)
    {
        if (!m_state || !m_state->tabs)
            return;
        State& state   = *m_state;
        const auto now = Clock::now();
        bool cleared   = false;
        for (HWND hwnd : windows)
        {
            const WindowModel::WindowInfo* info = state.tracker->Find(hwnd);
            if (!info)
                continue;
            if (state.tabs->SourceFor(*info))
            {
                // Selecting tabs in the window the user is in makes them recent.
                state.tabs->Read(*info, hwnd == state.lastForeground);
            }
            else if (state.tabStore.Has(hwnd))
            {
                state.tabStore.Clear(hwnd, now); // the browser disconnected and nothing else reads it
                cleared = true;
            }
        }
        if (cleared && state.switcher)
            state.switcher->OnTabsChanged(now);
    }

    void EngineCore::OnTabsRead(HWND window, Integrations::TabReadResult result, bool justUsed)
    {
        if (!m_state || !m_state->tabs)
            return; // tabs were turned off meanwhile
        State& state   = *m_state;
        const auto now = Clock::now();
        if (result.status == Integrations::TabReadStatus::Ok)
        {
            state.tabStore.Update(window, std::move(result.tabs), justUsed, now);
        }
        else
        {
            if (result.status != Integrations::TabReadStatus::Unsupported)
                ATP_LOG_DEBUG("Tabs: reading a window failed: {}", result.error);
            state.tabStore.Clear(window, now);
        }
        UpdateTabStatus();
        if (state.switcher)
            state.switcher->OnTabsChanged(now);
    }

    // The window the user was in just lost the foreground: its tab order is fresh, so read it.
    void EngineCore::NoteForeground(HWND window)
    {
        State& state = *m_state;
        if (window == m_overlay.load())
            return; // the overlay taking the keyboard isn't the user leaving a window
        const HWND previous  = state.lastForeground;
        state.lastForeground = window;
        if (previous && previous != window)
            NotePicture(previous, PictureEvent::Keep);
        if (previous != window)
            NoteForegroundForAutomation(window);
        if (!state.tabs || !previous || previous == window)
            return;
        for (const auto& info : state.tracker->Snapshot())
        {
            if (info.hwnd == previous)
            {
                state.tabs->Read(info, true);
                break;
            }
        }
    }

    void EngineCore::SetProfileHandler(std::function<void(const std::string& profile)> handler)
    {
        std::lock_guard lock(m_profileMutex);
        m_onProfile = std::move(handler);
    }

    void EngineCore::SetPictureHandler(PictureHandler handler)
    {
        std::lock_guard lock(m_pictureMutex);
        m_onPicture = std::move(handler);
    }

    // Only windows the switcher lists get pictures (never the overlay, the desktop or a tool
    // palette), so nothing is captured that the switcher wouldn't show.
    void EngineCore::NotePicture(HWND window, PictureEvent event)
    {
        if (!window || window == m_overlay.load())
            return;
        if (event == PictureEvent::Keep && !m_state->tracker->Find(window))
            return;
        std::lock_guard lock(m_pictureMutex);
        if (m_onPicture)
            m_onPicture(window, event);
    }

    void EngineCore::NoteAllPictures()
    {
        const auto windows = m_state->tracker->Snapshot();
        for (auto window = windows.rbegin(); window != windows.rend(); ++window)
        {
            if (window->state != WindowModel::WindowState::Minimized)
                NotePicture(window->hwnd, PictureEvent::Keep);
        }
    }

    void EngineCore::RequestPictures()
    {
        m_thread.Post(
            [this]
            {
                if (m_state && m_state->tracker)
                    NoteAllPictures();
            });
    }

    void EngineCore::SetScreenText(HWND window, std::wstring text)
    {
        m_thread.Post(
            [this, window, text = Search::ScreenText(text)]() mutable
            {
                // The window may have closed, or the setting been turned off, while it was read.
                if (m_state && m_state->tracker && m_options.switcher.search.screenText &&
                    m_state->tracker->Find(window))
                    m_state->screenText[window] = std::move(text);
            });
    }

    void EngineCore::RequestProfile(const std::string& profile)
    {
        std::function<void(const std::string&)> handler;
        {
            std::lock_guard lock(m_profileMutex);
            handler = m_onProfile;
        }
        if (handler)
            handler(profile);
    }

    // ---- Automation and plugins -----------------------------------------

    std::future<bool> EngineCore::ActivateWindow(HWND window)
    {
        auto promise      = std::make_shared<std::promise<bool>>();
        auto future       = promise->get_future();
        const bool posted = m_thread.Post(
            [this, window, promise]
            {
                const bool listed =
                    m_state && m_state->tracker && m_state->host && window && m_state->tracker->Find(window) != nullptr;
                if (listed)
                    m_state->host->Activate(window);
                promise->set_value(listed);
            });
        if (!posted)
            promise->set_value(false);
        return future;
    }

    void EngineCore::SetForegroundHandler(ForegroundHandler handler)
    {
        std::lock_guard lock(m_automationMutex);
        m_onForeground = std::move(handler);
    }

    std::optional<SwitcherEntry> EngineCore::ListedEntry(HWND window) const
    {
        const WindowModel::WindowInfo* info = window ? m_state->tracker->Find(window) : nullptr;
        if (!info)
            return std::nullopt;
        SwitcherEntry entry;
        entry.window = *info;
        if (m_rules && !m_rules->Empty())
            entry.displayName = m_rules->For(*info).displayName;
        return entry;
    }

    void EngineCore::NoteForegroundForAutomation(HWND window)
    {
        ForegroundHandler handler;
        {
            std::lock_guard lock(m_automationMutex);
            handler = m_onForeground;
        }
        if (!handler)
            return;
        if (const auto entry = ListedEntry(window))
            handler(*entry);
    }

    void EngineCore::SetPluginActionHandler(PluginActionHandler handler)
    {
        std::lock_guard lock(m_automationMutex);
        m_onPluginAction = std::move(handler);
    }

    bool EngineCore::AddPluginAction(std::string commandId, std::wstring name, std::wstring plugin,
                                     std::string description)
    {
        if (!Input::PluginRunTarget(commandId))
            return false;
        return m_thread.Post(
            [this, commandId = std::move(commandId), name = std::move(name), plugin = std::move(plugin),
             description = std::move(description)]
            {
                const auto index =
                    Input::RegisterPluginCommand(m_registry, commandId, Common::ToUtf8(name), description);
                if (index == Input::kNoCommand)
                    return;
                m_registry.SetHandler(index,
                                      [this, commandId](const Input::CommandContext&) { RunPluginAction(commandId); });
                m_pluginActions[commandId] = PaletteAction{commandId, name, plugin};
            });
    }

    bool EngineCore::RemovePluginAction(std::string commandId)
    {
        return m_thread.Post([this, commandId = std::move(commandId)] { m_pluginActions.erase(commandId); });
    }

    void EngineCore::RunPluginAction(const std::string& commandId)
    {
        if (!m_pluginActions.contains(commandId))
        {
            ATP_LOG_INFO("{}: no connected plugin offers it", commandId);
            return;
        }
        // The window the user is in: the foreground one, or (while the overlay has the keyboard)
        // the one in front before it.
        auto entry = ListedEntry(GetForegroundWindow());
        if (!entry)
            entry = ListedEntry(m_state->lastForeground);
        PluginActionHandler handler;
        {
            std::lock_guard lock(m_automationMutex);
            handler = m_onPluginAction;
        }
        if (handler)
            handler(commandId, entry ? &*entry : nullptr);
    }

    bool EngineCore::SetSizes(double textScale, double previewScale)
    {
        return m_thread.Post(
            [this, textScale, previewScale]
            {
                m_options.textScale    = textScale;
                m_options.previewScale = previewScale;
            });
    }

    bool EngineCore::SetMonitorLayouts(std::vector<Options::MonitorLayout> layouts)
    {
        return m_thread.Post([this, layouts = std::move(layouts)] { m_options.monitorLayouts = layouts; });
    }

    bool EngineCore::SetTabOptions(SwitcherOptions::TabMode mode, int recentTabs, std::chrono::milliseconds springLoad,
                                   std::vector<std::string> sources)
    {
        return m_thread.Post(
            [this, mode, recentTabs, springLoad, sources = std::move(sources)]
            {
                m_options.switcher.tabMode    = mode;
                m_options.switcher.recentTabs = recentTabs;
                m_options.switcher.springLoad = springLoad;
                m_options.tabSources          = sources;
                if (m_state)
                    ApplyTabs();
            });
    }

    std::vector<Integrations::TabSourceStatus> EngineCore::TabStatus() const
    {
        std::lock_guard lock(m_tabStatusMutex);
        if (!m_tabStatus.empty())
            return m_tabStatus;
        std::vector<Integrations::TabSourceStatus> off; // before the engine started
        static const auto infos = Integrations::BuiltInTabSourceInfos();
        for (const auto& info : infos)
            off.push_back({info, Integrations::TabSourceState::TurnedOff, {}, 0});
        return off;
    }

    void EngineCore::UpdateTabStatus()
    {
        static const auto infos = Integrations::BuiltInTabSourceInfos();
        const auto live =
            m_state && m_state->tabs ? m_state->tabs->Status() : std::vector<Integrations::TabSourceStatus>{};
        std::vector<Integrations::TabSourceStatus> status;
        for (const auto& info : infos)
        {
            Integrations::TabSourceStatus item{info, Integrations::TabSourceState::TurnedOff, {}, 0};
            for (const auto& running : live)
            {
                if (running.info.id == info.id)
                    item = running;
            }
            status.push_back(std::move(item));
        }
        std::lock_guard lock(m_tabStatusMutex);
        m_tabStatus = std::move(status);
    }

    std::future<std::vector<WindowDiagnosis>> EngineCore::DiagnoseWindows()
    {
        auto promise      = std::make_shared<std::promise<std::vector<WindowDiagnosis>>>();
        auto future       = promise->get_future();
        const bool posted = m_thread.Post(
            [this, promise]
            {
                WindowModel::Win32WindowSystem system;
                WindowModel::Win32VirtualDesktops desktops;
                const auto current = desktops.Current();
                std::vector<WindowDiagnosis> result;
                for (HWND hwnd : system.TopLevelWindows())
                {
                    const auto desktop = desktops.DesktopOf(hwnd);
                    auto diagnosis     = DiagnoseWindow(system, hwnd, m_options.eligibility, m_rules.get(),
                                                        desktop && current && *desktop != *current);
                    // Hidden windows are hundreds of invisible helpers; nobody is looking for them.
                    if (diagnosis.reason != ListingReason::NotVisible &&
                        diagnosis.reason != ListingReason::NotAWindow && diagnosis.reason != ListingReason::ChildWindow)
                        result.push_back(std::move(diagnosis));
                }
                promise->set_value(std::move(result));
            });
        if (!posted)
            promise->set_value({});
        return future;
    }

    std::future<std::vector<SwitcherEntry>> EngineCore::CurrentEntries()
    {
        auto promise      = std::make_shared<std::promise<std::vector<SwitcherEntry>>>();
        auto future       = promise->get_future();
        const bool posted = m_thread.Post(
            [this, promise]
            {
                std::vector<SwitcherEntry> entries;
                if (m_state && m_state->host)
                {
                    for (const auto& window : m_state->host->CurrentWindows())
                    {
                        SwitcherEntry entry;
                        entry.window = window;
                        if (m_rules && !m_rules->Empty())
                        {
                            const RuleEffects effects = m_rules->For(window);
                            entry.pinned              = effects.pin;
                            entry.displayName         = effects.displayName;
                            entry.accent              = effects.accent;
                            entry.ruleGroup           = effects.group;
                        }
                        entry.icon = m_state->host->Icon(window);
                        entries.push_back(std::move(entry));
                    }
                }
                promise->set_value(std::move(entries));
            });
        if (!posted)
            promise->set_value({});
        return future;
    }

    Settings::Json EngineCore::DiagnosticsJson(std::chrono::milliseconds timeout)
    {
        auto promise      = std::make_shared<std::promise<Settings::Json>>();
        auto future       = promise->get_future();
        const bool posted = m_thread.Post(
            [this, promise]
            {
                Settings::Json json;
                json["input"]           = {{"hookInstalled", m_input.IsHookInstalled()},
                                           {"paused", m_input.IsPaused()},
                                           {"hookReinstalls", m_input.HookReinstalls()},
                                           {"slowHookCalls", m_input.SlowHookCalls()},
                                           {"droppedEvents", m_input.DroppedEvents()},
                                           {"mouseHookInstalled", m_input.IsMouseHookInstalled()}};
                Settings::Json problems = Settings::Json::array();
                for (const auto& problem : m_keymapProblems)
                    problems.push_back(problem.message);
                json["keymap"]        = {{"name", m_options.keymapName.empty() ? "windows" : m_options.keymapName},
                                         {"problems", problems}};
                json["appearance"]    = {{"layout", m_layout ? m_layout->name : std::string()},
                                         {"theme", m_options.themeName}};
                Settings::Json issues = Settings::Json::array();
                for (const auto& issue : CustomizationIssues())
                    issues.push_back(issue.path + ": " + issue.message);
                json["appearance"]["issues"] = issues;
                json["rules"]                = {{"empty", !m_rules || m_rules->Empty()}};
                Settings::Json monitors      = Settings::Json::array();
                for (const auto& monitor : WindowModel::EnumerateMonitors())
                {
                    monitors.push_back(
                        {{"number", monitor.number},
                         {"primary", monitor.primary},
                         {"dpi", monitor.dpi},
                         {"bounds",
                          {monitor.bounds.left, monitor.bounds.top, monitor.bounds.right, monitor.bounds.bottom}}});
                }
                json["monitors"] = monitors;
                WindowModel::Win32VirtualDesktops desktops;
                const auto current         = desktops.Current();
                Settings::Json desktopList = Settings::Json::array();
                for (const auto& desktop : desktops.Desktops())
                {
                    desktopList.push_back({{"number", desktop.number},
                                           {"name", Common::ToUtf8(desktop.name)},
                                           {"current", current && *current == desktop.id}});
                }
                json["desktops"]    = desktopList;
                Settings::Json tabs = Settings::Json::array();
                for (const auto& status : TabStatus())
                {
                    tabs.push_back({{"app", status.info.id},
                                    {"state", static_cast<int>(status.state)},
                                    {"error", status.lastError},
                                    {"version", status.version}});
                }
                json["tabs"] = tabs;
                promise->set_value(std::move(json));
            });
        if (!posted || future.wait_for(timeout) != std::future_status::ready)
            return Settings::Json::object();
        return future.get();
    }

    bool EngineCore::TabsRunning() const
    {
        return m_state && m_state->tabs && m_state->tabs->IsRunning();
    }

    void EngineCore::Host::PostLoad()
    {
        // Look the host up again when the task runs: the engine may have stopped in between.
        // Posting fails while the thread is still starting; the next Icon() call retries.
        m_loadScheduled = m_engine.m_thread.Post(
            [engine = &m_engine]
            {
                if (engine->m_state && engine->m_state->host)
                {
                    engine->m_state->host->LoadPending();
                }
            });
    }

    class EngineCore::InputSystemNode final : public ISystem
    {
    public:
        explicit InputSystemNode(EngineCore& engine) : m_engine(engine) {}
        std::string_view Name() const override { return "Input"; }
        bool Start() override
        {
            return m_engine.m_input.Start(m_engine.m_options.input, m_engine.m_keymap->Global(),
                                          [this] { m_engine.m_thread.Wake(); });
        }
        void Stop() override { m_engine.m_input.Stop(); }

    private:
        EngineCore& m_engine;
    };

    class EngineCore::WindowsSystemNode final : public ISystem
    {
    public:
        explicit WindowsSystemNode(EngineCore& engine) : m_engine(engine) {}
        std::string_view Name() const override { return "Windows"; }
        bool Start() override
        {
            State& state = *m_engine.m_state;
            state.tracker->Rescan();
            // Pictures of the windows already open, for when one of them is minimised later
            // without being left first (Win+M, another app minimising it). Oldest first: the
            // newest request is served first, so the most recently used windows come first.
            m_engine.NoteAllPictures();
            return state.windowEvents.Start(
                [this](WindowModel::WindowEvent event, HWND hwnd)
                {
                    State& s = *m_engine.m_state;
                    s.tracker->OnEvent(event, hwnd);
                    if (event == WindowModel::WindowEvent::MinimizeStart)
                        m_engine.NotePicture(hwnd, PictureEvent::Keep);
                    if (event == WindowModel::WindowEvent::Foreground)
                    {
                        m_engine.NoteForeground(hwnd);
                        if (s.switcher)
                            s.switcher->OnForegroundChanged(hwnd, Clock::now());
                    }
                },
                m_engine.m_options.includeOwnWindows);
        }
        void Stop() override { m_engine.m_state->windowEvents.Stop(); }

    private:
        EngineCore& m_engine;
    };

    class EngineCore::SwitcherSystemNode final : public ISystem
    {
    public:
        explicit SwitcherSystemNode(EngineCore& engine) : m_engine(engine) {}
        std::string_view Name() const override { return "Switcher"; }
        std::vector<std::string_view> Dependencies() const override { return {"Input", "Windows"}; }
        bool Start() override
        {
            State& state   = *m_engine.m_state;
            state.host     = std::make_unique<Host>(m_engine, *state.tracker);
            state.switcher = std::make_unique<Switcher>(*state.host, m_engine.m_registry, m_engine.m_options.switcher);
            state.switcher->SetKeymap(m_engine.m_keymap);
            state.switcher->SetRules(m_engine.m_rules);
            state.switcher->SetAppearance(m_engine.m_layout, m_engine.m_theme, m_engine.m_portraitLayout);
            state.switcher->SetPaletteLayout(m_engine.m_paletteLayout);
            state.switcher->SetPresets(m_engine.m_presetLooks);
            state.tracker->SetOnChanged(
                [this, &state]
                {
                    state.switcher->OnWindowsChanged(Clock::now());
                    state.switcher->PreloadIcons(state.tracker->Snapshot());
                    if (m_engine.m_restore)
                        m_engine.OnRestoreWindows();
                });
            state.tracker->SetOnClosed([this](const WindowModel::WindowInfo& window)
                                       { m_engine.OnWindowClosed(window); });
            m_engine.ApplyTabs();
            state.switcher->PreloadIcons(state.tracker->Snapshot());
            return true;
        }
        void Stop() override
        {
            State& state = *m_engine.m_state;
            m_engine.StopTabs(); // before the switcher it reports to goes
            state.audio.reset();
            state.tracker->SetOnChanged(nullptr);
            state.tracker->SetOnClosed(nullptr);
            state.switcher.reset();
            state.host.reset();
        }

    private:
        EngineCore& m_engine;
    };

    // ---- Engine -------------------------------------------------------------------------------

    EngineCore::EngineCore()
        : m_devices({[this](std::string_view command)
                     {
                         if (!m_input.IsPaused())
                             PostCommand(command);
                     },
                     [this] { return m_input.IsSwitcherOpen(); }})
    {
        Input::RegisterBuiltInCommands(m_registry);
        m_latest.store(std::make_shared<const StateSnapshot>());
    }

    EngineCore::~EngineCore()
    {
        Stop();
    }

    bool EngineCore::Start(Options options)
    {
        EngineCore* expected = nullptr;
        if (!s_active.compare_exchange_strong(expected, this))
        {
            ATP_LOG_ERROR("Engine: another engine is already running");
            return false;
        }
        m_options = std::move(options);
        if (!m_options.includeOwnWindows && m_options.eligibility.ownProcessId == 0)
        {
            m_options.eligibility.ownProcessId = GetCurrentProcessId();
        }
        // Layout, theme and keymap. Loading never fails: problems fall back to the defaults.
        m_issues.clear();
        LoadAppearance();
        if (!m_options.keymapName.empty())
        {
            const Customization::Catalog catalog(m_options.customizationFolder);
            std::vector<Settings::ValidationIssue> issues;
            m_options.keymap = catalog.LoadKeymap(m_options.keymapName, &issues);
            NoteIssues(IssueSource::Keymap, std::move(issues));
        }
        ATP_LOG_INFO("Layout \"{}\", theme \"{}\" ({}), keymap \"{}\"", m_layout->name, m_theme->name,
                     m_theme->dark ? "dark" : "light", m_options.keymap.name);

        CompileKeymap();
        if (const auto sticky = m_registry.Find(Input::CommandIds::OpenSticky))
        {
            m_options.input.mouseCommand = *sticky; // mouse triggers open the switcher without a key to hold
        }
        m_options.input.fastSearchCommand = m_registry.Find(Input::CommandIds::FastSearch).value_or(Input::kNoCommand);
        m_options.input.monitors          = MonitorRects();
        m_settingsExclusions              = m_options.input.excludedProcesses;
        std::vector<Settings::ValidationIssue> ruleIssues;
        m_rules = m_options.customizationFolder.empty() || m_options.safeMode
                      ? std::make_shared<const AppRules>()
                      : AppRules::Load(m_options.customizationFolder, &ruleIssues);
        NoteIssues(IssueSource::Rules, std::move(ruleIssues));
        for (const auto& process : m_rules->PassAltTabProcesses())
        {
            m_options.input.excludedProcesses.push_back(process);
        }

        // Global commands the switcher doesn't own.
        if (auto pause = m_registry.Find(Input::CommandIds::TogglePause))
        {
            // Only reachable while hooked, so this always pauses; Resume comes from the UI/tray.
            m_registry.SetHandler(*pause, [this](const Input::CommandContext&) { m_input.Pause(); });
        }
        if (auto next = m_registry.Find(Input::CommandIds::ProfileNext))
            m_registry.SetHandler(*next, [this](const Input::CommandContext&) { RequestProfile({}); });
        if (auto save = m_registry.Find(Input::CommandIds::WorkspaceSave))
            m_registry.SetHandler(*save, [this](const Input::CommandContext&) { DoSaveWorkspace(); });
        if (auto desktop = m_registry.Find(Input::CommandIds::ShowDesktop))
            m_registry.SetHandler(*desktop, [](const Input::CommandContext&) { ToggleShowDesktop(); });

        Common::MessageThread::Callbacks callbacks;
        callbacks.onStart = [this]
        {
            m_state = std::make_unique<State>();
            if (const auto file = SearchMemoryFile(m_options); !file.empty())
                m_state->searchMemory = SearchMemory::Load(file);
            if (const auto file = HistoryFile(m_options); !file.empty() && m_options.persistHistory)
                m_state->history = ClosedHistory::Load(file);
            WindowModel::WindowTracker::Options trackerOptions;
            trackerOptions.eligibility = m_options.eligibility;
            // Per-app rules, read through m_rules so ReloadRules takes effect (engine thread only).
            trackerOptions.hide       = [this](const WindowModel::WindowInfo& w) { return m_rules->Hides(w); };
            trackerOptions.alwaysShow = [this](const WindowModel::WindowInfo& w)
            { return m_rules->AnyAlwaysShow() && m_rules->AlwaysShows(w); };
            m_state->tracker = std::make_unique<WindowModel::WindowTracker>(m_state->windowSystem, trackerOptions);
            m_state->nodes.push_back(std::make_unique<InputSystemNode>(*this));
            m_state->nodes.push_back(std::make_unique<WindowsSystemNode>(*this));
            m_state->nodes.push_back(std::make_unique<SwitcherSystemNode>(*this));
            for (auto& node : m_state->nodes)
            {
                m_state->systems.Add(*node);
            }
            return m_state->systems.StartAll();
        };
        callbacks.onWake = [this] { DrainInput(); };
        callbacks.onStop = [this]
        {
            CancelTick();
            if (m_fineWait)
            {
                WaitForThreadpoolWaitCallbacks(m_fineWait, TRUE);
                CloseThreadpoolWait(m_fineWait);
                m_fineWait = nullptr;
            }
            if (m_fineTimer)
            {
                CloseHandle(m_fineTimer);
                m_fineTimer = nullptr;
            }
            EndRestore();
            m_state->systems.StopAll();
            m_state.reset();
        };

        if (!m_thread.Start(std::move(callbacks)))
        {
            m_state.reset();
            s_active.store(nullptr);
            return false;
        }
        m_running.store(true);
        // Warm the icon cache in the background so the first Alt+Tab already has icons.
        m_thread.Post(
            [this]
            {
                if (m_state && m_state->host)
                {
                    for (const auto& window : m_state->tracker->Snapshot())
                    {
                        m_state->host->Icon(window);
                    }
                }
            });
        SetDeviceInput(m_options.devices);
        ATP_LOG_INFO("Engine started");
        return true;
    }

    void EngineCore::NoteIssues(IssueSource source, std::vector<Settings::ValidationIssue> issues)
    {
        for (const auto& issue : issues)
        {
            ATP_LOG_WARN("Customization: {} {}", issue.path, issue.message);
        }
        std::lock_guard lock(m_issuesMutex);
        m_issues[source] = std::move(issues);
    }

    std::vector<Settings::ValidationIssue> EngineCore::CustomizationIssues() const
    {
        std::lock_guard lock(m_issuesMutex);
        std::vector<Settings::ValidationIssue> all;
        for (const auto& [source, issues] : m_issues)
            all.insert(all.end(), issues.begin(), issues.end());
        return all;
    }

    void EngineCore::LoadAppearance()
    {
        std::vector<Settings::ValidationIssue> issues;
        const Customization::Catalog catalog(m_options.customizationFolder);
        m_layout =
            std::make_shared<const Customization::LayoutDefinition>(catalog.LoadLayout(m_options.layoutName, &issues));
        if (m_options.safeMode)
        {
            auto plain             = *m_layout;
            plain.previews.quality = Customization::PreviewQuality::Icon; // no DWM thumbnails in safe mode
            m_layout               = std::make_shared<const Customization::LayoutDefinition>(std::move(plain));
        }
        m_monitorLayouts.clear();
        for (const auto& rule : m_options.monitorLayouts)
        {
            m_monitorLayouts.emplace_back(rule.monitor, std::make_shared<const Customization::LayoutDefinition>(
                                                            catalog.LoadLayout(rule.layout, &issues)));
        }
        m_portraitLayout = m_options.portraitLayoutName.empty() || m_options.portraitLayoutName == m_options.layoutName
                               ? nullptr
                               : std::make_shared<const Customization::LayoutDefinition>(
                                     catalog.LoadLayout(m_options.portraitLayoutName, &issues));
        m_paletteLayout  = PaletteLayout(catalog.LoadLayout(m_options.paletteLayoutName, &issues));
        auto resolved    = Customization::ResolveTheme(catalog.LoadTheme(m_options.themeName, &issues),
                                                       m_options.darkMode.value_or(AppsUseDarkMode()),
                                                       Customization::QuerySystemColors());
        // Accessibility > Text size, then the switcher's own text size on top.
        Customization::ScaleTypography(resolved.typography,
                                       TextScaleFactor() * std::clamp(m_options.textScale, 0.8, 2.0));
        // Background layers: read and checked once here (files, blur, auto scrim), never while drawing.
        if (!m_options.safeMode)
        {
            Win32MediaProbe probe;
            resolved.background = Customization::ResolveBackground(resolved.backgroundSpec, resolved, &probe, issues);
            std::vector<const Customization::LayoutDefinition*> withOwn = {m_layout.get(), m_portraitLayout.get()};
            for (const auto& [monitor, layout] : m_monitorLayouts)
                withOwn.push_back(layout.get());
            for (const auto* layout : withOwn)
            {
                if (!layout || !layout->background || resolved.layoutBackgrounds.contains(layout->name))
                    continue;
                std::vector<Settings::ValidationIssue> layoutIssues;
                resolved.layoutBackgrounds[layout->name] =
                    Customization::ResolveBackground(*layout->background, resolved, &probe, layoutIssues);
                for (auto& issue : layoutIssues)
                    issue.message = "Layout \"" + layout->name + "\": " + issue.message;
                issues.insert(issues.end(), layoutIssues.begin(), layoutIssues.end());
            }
        }
        m_theme = std::make_shared<const Customization::ResolvedTheme>(std::move(resolved));
        issues.insert(issues.end(), m_theme->issues.begin(), m_theme->issues.end());
        LoadPresetLooks();
        // Typed colours in v2 cards are checked against this theme (tokens are the theme's job).
        {
            std::vector<const Customization::LayoutDefinition*> loaded = {m_layout.get(), m_portraitLayout.get()};
            for (const auto& [monitor, layout] : m_monitorLayouts)
                loaded.push_back(layout.get());
            std::set<std::string> checked;
            for (const auto* layout : loaded)
            {
                if (layout && layout->cardTemplate && checked.insert(layout->name).second)
                {
                    auto warnings =
                        Customization::CheckTemplateContrast(*layout->cardTemplate, *m_theme, "/card/template");
                    for (auto& warning : warnings)
                        warning.message = "Layout \"" + layout->name + "\": " + warning.message;
                    issues.insert(issues.end(), warnings.begin(), warnings.end());
                }
            }
        }
        // The theme's spacing applies to whichever layout is used.
        if (m_options.previewScale != 1.0)
        {
            std::vector<std::shared_ptr<const Customization::LayoutDefinition>*> layouts = {&m_layout,
                                                                                            &m_portraitLayout};
            for (auto& [monitor, layout] : m_monitorLayouts)
                layouts.push_back(&layout);
            for (auto* layout : layouts)
            {
                if (*layout)
                {
                    auto scaled = **layout;
                    Customization::ApplyCardScale(scaled, m_options.previewScale);
                    *layout = std::make_shared<const Customization::LayoutDefinition>(std::move(scaled));
                }
            }
        }
        if (m_theme->shape.spacingScale != 1.0)
        {
            std::vector<std::shared_ptr<const Customization::LayoutDefinition>*> layouts = {&m_layout,
                                                                                            &m_portraitLayout};
            for (auto& [monitor, layout] : m_monitorLayouts)
                layouts.push_back(&layout);
            for (auto* layout : layouts)
            {
                if (*layout)
                {
                    auto scaled = **layout;
                    Customization::ApplySpacingScale(scaled, m_theme->shape.spacingScale);
                    *layout = std::make_shared<const Customization::LayoutDefinition>(std::move(scaled));
                }
            }
        }
        NoteIssues(IssueSource::Appearance, std::move(issues));
    }

    bool EngineCore::ReloadAppearance(std::string layoutName, std::string themeName, std::optional<bool> darkMode,
                                      std::string portraitLayoutName)
    {
        return m_thread.Post(
            [this, layoutName = std::move(layoutName), themeName = std::move(themeName), darkMode,
             portraitLayoutName = std::move(portraitLayoutName)]
            {
                m_options.layoutName         = layoutName;
                m_options.portraitLayoutName = portraitLayoutName;
                m_options.themeName          = themeName;
                m_options.darkMode           = darkMode;
                LoadAppearance();
                ATP_LOG_INFO("Reloaded layout \"{}\" and theme \"{}\" ({})", m_layout->name, m_theme->name,
                             m_theme->dark ? "dark" : "light");
                if (m_state && m_state->switcher)
                {
                    m_state->switcher->SetAppearance(m_layout, m_theme, m_portraitLayout);
                    m_state->switcher->SetPaletteLayout(m_paletteLayout);
                    m_state->switcher->SetPresets(m_presetLooks);
                }
            });
    }

    void EngineCore::Stop()
    {
        if (s_active.load() != this)
        {
            return;
        }
        m_devices.Stop(); // it posts to the engine thread
        m_thread.Stop();
        m_running.store(false);
        s_active.store(nullptr);
        ATP_LOG_INFO("Engine stopped");
    }

    void EngineCore::DrainInput()
    {
        if (!m_state || !m_state->switcher)
        {
            return;
        }
        while (auto event = m_input.PopEvent())
        {
            if (event->type == Input::InputEventType::Recorded || event->type == Input::InputEventType::RecordReleased)
            {
                if (event->type == Input::InputEventType::Recorded)
                {
                    m_lastRecorded = Input::ChordFromRecording(event->vk, event->modifiers, event->anchorHold);
                }
                RecordCallback callback;
                {
                    std::lock_guard lock(m_recordMutex);
                    callback = m_onRecord;
                }
                if (callback && m_lastRecorded.IsValid())
                {
                    callback(m_lastRecorded, event->type == Input::InputEventType::RecordReleased);
                }
                continue;
            }
            m_state->switcher->OnInput(*event, Clock::now());
        }
    }

    void EngineCore::ScheduleTick(std::chrono::milliseconds delay)
    {
        CancelTick();
        if (delay < std::chrono::milliseconds(200) && ScheduleFineTick(delay))
            return;
        // Thread timers (no window) fire on the thread that set them: the engine thread.
        m_tickTimer = SetTimer(nullptr, 0, static_cast<UINT>(std::max<long long>(delay.count(), USER_TIMER_MINIMUM)),
                               &EngineCore::TickTimerProc);
    }

    void EngineCore::CancelTick()
    {
        if (m_tickTimer)
        {
            KillTimer(nullptr, m_tickTimer);
            m_tickTimer = 0;
        }
        ++m_fineNumber;
        if (m_fineTimer)
            CancelWaitableTimer(m_fineTimer);
        if (m_fineWait)
            SetThreadpoolWait(m_fineWait, nullptr, nullptr);
    }

    // On time to a fraction of a millisecond, through the thread pool (nothing runs until it's due).
    bool EngineCore::ScheduleFineTick(std::chrono::milliseconds delay)
    {
        if (!m_fineTimer)
        {
            m_fineTimer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                                 TIMER_MODIFY_STATE | SYNCHRONIZE);
        }
        if (m_fineTimer && !m_fineWait)
        {
            m_fineWait = CreateThreadpoolWait(
                [](PTP_CALLBACK_INSTANCE, PVOID context, PTP_WAIT, TP_WAIT_RESULT)
                {
                    auto* engine      = static_cast<EngineCore*>(context);
                    const auto number = engine->m_fineArmed.load();
                    engine->m_thread.Post(
                        [engine, number]
                        {
                            if (number == engine->m_fineNumber && engine->m_state && engine->m_state->switcher)
                                engine->m_state->switcher->OnTick(Clock::now());
                        });
                },
                this, nullptr);
        }
        if (!m_fineTimer || !m_fineWait)
            return false;
        LARGE_INTEGER due;
        due.QuadPart = -10'000LL * std::max<long long>(1, delay.count()); // relative, in 100 ns
        m_fineArmed.store(m_fineNumber);
        if (!SetWaitableTimer(m_fineTimer, &due, 0, nullptr, nullptr, FALSE))
            return false;
        SetThreadpoolWait(m_fineWait, m_fineTimer, nullptr);
        return true;
    }

    void CALLBACK EngineCore::TickTimerProc(HWND, UINT, UINT_PTR id, DWORD)
    {
        EngineCore* engine = s_active.load();
        if (!engine || id != engine->m_tickTimer)
        {
            return;
        }
        KillTimer(nullptr, engine->m_tickTimer); // one-shot; the switcher schedules the next
        engine->m_tickTimer = 0;
        if (engine->m_state && engine->m_state->switcher)
        {
            engine->m_state->switcher->OnTick(Clock::now());
        }
    }

    void EngineCore::PublishSnapshot(const SnapshotPtr& snapshot)
    {
        m_latest.store(snapshot);
        std::vector<SnapshotObserver> observers;
        {
            std::lock_guard lock(m_observersMutex);
            for (const auto& [id, observer] : m_observers)
            {
                observers.push_back(observer);
            }
        }
        for (const auto& observer : observers)
        {
            observer(snapshot);
        }
    }

    int EngineCore::AddObserver(SnapshotObserver observer)
    {
        std::lock_guard lock(m_observersMutex);
        const int id = m_nextObserverId++;
        m_observers.emplace_back(id, std::move(observer));
        return id;
    }

    void EngineCore::RemoveObserver(int id)
    {
        std::lock_guard lock(m_observersMutex);
        std::erase_if(m_observers, [id](const auto& entry) { return entry.first == id; });
    }

    bool EngineCore::PostCommand(std::string_view commandId, int target)
    {
        // Registry lookups are thread-safe, so unknown ids are refused here, at the caller.
        const auto command = m_registry.Find(commandId);
        if (!command)
        {
            ATP_LOG_WARN("Engine: unknown command {}", commandId);
            return false;
        }
        return m_thread.Post(
            [this, index = *command, target]
            {
                if (m_state && m_state->switcher)
                {
                    m_state->switcher->Execute(index, Clock::now(), target);
                }
            });
    }

    bool EngineCore::SetWorkspaces(std::vector<Customization::Workspace> workspaces)
    {
        return m_thread.Post(
            [this, workspaces = std::move(workspaces)]
            {
                if (workspaces == m_options.workspaces)
                    return;
                m_options.workspaces = workspaces;
                CompileKeymap();
                if (m_state && m_state->switcher)
                    m_state->switcher->SetKeymap(m_keymap);
                m_input.SetBindings(m_keymap->Global());
                ATP_LOG_INFO("{} workspaces", m_options.workspaces.size());
            });
    }

    bool EngineCore::SaveWorkspace(std::function<void()> saved)
    {
        return m_thread.Post(
            [this, saved = std::move(saved)]
            {
                DoSaveWorkspace();
                if (saved)
                    saved();
            });
    }

    bool EngineCore::RestoreWorkspace(std::string name)
    {
        return m_thread.Post([this, name = std::move(name)] { DoRestoreWorkspace(name); });
    }

    void EngineCore::DoSaveWorkspace()
    {
        if (!m_state || !m_state->tracker || !m_state->host || m_options.customizationFolder.empty())
            return;
        const auto path = m_options.customizationFolder / L"workspaces.json";
        Customization::WorkspacesDocument document;
        if (const auto text = Settings::ReadTextFile(path))
        {
            if (auto parsed = Settings::ParseJson(*text))
                document = Customization::ParseWorkspaces(*parsed.value);
        }
        auto& actions        = m_state->host->Actions();
        const std::string id = document.UnusedName();
        auto workspace       = CaptureWorkspace(
            id,
            Common::ToUtf8(
                Common::Localization::Format(Common::Localization::Tr("workspace.defaultName", L"Workspace {0}"),
                                             {Common::ToUtf16(id.substr(id.find('-') + 1))})),
            m_state->tracker->Snapshot(),
            [&actions](HWND hwnd, RECT& frame) { return actions.NormalFrame(hwnd, frame); },
            [this](const WindowModel::WindowInfo& window, Customization::WorkspaceWindow& saved)
            {
                // Empty unless tabs.saveAddresses is on.
                if (m_state->extension)
                    saved.tabs = m_state->extension->Addresses(window.hwnd);
                if (!saved.tabs.empty())
                    saved.browser = Common::ToUtf8(window.exePath);
            });
        const auto count = workspace.windows.size();
        document.workspaces.push_back(std::move(workspace));
        std::string error;
        if (!Settings::WriteTextFileAtomic(path, Settings::DumpJson(Customization::WorkspacesToJson(document)), &error))
        {
            ATP_LOG_WARN("Couldn't save workspaces.json: {}", error);
            return;
        }
        ATP_LOG_INFO("Saved {} windows as {}", count, id);
        // The settings-folder watcher reloads the file too; this makes the command work at once.
        m_options.workspaces = document.workspaces;
        CompileKeymap();
        if (m_state->switcher)
            m_state->switcher->SetKeymap(m_keymap);
        m_input.SetBindings(m_keymap->Global());
    }

    void EngineCore::DoRestoreWorkspace(const std::string& name)
    {
        if (!m_state || !m_state->tracker || !m_state->host)
            return;
        const auto found = std::find_if(m_options.workspaces.begin(), m_options.workspaces.end(),
                                        [&](const Customization::Workspace& w) { return w.name == name; });
        if (found == m_options.workspaces.end())
        {
            ATP_LOG_WARN("No workspace called {}", name);
            return;
        }
        EndRestore(); // a new restore replaces one still waiting
        const auto windows = m_state->tracker->Snapshot();
        const auto plan    = PlanRestore(*found, windows);
        auto& actions      = m_state->host->Actions();
        for (const auto& move : plan.moves)
        {
            const auto& saved = found->windows[move.saved];
            actions.Place(move.window, FrameOf(saved), StateOf(saved));
        }
        std::set<std::string> started;
        for (const auto index : plan.launches)
        {
            // One start per app: apps that reopen several windows by themselves (browsers) would
            // otherwise open too many; the rest are placed as they appear.
            const auto& app = found->windows[index].app;
            // A browser window saved with its tabs opens them, in a window of its own.
            if (const std::wstring tabs = TabArguments(found->windows[index]); !tabs.empty())
            {
                Common::OpenAsUser(Common::ToUtf16(found->windows[index].browser), tabs);
                started.insert(app);
                continue;
            }
            if (started.insert(app).second)
                LaunchApp(Common::ToUtf16(app));
        }
        ATP_LOG_INFO("Restoring {}: {} moved, {} to start", name, plan.moves.size(), plan.launches.size());
        if (plan.launches.empty())
            return;
        m_restore =
            std::make_unique<PendingRestore>(*found, plan.launches, windows, Clock::now() + m_options.workspaceTimeout);
        m_restoreTimer =
            SetTimer(nullptr, 0, static_cast<UINT>(std::max<long long>(m_options.workspaceTimeout.count(), 1)),
                     &EngineCore::RestoreTimerProc);
    }

    // The window list changed while a restore waits: place the new windows of the apps it started.
    void EngineCore::OnRestoreWindows()
    {
        if (!m_restore || !m_state || !m_state->tracker || !m_state->host)
            return;
        auto& actions = m_state->host->Actions();
        for (const auto& window : m_state->tracker->Snapshot())
        {
            if (const auto saved = m_restore->Claim(window))
            {
                const auto& place = m_restore->Workspace().windows[*saved];
                actions.Place(window.hwnd, FrameOf(place), StateOf(place));
            }
        }
        if (m_restore->Done())
            EndRestore();
    }

    void EngineCore::EndRestore()
    {
        if (m_restoreTimer)
        {
            KillTimer(nullptr, m_restoreTimer);
            m_restoreTimer = 0;
        }
        m_restore.reset();
    }

    void CALLBACK EngineCore::RestoreTimerProc(HWND, UINT, UINT_PTR id, DWORD)
    {
        EngineCore* engine = s_active.load();
        if (!engine || id != engine->m_restoreTimer)
            return;
        ATP_LOG_INFO("Stopped waiting for a workspace's apps");
        engine->EndRestore();
    }

    void EngineCore::RegisterPresetCommands()
    {
        for (const auto& workspace : m_options.workspaces)
        {
            const auto index = Input::RegisterWorkspaceCommand(m_registry, workspace.name, workspace.displayName);
            if (index == Input::kNoCommand)
                continue;
            m_registry.SetHandler(index, [this, name = workspace.name](const Input::CommandContext&)
                                  { DoRestoreWorkspace(name); });
        }
        // Positions that were removed stay registered (ids can't go away) but do nothing.
        for (std::size_t i = 0; i < m_registry.Count(); ++i)
        {
            const auto index = static_cast<Input::CommandIndex>(i);
            if (Input::PlaceTarget(m_registry.Info(index).id))
                m_registry.SetHandler(index, nullptr);
        }
        for (const auto& position : m_options.positions)
        {
            const auto index = Input::RegisterPlaceCommand(m_registry, position.name);
            if (index != Input::kNoCommand)
                m_registry.SetHandler(index,
                                      [this, position](const Input::CommandContext&)
                                      {
                                          if (m_state && m_state->switcher)
                                              m_state->switcher->PlaceSelected(position);
                                      });
        }
        for (const auto& preset : m_options.presets)
        {
            const auto index = Input::RegisterPresetCommand(m_registry, preset.name, preset.displayName);
            if (index == Input::kNoCommand)
                continue;
            m_registry.SetHandler(index,
                                  [this, name = preset.name](const Input::CommandContext&)
                                  {
                                      if (m_state && m_state->switcher)
                                          m_state->switcher->OpenPreset(name);
                                  });
        }
    }

    // Each preset's own layout and theme, loaded like the main ones. A preset without either uses
    // the main one (null here).
    void EngineCore::LoadPresetLooks()
    {
        std::vector<Settings::ValidationIssue> issues;
        m_presetLooks.clear();
        const Customization::Catalog catalog(m_options.customizationFolder);
        for (const auto& preset : m_options.presets)
        {
            PresetLook look;
            look.preset = preset;
            if (!preset.theme.empty())
            {
                auto resolved = Customization::ResolveTheme(catalog.LoadTheme(preset.theme, &issues),
                                                            m_options.darkMode.value_or(AppsUseDarkMode()),
                                                            Customization::QuerySystemColors());
                Customization::ScaleTypography(resolved.typography,
                                               TextScaleFactor() * std::clamp(m_options.textScale, 0.8, 2.0));
                if (!m_options.safeMode)
                {
                    Win32MediaProbe probe;
                    resolved.background =
                        Customization::ResolveBackground(resolved.backgroundSpec, resolved, &probe, issues);
                }
                look.theme = std::make_shared<const Customization::ResolvedTheme>(std::move(resolved));
            }
            const auto& theme = look.theme ? *look.theme : *m_theme;
            if (!preset.layout.empty())
            {
                auto layout = catalog.LoadLayout(preset.layout, &issues);
                if (m_options.safeMode)
                    layout.previews.quality = Customization::PreviewQuality::Icon;
                if (m_options.previewScale != 1.0)
                    Customization::ApplyCardScale(layout, m_options.previewScale);
                if (theme.shape.spacingScale != 1.0)
                    Customization::ApplySpacingScale(layout, theme.shape.spacingScale);
                // The layout's own background goes with the theme it's drawn with.
                if (!m_options.safeMode && layout.background && !theme.layoutBackgrounds.contains(layout.name))
                {
                    auto withBackground = theme;
                    Win32MediaProbe probe;
                    withBackground.layoutBackgrounds[layout.name] =
                        Customization::ResolveBackground(*layout.background, withBackground, &probe, issues);
                    look.theme = std::make_shared<const Customization::ResolvedTheme>(std::move(withBackground));
                }
                look.layout = std::make_shared<const Customization::LayoutDefinition>(std::move(layout));
            }
            m_presetLooks.push_back(std::move(look));
        }
        NoteIssues(IssueSource::Presets, std::move(issues));
    }

    bool EngineCore::SetPresets(std::vector<Customization::SwitcherPreset> presets)
    {
        return m_thread.Post(
            [this, presets = std::move(presets)]
            {
                if (presets == m_options.presets)
                    return;
                m_options.presets = presets;
                LoadPresetLooks();
                CompileKeymap();
                if (m_state && m_state->switcher)
                {
                    m_state->switcher->SetPresets(m_presetLooks);
                    m_state->switcher->SetKeymap(m_keymap);
                }
                m_input.SetBindings(m_keymap->Global());
                ATP_LOG_INFO("{} switcher presets", m_options.presets.size());
            });
    }

    void EngineCore::CompileKeymap()
    {
        Input::Keymap keymap = m_options.keymap;
        if (m_options.winTab)
            Input::AddWinTab(keymap);
        m_keymapProblems.clear();
        RegisterPresetCommands();
        Input::RegisterAppCommands(m_registry, keymap);
        for (const auto& binding : keymap.bindings)
        {
            if (const auto monitor = Input::NumberTarget(binding.command, Input::kMoveToMonitorPrefix))
            {
                if (const auto index = m_registry.Find(binding.command))
                    m_registry.SetHandler(*index,
                                          [this, number = *monitor](const Input::CommandContext&)
                                          {
                                              if (m_state && m_state->switcher)
                                                  m_state->switcher->MoveSelectedToMonitor(number);
                                          });
                continue;
            }
            if (const auto desktop = Input::NumberTarget(binding.command, Input::kDesktopGotoPrefix))
            {
                if (const auto index = m_registry.Find(binding.command))
                    m_registry.SetHandler(*index, [this, number = *desktop](const Input::CommandContext&)
                                          { GoToDesktop(number); });
                continue;
            }
            if (const auto profile = Input::ProfileSetTarget(binding.command))
            {
                if (const auto index = m_registry.Find(binding.command))
                    m_registry.SetHandler(*index, [this, name = *profile](const Input::CommandContext&)
                                          { RequestProfile(name); });
                continue;
            }
            if (Input::PluginRunTarget(binding.command))
            {
                if (const auto index = m_registry.Find(binding.command))
                    m_registry.SetHandler(*index, [this, id = binding.command](const Input::CommandContext&)
                                          { RunPluginAction(id); });
                continue;
            }
            const auto target = Input::AppFocusTarget(binding.command);
            const auto index  = target ? m_registry.Find(binding.command) : std::nullopt;
            if (index)
            {
                m_registry.SetHandler(*index, [this, app = Common::ToUtf16(*target)](const Input::CommandContext&)
                                      { FocusApp(app); });
            }
        }
        m_keymap = std::make_shared<const Input::CompiledKeymap>(
            Input::CompiledKeymap::Compile(keymap, m_registry, &m_keymapProblems));
        for (const auto& problem : m_keymapProblems)
        {
            ATP_LOG_WARN("Keymap: {}", problem.message);
        }
    }

    // desktop.goto:<n>: Windows' own Ctrl+Win+Left/Right, once per step.
    void EngineCore::GoToDesktop(int number)
    {
        if (!m_state || !m_state->host)
            return;
        int current         = 0;
        const auto desktops = m_state->host->PaletteDesktops(current);
        if (current <= 0 || number > static_cast<int>(desktops.size()))
        {
            ATP_LOG_INFO("No desktop {} to go to", number);
            return;
        }
        m_state->host->GoToDesktop(current, number);
    }

    void EngineCore::FocusApp(const std::wstring& appKey)
    {
        if (!m_state || !m_state->tracker || !m_state->host)
        {
            return;
        }
        const AppFocusChoice choice = ChooseAppWindow(m_state->tracker->Snapshot(), appKey);
        if (choice.window)
        {
            m_state->host->Activate(choice.window);
        }
        else if (choice.launch)
        {
            LaunchApp(appKey);
        }
    }

    bool EngineCore::ReloadRules()
    {
        return m_thread.Post(
            [this]
            {
                if (m_options.safeMode)
                {
                    return;
                }
                std::vector<Settings::ValidationIssue> issues;
                m_rules = AppRules::Load(m_options.customizationFolder, &issues);
                NoteIssues(IssueSource::Rules, std::move(issues));
                ApplyRules();
            });
    }

    void EngineCore::ApplyRules()
    {
        if (m_state && m_state->switcher)
        {
            m_state->switcher->SetRules(m_rules);
        }
        if (m_state && m_state->tracker)
        {
            m_state->tracker->RulesChanged();
        }
        SendExclusions();
    }

    void EngineCore::SendExclusions()
    {
        auto excluded = m_settingsExclusions;
        excluded.insert(excluded.end(), m_rules->PassAltTabProcesses().begin(), m_rules->PassAltTabProcesses().end());
        m_input.SetExcludedProcesses(std::move(excluded));
    }

    bool EngineCore::SetBehaviour(const Options& options)
    {
        return m_thread.Post(
            [this, switcher = options.switcher, eligibility = options.eligibility,
             excluded = options.input.excludedProcesses, fullscreen = options.input.passThroughFullscreen,
             fastKey = options.input.fastSearchKey, winTab = options.winTab, positions = options.positions,
             siteIcons = options.siteIcons, saveAddresses = options.saveAddresses]
            {
                m_options.siteIcons     = siteIcons;
                m_options.saveAddresses = saveAddresses;
                if (m_state && m_state->extension)
                    m_state->extension->SetOptions(siteIcons, saveAddresses);
                if (m_state && m_state->switcher)
                    m_state->switcher->SetBehaviour(switcher);
                if (m_options.winTab != winTab || m_options.positions != positions)
                {
                    m_options.winTab    = winTab;
                    m_options.positions = positions;
                    CompileKeymap();
                    if (m_state && m_state->switcher)
                        m_state->switcher->SetKeymap(m_keymap);
                    m_input.SetBindings(m_keymap->Global());
                }
                m_options.eligibility.includeShellCloaked = eligibility.includeShellCloaked;
                m_options.eligibility.includeUntitled     = eligibility.includeUntitled;
                if (m_state && m_state->tracker)
                    m_state->tracker->SetEligibility(m_options.eligibility);
                m_settingsExclusions = excluded;
                SendExclusions();
                m_input.SetPassThroughFullscreen(fullscreen);
                m_input.SetFastSearch(fastKey,
                                      m_registry.Find(Input::CommandIds::FastSearch).value_or(Input::kNoCommand));
            });
    }

    void EngineCore::OnSystemEvent(SystemEvent event)
    {
        const SystemEventPlan plan = PlanFor(event);
        if (plan.resetKeys || plan.reinstallHooks)
        {
            m_input.Recover(plan.reinstallHooks);
        }
        m_thread.Post(
            [this, plan]
            {
                if (plan.closeSwitcher && m_state && m_state->switcher)
                {
                    if (const auto cancel = m_registry.Find(Input::CommandIds::Cancel))
                    {
                        m_state->switcher->Execute(*cancel, Clock::now(), -1);
                    }
                    m_input.SetSwitcherOpen(false);
                }
                if (plan.rescanWindows && m_state && m_state->tracker)
                {
                    m_state->tracker->Rescan();
                }
                if (plan.refreshMonitors)
                {
                    m_input.SetMonitors(MonitorRects());
                    if (m_state && m_state->switcher)
                    {
                        m_state->switcher->InvalidateGeometry();
                    }
                }
            });
    }

    void EngineCore::SetMouseTriggers(Input::MouseTriggers triggers)
    {
        const auto sticky = m_registry.Find(Input::CommandIds::OpenSticky);
        m_input.SetMouseTriggers(triggers, sticky ? *sticky : Input::kNoCommand);
    }

    void EngineCore::SetDeviceInput(const Input::DeviceInput::Options& options)
    {
        m_devices.SetOptions(options);
    }

    std::vector<Input::ScreenRect> EngineCore::MonitorRects()
    {
        std::vector<Input::ScreenRect> rects;
        EnumDisplayMonitors(
            nullptr, nullptr,
            [](HMONITOR, HDC, LPRECT rect, LPARAM data) -> BOOL
            {
                reinterpret_cast<std::vector<Input::ScreenRect>*>(data)->push_back(
                    {rect->left, rect->top, rect->right, rect->bottom});
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&rects));
        return rects;
    }

    void EngineCore::StartRecording(RecordCallback onChord)
    {
        {
            std::lock_guard lock(m_recordMutex);
            m_onRecord = std::move(onChord);
        }
        m_input.SetRecording(true);
    }

    void EngineCore::StopRecording()
    {
        m_input.SetRecording(false);
        std::lock_guard lock(m_recordMutex);
        m_onRecord = nullptr;
    }

    bool EngineCore::ReloadKeymap(std::string keymapName)
    {
        return m_thread.Post(
            [this, keymapName = std::move(keymapName)]
            {
                if (keymapName.empty())
                {
                    return;
                }
                std::vector<Settings::ValidationIssue> issues;
                const Customization::Catalog catalog(m_options.customizationFolder);
                m_options.keymapName = keymapName;
                m_options.keymap     = catalog.LoadKeymap(keymapName, &issues);
                NoteIssues(IssueSource::Keymap, std::move(issues));
                CompileKeymap();
                if (m_state && m_state->switcher)
                {
                    m_state->switcher->SetKeymap(m_keymap);
                }
                m_input.SetBindings(m_keymap->Global());
                ATP_LOG_INFO("Reloaded keymap \"{}\" ({} global, {} while open)", m_options.keymap.name,
                             m_keymap->Global().size(), m_keymap->WhileOpen().size());
            });
    }

    bool EngineCore::PostCanvasMove(int entry, Customization::Rect fraction)
    {
        return m_thread.Post(
            [this, entry, fraction]
            {
                if (!m_state || !m_state->switcher || !m_state->host)
                {
                    return;
                }
                const auto snapshot = m_state->switcher->Snapshot();
                if (entry < 0 || static_cast<std::size_t>(entry) >= snapshot->entries.size())
                {
                    return;
                }
                m_state->host->Canvas().Set(AppKey(snapshot->entries[static_cast<std::size_t>(entry)].window),
                                            fraction);
                m_state->switcher->InvalidateGeometry();
            });
    }

    bool EngineCore::PostMoveToMonitor(int entry, int number)
    {
        return m_thread.Post(
            [this, entry, number]
            {
                if (m_state && m_state->switcher)
                    m_state->switcher->MoveEntryToMonitor(entry, number, Clock::now());
            });
    }

    bool EngineCore::PostDisplayChanged()
    {
        return m_thread.Post(
            [this]
            {
                m_input.SetMonitors(MonitorRects()); // hot corners and edges follow the new layout
                if (m_state && m_state->switcher)
                {
                    m_state->switcher->InvalidateGeometry();
                }
            });
    }

    bool EngineCore::PostSearchText(std::wstring text)
    {
        return m_thread.Post(
            [this, text = std::move(text)]() mutable
            {
                if (m_state && m_state->switcher)
                {
                    m_state->switcher->SetSearchText(std::move(text), Clock::now());
                }
            });
    }

    bool EngineCore::Pause()
    {
        return m_input.Pause();
    }

    bool EngineCore::Resume()
    {
        return m_input.Resume();
    }
}
