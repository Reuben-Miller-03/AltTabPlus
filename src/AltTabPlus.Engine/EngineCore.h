#pragma once

#include <Windows.h>

#include <atomic>
#include <filesystem>
#include <functional>
#include <map>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "AltTabPlus.Common/MessageThread.h"
#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Input/DeviceInput.h"
#include "AltTabPlus.Input/InputSystem.h"
#include "AltTabPlus.Input/Keymap.h"
#include "AltTabPlus.WindowModel/Eligibility.h"
#include "AltTabPlus.Integrations/Tabs.h"
#include "AppRules.h"
#include "Diagnostics.h"
#include "StateSnapshot.h"
#include "SystemEvents.h"
#include "Switcher.h"
#include "WorkspaceRestore.h"

namespace AltTabPlus::Engine
{
    // The engine: an "Engine" thread that owns all switcher state.
    // Its systems start in dependency order: Input (the keyboard hook on its own thread),
    // Windows (window tracker + WinEvent hooks on the engine thread) and Switcher. The UI
    // reads state through snapshots and acts through commands; it never touches engine state.
    //
    // Only one Engine can run at a time (the keyboard hook is process-wide).
    class EngineCore
    {
    public:
        struct Options
        {
            Input::InputSystem::Options input;
            Input::Keymap keymap = Input::DefaultWindowsKeymap();
            // Customisation, loaded through Customization::Catalog from
            // the built-ins or `<customizationFolder>/themes|layouts|keymaps`. An empty
            // keymapName uses `keymap` above; unknown names fall back to the defaults.
            std::filesystem::path customizationFolder;
            std::string layoutName = "grid";
            std::string portraitLayoutName; // "" = the same layout on portrait monitors
            // A profile's monitorOverrides: the layout for monitors whose name matches (wildcards).
            struct MonitorLayout
            {
                std::wstring monitor;
                std::string layout;
            };
            std::vector<MonitorLayout> monitorLayouts;
            Input::DeviceInput::Options devices;   // swipes and controllers that open the switcher
            bool siteIcons     = true;             // tabs.siteIcons: ask the browser extension for sites' icons
            bool saveAddresses = false;            // tabs.saveAddresses: workspaces keep browser tabs
            bool winTab        = false;            // Win+Tab opens the switcher too (input.winTab)
            std::vector<CustomPosition> positions; // windows.positions
            double textScale              = 1.0;   // appearance.textScale, on top of Windows' text size
            double previewScale           = 1.0;   // appearance.previewScale
            std::string themeName         = "windows-default";
            std::string paletteLayoutName = "search-list"; // the command palette's list
            std::string keymapName;
            std::optional<bool> darkMode; // light/dark override; empty = follow Windows
            SwitcherOptions switcher;
            WindowModel::EligibilityOptions eligibility;
            // Tab sources to read (TabSourceInfo ids, e.g. "edge"); tabs also need switcher.tabMode.
            std::vector<std::string> tabSources;
            // Safe mode (SafeMode.h): no per-app rules and no live previews, whatever the files say.
            bool safeMode = false;
            // Recently closed windows are kept in history.json too (history.persist), not just in memory.
            bool persistHistory = false;
            // Switcher presets from presets.json, each opened by its command.
            std::vector<Customization::SwitcherPreset> presets;
            // Workspaces from workspaces.json, each restored by its command.
            std::vector<Customization::Workspace> workspaces;
            // How long a restore waits for the apps it started.
            std::chrono::milliseconds workspaceTimeout{15000};
            // Where search-history.json and history.json go (empty: nothing is saved).
            std::filesystem::path localDataFolder;
            // Integration tests only: list this process's own windows too.
            bool includeOwnWindows = false;
        };

        EngineCore();
        ~EngineCore();

        EngineCore(const EngineCore&)            = delete;
        EngineCore& operator=(const EngineCore&) = delete;

        // Starts the engine thread and its systems. Returns false if a required system failed.
        bool Start(Options options);
        void Stop();
        bool IsRunning() const noexcept { return m_running.load(); }

        // The newest snapshot. Safe from any thread.
        SnapshotPtr Latest() const { return m_latest.load(); }

        // Observers run on the engine thread after every change; keep them quick (e.g. post to
        // the UI thread). Returns an id for RemoveObserver. Safe from any thread.
        using SnapshotObserver = std::function<void(const SnapshotPtr&)>;
        int AddObserver(SnapshotObserver observer);
        void RemoveObserver(int id);

        // Runs a command by id (e.g. "window.close") on the engine thread. Safe from any thread.
        // `target` aims it at one entry of the latest snapshot (a mouse click); -1 = the selection.
        bool PostCommand(std::string_view commandId, int target = -1);

