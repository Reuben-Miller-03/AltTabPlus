#pragma once

#include "AltTabPlus.Engine/SystemEvents.h"

#include <functional>
#include <string>
#include <utility>

namespace AltTabPlus::UI
{
    // The notification-area icon and its menu. Owns a hidden window on the UI thread (the WinUI
    // message loop pumps it). Re-adds the icon when Explorer restarts.
    class TrayIcon
    {
    public:
        struct Callbacks
        {
            std::function<bool()> isPaused;
            std::function<void()> togglePause;
            std::function<void()> openSettings;
            std::function<void()> openSettingsFolder;
            std::function<void()> quit;
            // Windows' light/dark mode, accent colour or high contrast changed.
            std::function<void()> systemColorsChanged;
            // Monitors were added, removed, resized or rescaled.
            std::function<void()> displayChanged;
            std::function<void()> powerChanged; // switched between battery and mains
            std::function<bool()> isSafeMode;
            std::function<void()> restartNormally;
            // Lock, unlock, sleep, resume, session switches and DWM restarts.
            std::function<void(::AltTabPlus::Engine::SystemEvent)> systemEvent;
            // Whether to offer "Restart as administrator", and doing it.
            std::function<bool()> canRestartElevated;
            std::function<void()> restartElevated;
            // A newer release's menu text ("" = none), and opening its page.
            std::function<std::wstring()> updateText;
            std::function<void()> openUpdate;
            // Profiles: their names, the chosen one ("" = automatic, with the active one shown),
            // and choosing one ("" = automatic).
            std::function<std::vector<std::string>()> profileNames;
            std::function<std::string()> chosenProfile;
            std::function<std::string()> activeProfile;
            std::function<void(const std::string&)> chooseProfile;
            // Workspaces: (name, display name) of each, saving the open
            // windows as a new one, and restoring one by name.
            std::function<std::vector<std::pair<std::string, std::string>>()> workspaces;
            std::function<void()> saveWorkspace;
            std::function<void(const std::string&)> restoreWorkspace;
        };

        explicit TrayIcon(Callbacks callbacks);
        ~TrayIcon();

        TrayIcon(const TrayIcon&)            = delete;
        TrayIcon& operator=(const TrayIcon&) = delete;

        bool IsVisible() const noexcept { return m_added; }
        // Updates the tooltip, e.g. "AltTabPlus (paused)".
        void SetTooltip(const std::wstring& text);
        // Shows a Windows notification; `clicked` runs if the user clicks it.
        void Notify(const std::wstring& title, const std::wstring& text, std::function<void()> clicked);

    private:
        static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam);
        LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);
        void Add();
        void ShowMenu();

        Callbacks m_callbacks;
        HWND m_window          = nullptr;
        HICON m_icon           = nullptr;
        bool m_ownsIcon        = false;
        bool m_added           = false;
        std::wstring m_tooltip = L"AltTab+";
        std::function<void()> m_notificationClicked;
        UINT m_taskbarCreated = 0;
    };
}
