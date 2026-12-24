#pragma once

#include <Windows.h>

#include <string>
#include <string_view>
#include <vector>

namespace AltTabPlus::WindowModel
{
    struct ProcessInfo
    {
        bool valid = false;          // false if the process couldn't be opened at all
        std::wstring exePath;        // full path, empty if unknown
        bool elevated = false;       // runs as administrator (or we couldn't read its token, which implies it)
        std::wstring appUserModelId; // packaged (UWP/MSIX) apps only
    };

    // Everything the window model asks Windows about windows and processes. Keeping it behind
    // an interface lets the eligibility, MRU and tracking logic run against fake window trees
    // in unit tests. Win32WindowSystem is the real implementation.
    class IWindowSystem
    {
    public:
        virtual ~IWindowSystem() = default;

        // Top-level windows, topmost first (EnumWindows order is z-order).
        virtual std::vector<HWND> TopLevelWindows() = 0;

        virtual bool Exists(HWND hwnd)      = 0;
        virtual bool IsTopLevel(HWND hwnd)  = 0; // not a child window
        virtual bool IsVisible(HWND hwnd)   = 0;
        virtual bool IsEnabled(HWND hwnd)   = 0;
        virtual DWORD CloakFlags(HWND hwnd) = 0; // DWMWA_CLOAKED; 0 = not cloaked
        virtual LONG_PTR ExStyle(HWND hwnd) = 0;

        virtual HWND Owner(HWND hwnd)           = 0; // GetWindow(GW_OWNER)
        virtual HWND LastActivePopup(HWND hwnd) = 0;
        // First direct child with this window class, or nullptr.
        virtual HWND FindChild(HWND parent, std::wstring_view className) = 0;

        virtual std::wstring Title(HWND hwnd)          = 0;
        virtual std::wstring ClassName(HWND hwnd)      = 0;
        virtual std::wstring AppUserModelId(HWND hwnd) = 0; // empty if the window has none
        virtual DWORD ProcessId(HWND hwnd)             = 0;

        virtual HWND Foreground()                    = 0;
        virtual bool IsMinimized(HWND hwnd)          = 0;
        virtual bool IsMaximized(HWND hwnd)          = 0;
        virtual bool IsHung(HWND hwnd)               = 0;
        virtual HMONITOR Monitor(HWND hwnd)          = 0;
        virtual RECT Bounds(HWND hwnd)               = 0;
        virtual RECT MonitorBounds(HMONITOR monitor) = 0;

        virtual ProcessInfo QueryProcess(DWORD processId) = 0;
    };

    // Window classes with special meaning.
    namespace WindowClasses
    {
        // UWP / packaged apps: a frame owned by ApplicationFrameHost.exe hosting the app's CoreWindow.
        inline constexpr std::wstring_view AppFrame   = L"ApplicationFrameWindow";
        inline constexpr std::wstring_view CoreWindow = L"Windows.UI.Core.CoreWindow";
    }
}