        // Every command (names for menus and the cheat sheet). Lookups are safe from any thread;
        // the engine adds direct app shortcuts to it when a keymap loads.
        const Input::CommandRegistry& Commands() const noexcept { return m_registry; }

        // The user dragged or resized a card on the Canvas layout: remember where that app goes
        // (as fractions of the canvas) and lay out again. Safe from any thread.
        bool PostCanvasMove(int entry, Customization::Rect fraction);

        // The user dragged a card onto another monitor's overlay (per-monitor layouts): move that
        // entry's window to monitor `number` (1-based, reading order). Safe from any thread.
        bool PostMoveToMonitor(int entry, int number);

        // Monitors were added, removed, resized, rotated or rescaled: lay the overlay out again.
        // Safe from any thread.
        bool PostDisplayChanged();

        // The overlay's search box changed (text input mode). Safe from any thread.
        bool PostSearchText(std::wstring text);

        // The UI's overlay window, so focus moving to it doesn't cancel the switcher.
        void SetOverlayWindow(HWND hwnd) noexcept { m_overlay.store(hwnd); }

        // Shortcut recorder. While recording, key presses don't act (not even Alt+Tab or Win+E);
        // each one is reported as the chord it makes (`finished` false), then once every key is up
        // again the last chord is reported with `finished` true. `onChord` runs on the engine
        // thread. Recording stops by itself after 20 s without a key. Safe from any thread.
        using RecordCallback = std::function<void(const Input::KeyChord& chord, bool finished)>;
        void StartRecording(RecordCallback onChord);
        void StopRecording();

        // Hand Alt+Tab back to Windows and take it again (the hook is really removed).
        bool Pause();
        bool Resume();
        bool IsPaused() const noexcept { return m_input.IsPaused(); }

        // Loads the layout and theme again (after their files, settings.json or Windows' colours
        // changed) and resolves the theme for the current light/dark mode and accent colour. Runs
        // on the engine thread; the next snapshot carries the result. Safe from any thread.
        bool ReloadAppearance(std::string layoutName, std::string themeName, std::optional<bool> darkMode,
                              std::string portraitLayoutName = {});
        // Per-monitor layouts from the active profile; applied by the next ReloadAppearance.
        // Safe from any thread.
        bool SetMonitorLayouts(std::vector<Options::MonitorLayout> layouts);
        // Text and card sizes (appearance.textScale / previewScale); applied by the next
        // ReloadAppearance. Safe from any thread.
        bool SetSizes(double textScale, double previewScale);

        // Loads the named keymap again (after it or settings.json changed) and hands its global
        // chords to the keyboard hook. Safe from any thread; runs on the engine thread.
        bool ReloadKeymap(std::string keymapName);

        // Reads rules.json again (per-app rules: hide, always show, pass Alt+Tab through, names,
        // icons, tints, groups, pins, positions) and applies it. Safe from any thread.
        bool ReloadRules();

        // The settings that nothing else here reloads: show delay, sticky timeout, hint keys, this
        // monitor only, which windows are listed, and the apps and full-screen games that keep
        // Windows' Alt+Tab. Safe from any thread.
        bool SetBehaviour(const Options& options);

        // Search, sort and history settings changed. Safe from any thread.
        bool SetListOptions(SwitcherOptions::SearchOptions search, SortMode sort, bool showClosed, bool persistHistory);
        // Forget learned searches and app frequencies (Settings > Search). Safe from any thread.
        bool ClearSearchMemory();
        // Forget the recently closed windows, in memory and in history.json. Safe from any thread.
        bool ClearHistory();
        // presets.json changed: registers the presets' commands, loads their layouts and themes
        // and compiles the keymap again (bindings to a new preset start working). Any thread.
        bool SetPresets(std::vector<Customization::SwitcherPreset> presets);
        // workspaces.json changed: registers each workspace's restore command. Any thread.
        bool SetWorkspaces(std::vector<Customization::Workspace> workspaces);
        // Saves the open windows as a new workspace in workspaces.json ("workspace.save"). Any thread.
        // `saved` runs on the engine thread once workspaces.json is written (or the save failed).
        bool SaveWorkspace(std::function<void()> saved = {});
        // Puts a workspace's windows back: moves the open ones, starts the missing apps and places
        // their windows as they appear, for up to Options::workspaceTimeout. Any thread.
        bool RestoreWorkspace(std::string name);

