#pragma once

#include "App.xaml.g.h"

#include <chrono>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>

#include "AltTabPlus.Customization/Profiles.h"
#include "AltTabPlus.Customization/Workspaces.h"

namespace AltTabPlus::Common
{
    class SingleInstance;
}
namespace AltTabPlus::Engine
{
    class EngineCore;
    class EngineAutomation;
}
namespace AltTabPlus::Thumbnails
{
    class WindowSnapshots;
}
namespace AltTabPlus::Settings
{
    class FileWatcher;
}
namespace AltTabPlus::UI
{
    class TrayIcon;
    class SettingsWindow;
    class FirstRunWindow;
}

namespace winrt::AltTabPlus_UI::implementation
{
    // The AltTabPlus app: a tray icon, the engine, and a hidden overlay window that appears
    // while switching. Startup order is fixed (log → tracing → crash handler → engine).
    struct App : AppT<App>
    {
        App();
        ~App();

        void OnLaunched(Microsoft::UI::Xaml::LaunchActivatedEventArgs const&);

    private:
        void TogglePause();
        void Quit();     // shuts down, then exits the app
        void Shutdown(); // unhook and release everything; safe to call twice
        void UpdateTooltip();
        fire_and_forget SettingsSnapshotAndQuit(std::wstring folder, int width, std::wstring theme);
        fire_and_forget DesignerSnapshotAndQuit(std::wstring path, bool panel);
        fire_and_forget PreviewSnapshotAndQuit(std::wstring path, int width);
        fire_and_forget SnapshotAndQuit(std::wstring path, std::wstring search, std::string commands, int frames);
        fire_and_forget BenchmarkAndQuit(std::wstring path, std::string layoutList);
        fire_and_forget SoakAndQuit(int minutes, std::wstring path);
        void ReloadSettings();
        void StartWatching();
        // Automatic profiles: check whether another profile should be active now (cheap) and
        // reload the settings if so; keep the time-of-day timer and foreground hook in step.
        void CheckProfile();
        void ChooseProfile(const std::string& name);
        void NextProfile();
        void ScheduleProfileChecks();
        static void CALLBACK OnForegroundChanged(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);
        void OpenSettings();
        void RestartNormally();
        bool RestartElevated();
        // Tells the user once per run that Windows' own Alt+Tab is in charge while an
        // administrator's window is in front, and offers the restart that fixes it.
        void CheckElevatedForeground();
        void SetAutomation(bool on);
        void SetScreenText(bool on);
        // `answer` (the About page's "Check now") makes it look even if the last check was recent.
        fire_and_forget CheckForUpdates(std::function<void(std::wstring)> answer = {});
        void ScheduleUpdateCheck(std::chrono::system_clock::duration wait);
        // Installs the downloaded update once nobody is using the PC, or now if they asked.
        void InstallUpdateWhenIdle();
        void InstallUpdate();

        Microsoft::UI::Xaml::Window m_overlay{nullptr};
        std::unique_ptr<::AltTabPlus::Common::SingleInstance> m_instance;
        std::unique_ptr<::AltTabPlus::Engine::EngineCore> m_engine;
        // The automation pipe (setting automation.enabled), attached to the engine while on.
        std::unique_ptr<::AltTabPlus::Engine::EngineAutomation> m_automation;
        // Pictures of windows for minimised previews: requested by the engine, drawn by the overlay.
        std::shared_ptr<::AltTabPlus::Thumbnails::WindowSnapshots> m_snapshots;
        std::unique_ptr<::AltTabPlus::UI::TrayIcon> m_tray;
        std::unique_ptr<::AltTabPlus::UI::SettingsWindow> m_settings;
        std::unique_ptr<::AltTabPlus::UI::FirstRunWindow> m_firstRun;
        std::unique_ptr<::AltTabPlus::Settings::FileWatcher> m_watcher;
        std::string m_activeProfile;
        std::string m_chosenProfile; // the "profiles.active" setting ("" = automatic)
        ::AltTabPlus::Customization::ProfilesDocument m_profiles;
        std::vector<::AltTabPlus::Customization::Workspace> m_workspaces;
        Microsoft::UI::Dispatching::DispatcherQueueTimer m_profileTimer{nullptr};
        HWINEVENTHOOK m_foregroundHook = nullptr;
        inline static App* s_app       = nullptr;
        bool m_safeMode                = false;
        bool m_adminNotice             = false; // still to be shown this run
        std::string m_updateTag;                // a newer release, if the check found one
        std::string m_updateUrl;
        std::filesystem::path m_updateFile; // downloaded and checked, ready to run
        Microsoft::UI::Dispatching::DispatcherQueueTimer m_updateTimer{nullptr};
        bool m_autoUpdate = true;
        int m_observer    = 0;
        bool m_started    = false;
        bool m_quitting   = false;
    };
}
