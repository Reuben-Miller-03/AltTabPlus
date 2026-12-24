#pragma once

#include <Windows.h>

#include <chrono>
#include <cstdint>
#include <string>

namespace AltTabPlus::WindowModel
{
    enum class WindowState : std::uint8_t
    {
        Normal,
        Minimized,
        Maximized,
    };

    // One switcher entry. Plain data, cheap to copy into snapshots.
    struct WindowInfo
    {
        HWND hwnd = nullptr;
        // The window that belongs to the app: the hosted CoreWindow for UWP frames, else hwnd.
        HWND appWindow = nullptr;

        std::wstring title;
        std::wstring className;
        DWORD processId = 0;
        std::wstring exePath;     // full path of the app's executable (empty if unreadable)
        std::wstring processName; // file name, e.g. L"notepad.exe"
        std::wstring appUserModelId;

        HMONITOR monitor  = nullptr;
        WindowState state = WindowState::Normal;
        DWORD cloakFlags  = 0;

        bool uwp        = false; // hosted in an ApplicationFrameWindow
        bool elevated   = false; // runs as administrator
        bool hung       = false; // not responding
        bool fullscreen = false; // covers its whole monitor
        bool topmost    = false; // always on top (WS_EX_TOPMOST)
        RECT bounds{};           // visible frame on screen, in physical pixels (for its shape in layouts)

        // Filled in when the switcher opens; 0 / empty when unknown.
        int monitorNumber = 0;    // 1-based, reading order
        std::wstring monitorName; // the monitor's model name ("DELL U2720Q"), when Windows says
        int desktopNumber = 0;    // 1-based virtual desktop, in Task View order
        std::wstring desktopName;
        bool onOtherDesktop = false; // not on the current virtual desktop

        // Activation order: higher = activated more recently. 0 = not activated since tracking began.
        std::uint64_t lastActivated = 0;
        std::chrono::steady_clock::time_point activatedAt{}; // when; epoch = not since tracking began

        // Key for the icon cache: the AUMID when there is one (packaged apps, or apps that set
        // one), otherwise the executable path.
        const std::wstring& IconKey() const noexcept { return appUserModelId.empty() ? exePath : appUserModelId; }
    };
}