        // Tabs settings changed (mode, how many recent tabs, which apps). Starts or stops the
        // Integrations thread as needed: with tabs off, none runs. Safe from any thread.
        bool SetTabOptions(SwitcherOptions::TabMode mode, int recentTabs, std::chrono::milliseconds springLoad,
                           std::vector<std::string> sources);
        // Whether the Integrations thread is running (for tests). Engine thread or after Stop.
        bool TabsRunning() const;
        // Diagnostics. Both run on the engine thread; safe from any thread.
        // Every visible or cloaked top-level window and why it is or isn't in the switcher.
        std::future<std::vector<WindowDiagnosis>> DiagnoseWindows();
        // The windows the switcher would list now, in MRU order with rules applied (names, accents,
        // pins), for the layout designer's "Your windows" preview. Tabs aren't included. Runs on
        // the engine thread; safe from any thread; empty if the engine isn't running.
        std::future<std::vector<SwitcherEntry>> CurrentEntries();
        // The engine's side of the Diagnostics page: hooks, keymap, layout and theme, rules,
        // monitors, desktops, tabs. Empty if the engine doesn't answer within `timeout`.
        Settings::Json DiagnosticsJson(std::chrono::milliseconds timeout = std::chrono::seconds(2));

        // How each app's tab reading is doing, for Settings > Search & tabs. Safe from any thread.
        std::vector<Integrations::TabSourceStatus> TabStatus() const;

        // What profile.next / profile.set:<name> do: the app chooses the profile ("" = next one,
        // "auto" = automatic). Called on the engine thread; post to your own. Safe from any thread.
        void SetProfileHandler(std::function<void(const std::string& profile)> handler);

        // Last-frame previews of minimised windows: the engine says when a listed window's picture
        // is worth keeping (it just lost the foreground or is starting to minimise) and when it
        // can go (closed). The UI owns the pictures. Runs on the engine thread: never block.
        enum class PictureEvent
        {
            Keep,
            Forget,
        };
        using PictureHandler = std::function<void(HWND window, PictureEvent event)>;
        void SetPictureHandler(PictureHandler handler); // any thread
        // Asks for a picture of every open window again (the oldest first, as at the start).
        void RequestPictures(); // any thread
        // The text read off a window's picture (setting search.fields.screenText). In memory only;
        // dropped with the window or the setting. Any thread.
        void SetScreenText(HWND window, std::wstring text);

        // ---- Automation and plugins (Automation.h) ----
        // Brings a window the switcher lists to the front; false if it isn't listed (or the
        // engine isn't running). Runs on the engine thread; safe from any thread.
        std::future<bool> ActivateWindow(HWND window);
        // Called on the engine thread when a window the switcher lists comes to the front
        // (rules applied to the entry). Never block in it; post to your own thread.
        using ForegroundHandler = std::function<void(const SwitcherEntry& entry)>;
        void SetForegroundHandler(ForegroundHandler handler); // any thread
        // A connected plugin's action: registers its plugin.run: command (the first name given
        // stays the command's name in Settings until restart) and lists it in the palette until
        // removed. A removed action's command stays registered (bindings keep it) but does
        // nothing until the plugin offers it again. Safe from any thread.
        bool AddPluginAction(std::string commandId, std::wstring name, std::wstring plugin, std::string description);
        bool RemovePluginAction(std::string commandId);
        // What running a plugin.run: command does: `window` is the listed window the user is in
        // (null if none). Called on the engine thread; post to your own.
        using PluginActionHandler = std::function<void(const std::string& commandId, const SwitcherEntry* window)>;
        void SetPluginActionHandler(PluginActionHandler handler); // any thread

        // Hot corner / screen edge / mouse button triggers changed. Safe from any thread.
        void SetMouseTriggers(Input::MouseTriggers triggers);
        // Touchpad, touch screen and controller. From the thread that calls Start and Stop.
        void SetDeviceInput(const Input::DeviceInput::Options& options);

        // Lock, sleep, session switch, display or DWM change (SystemEvents.h). Safe from any thread.
        void OnSystemEvent(SystemEvent event);

        // Problems in the layout, theme, preset, keymap and rule files as last loaded (a reload
        // replaces its own). Safe from any thread.
        std::vector<Settings::ValidationIssue> CustomizationIssues() const;

    private:
        class Host;
        class InputSystemNode;
        class WindowsSystemNode;
        class SwitcherSystemNode;

