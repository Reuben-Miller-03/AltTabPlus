#pragma once

#include <Windows.h>

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "Tabs.h"

namespace AltTabPlus::Integrations
{
    // What the engine knows about each window's tabs, and their
    // most-recently-used order: the order in which each tab was seen selected while its window
    // was in use. Pure and single-threaded (engine thread).
    class TabStore
    {
    public:
        using Clock = std::chrono::steady_clock;

        struct Tab
        {
            HWND window = nullptr;
            TabInfo info;
            std::uint64_t lastUsed = 0; // 0 = never seen selected while its window was in use
        };

        // A window's tabs were read. `justUsed`: the user was just using the window (it lost the
        // foreground), so its selected tab is the most recently used one. A read for another
        // reason (the switcher opened) doesn't make its selected tab recent.
        void Update(HWND window, std::vector<TabInfo> tabs, bool justUsed, Clock::time_point now);
        // The window has no readable tabs (unsupported, or the read failed): forget them.
        void Clear(HWND window, Clock::time_point now);
        // Drop windows that are gone.
        void Retain(const std::vector<HWND>& windows);

        // Whether the window's list is missing or older than `maxAge`.
        bool Stale(HWND window, Clock::time_point now, std::chrono::seconds maxAge) const;
        bool Has(HWND window) const { return m_windows.count(window) != 0; }

        // The window's tabs other than its selected one (the window entry stands for that):
        // used ones newest first, then never-used ones in strip order.
        std::vector<Tab> OtherTabs(HWND window) const;
        // Up to `count` used tabs (not selected in their window) from these windows, newest first.
        std::vector<Tab> RecentTabs(const std::vector<HWND>& windows, std::size_t count) const;
        // Every tab of the window, in strip order.
        std::vector<Tab> AllTabs(HWND window) const;

    private:
        struct WindowTabs
        {
            std::vector<Tab> tabs;
            Clock::time_point readAt{};
        };
        std::map<HWND, WindowTabs> m_windows;
        std::uint64_t m_clock = 0;
    };
}
