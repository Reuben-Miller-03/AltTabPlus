#pragma once

#include "WindowSystem.h"

namespace AltTabPlus::WindowModel
{
    // The real IWindowSystem. Stateless; safe to use from any thread, though the window model
    // only uses it from the engine thread. Calls never send messages to other apps' windows,
    // so a hung app can't stall them.
    class Win32WindowSystem final : public IWindowSystem
    {
    public:
        std::vector<HWND> TopLevelWindows() override;
        bool Exists(HWND hwnd) override;
        bool IsTopLevel(HWND hwnd) override;
        bool IsVisible(HWND hwnd) override;
        bool IsEnabled(HWND hwnd) override;
        DWORD CloakFlags(HWND hwnd) override;
        LONG_PTR ExStyle(HWND hwnd) override;
        HWND Owner(HWND hwnd) override;
        HWND LastActivePopup(HWND hwnd) override;
        HWND FindChild(HWND parent, std::wstring_view className) override;
        std::wstring Title(HWND hwnd) override;
        std::wstring ClassName(HWND hwnd) override;
        std::wstring AppUserModelId(HWND hwnd) override;
        DWORD ProcessId(HWND hwnd) override;
        HWND Foreground() override;
        bool IsMinimized(HWND hwnd) override;
        bool IsMaximized(HWND hwnd) override;
        bool IsHung(HWND hwnd) override;
        HMONITOR Monitor(HWND hwnd) override;
        RECT Bounds(HWND hwnd) override;
        RECT MonitorBounds(HMONITOR monitor) override;
        ProcessInfo QueryProcess(DWORD processId) override;
    };
}
