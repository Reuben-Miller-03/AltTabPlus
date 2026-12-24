#pragma once

#include <Windows.h>

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace AltTabPlus::WindowModel
{
    // ---- Monitors -----------------------------------------------------

    struct MonitorInfo
    {
        HMONITOR handle = nullptr;
        RECT bounds{};
        RECT work{}; // without the taskbar
        UINT dpi     = 96;
        bool primary = false;
        int number   = 0; // 1-based, left to right then top to bottom (like Settings > Display)
    };

    // Every monitor, numbered in reading order. Always current: call it when needed rather than
    // caching, so hot-plug, resolution, orientation and DPI changes are picked up.
    std::vector<MonitorInfo> EnumerateMonitors();

    // What a monitor is called: its model name ("DELL U3419W") and device path, from the
    // documented display-configuration API, for profiles that match a particular monitor.
    // Empty if Windows doesn't say (a remote session, a virtual display).
    std::vector<std::wstring> MonitorNames(HMONITOR monitor);
    std::vector<std::wstring> AllMonitorNames(); // every connected monitor's names

    // Reading-order numbers (1-based) for monitor rectangles, by their top-left corner.
    std::vector<int> NumberMonitors(std::span<const RECT> bounds);

    // ---- Virtual desktops ---------------------------------------------

    struct DesktopInfo
    {
        GUID id{};
        int number = 0;    // 1-based, in Task View order
        std::wstring name; // the user's name, or "Desktop N"
    };

    // Which desktop each window is on, and the desktops' order and names. This is the one place
    // that knows how: the documented IVirtualDesktopManager for a window's desktop, and Explorer's
    // registry values for the list, the current desktop and names. Nothing undocumented is
    // called, so an unknown Windows build degrades to "no desktop information" instead of
    // crashing. Engine thread (it initialises COM there).
    class IVirtualDesktops
    {
    public:
        virtual ~IVirtualDesktops()                        = default;
        virtual std::optional<GUID> DesktopOf(HWND window) = 0;
        virtual std::vector<DesktopInfo> Desktops()        = 0;
        virtual std::optional<GUID> Current()              = 0;
    };

    class Win32VirtualDesktops final : public IVirtualDesktops
    {
    public:
        Win32VirtualDesktops();
        ~Win32VirtualDesktops() override;

        std::optional<GUID> DesktopOf(HWND window) override;
        std::vector<DesktopInfo> Desktops() override;
        std::optional<GUID> Current() override;

    private:
        struct Impl;
        Impl* m_impl = nullptr;
    };

    // Explorer stores desktop ids as packed 16-byte GUIDs; anything left over is ignored.
    std::vector<GUID> ParseDesktopIds(std::span<const std::uint8_t> bytes);
    // "Desktop 3" when the user hasn't named it.
    std::wstring DesktopDisplayName(const std::wstring& name, int number);
}