        static void CALLBACK TickTimerProc(HWND, UINT, UINT_PTR, DWORD);
        static void CALLBACK RestoreTimerProc(HWND, UINT, UINT_PTR, DWORD);
        void ScheduleTick(std::chrono::milliseconds delay);
        bool ScheduleFineTick(std::chrono::milliseconds delay);
        void CancelTick();
        void DrainInput();
        void LoadAppearance(); // sets m_layout and m_theme, notes and logs their problems
        // Registers m_options.keymap's direct app shortcuts and compiles it into m_keymap; its
        // problems go to m_keymapProblems and the log.
        void CompileKeymap();
        enum class IssueSource
        {
            Appearance,
            Presets,
            Keymap,
            Rules,
        };
        // Logs a file's problems and keeps them, instead of the ones found the last time.
        void NoteIssues(IssueSource source, std::vector<Settings::ValidationIssue> issues);
        void SendExclusions();                     // engine thread: the apps that keep Alt+Tab, from settings and rules
        void FocusApp(const std::wstring& appKey); // engine thread
        void ApplyRules();                         // engine thread: hand m_rules to everyone
        void ApplyTabs();                          // engine thread: start/stop the Integrations thread
        AudioService* Audio();                     // null when it can't start
        void OnTabsRead(HWND window, Integrations::TabReadResult result, bool justUsed); // engine thread
        void StopTabs();                                           // engine thread: tabs and the extension bridge
        void UpdateBrowserHost(bool on);                           // engine thread
        void OnExtensionChanged(const std::vector<HWND>& windows); // engine thread
        void NoteForeground(HWND window);
        void GoToDesktop(int number);                               // engine thread
        void LoadPresetLooks();                                     // engine thread
        void RegisterPresetCommands();                              // engine thread
        void DoSaveWorkspace();                                     // engine thread
        void DoRestoreWorkspace(const std::string& name);           // engine thread
        void OnRestoreWindows();                                    // engine thread
        void EndRestore();                                          // engine thread
        void OnWindowClosed(const WindowModel::WindowInfo& window); // engine thread
        void SaveHistory();                                         // engine thread
        void UpdateTabStatus(); // engine thread: refresh m_tabStatus                                                //
                                // engine thread
        static std::vector<Input::ScreenRect> MonitorRects();
        void PublishSnapshot(const SnapshotPtr& snapshot);

        Options m_options;
        Common::MessageThread m_thread{"Engine"};
        std::atomic<bool> m_running{false};
        std::atomic<HWND> m_overlay{nullptr};

        Input::CommandRegistry m_registry;
        std::shared_ptr<const Input::CompiledKeymap> m_keymap;
        std::shared_ptr<const AppRules> m_rules;            // engine thread (and Start)
        std::vector<std::wstring> m_settingsExclusions;     // from settings.json, before rules add theirs
        std::vector<Input::KeymapProblem> m_keymapProblems; // engine thread (and Start)
        std::shared_ptr<const Customization::LayoutDefinition> m_layout;
        std::shared_ptr<const Customization::LayoutDefinition> m_portraitLayout; // null = none
        // Per-monitor layouts (Options::monitorLayouts), loaded.
        std::vector<std::pair<std::wstring, std::shared_ptr<const Customization::LayoutDefinition>>> m_monitorLayouts;
        std::vector<PresetLook> m_presetLooks; // the switcher presets with their layouts and themes
        std::shared_ptr<const Customization::LayoutDefinition> m_paletteLayout; // the command palette's
        std::shared_ptr<const Customization::ResolvedTheme> m_theme;
        mutable std::mutex m_issuesMutex;
        std::map<IssueSource, std::vector<Settings::ValidationIssue>> m_issues;
        Input::InputSystem m_input;
        Input::DeviceInput m_devices;

        // Engine-thread state, created in Start.
        struct State;
        std::unique_ptr<State> m_state;
        UINT_PTR m_tickTimer = 0;
        // The show delay's timer: SetTimer counts in steps of 15.6 ms and is late on top.
        HANDLE m_fineTimer         = nullptr;
        PTP_WAIT m_fineWait        = nullptr;
        std::uint32_t m_fineNumber = 0; // a tick already posted for an older schedule is dropped
        std::atomic<std::uint32_t> m_fineArmed{0};
        UINT_PTR m_restoreTimer = 0;
        std::unique_ptr<PendingRestore> m_restore; // a workspace waiting for apps it started

        std::atomic<std::shared_ptr<const StateSnapshot>> m_latest;
        std::mutex m_recordMutex;
        RecordCallback m_onRecord;
        Input::KeyChord m_lastRecorded; // engine thread
        mutable std::mutex m_tabStatusMutex;
        std::vector<Integrations::TabSourceStatus> m_tabStatus;
        std::mutex m_profileMutex;
        std::function<void(const std::string&)> m_onProfile;
        std::mutex m_pictureMutex;
        PictureHandler m_onPicture;
        void NotePicture(HWND window, PictureEvent event); // engine thread
        void NoteAllPictures();
        std::mutex m_automationMutex;
        ForegroundHandler m_onForeground;
        PluginActionHandler m_onPluginAction;
        std::map<std::string, PaletteAction> m_pluginActions;        // engine thread: offered now
        void RunPluginAction(const std::string& commandId);          // engine thread
        void NoteForegroundForAutomation(HWND window);               // engine thread
        std::optional<SwitcherEntry> ListedEntry(HWND window) const; // engine thread: rules applied
        void RequestProfile(const std::string& profile);
        std::mutex m_observersMutex;
        std::vector<std::pair<int, SnapshotObserver>> m_observers;
        int m_nextObserverId = 1;

        inline static std::atomic<EngineCore*> s_active{nullptr};
    };
}
