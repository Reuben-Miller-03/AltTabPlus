#pragma once

#include <Windows.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "AltTabPlus.WindowModel/WindowSystem.h"

namespace AltTabPlus::Tests
{
    // An in-memory window tree for unit tests.
    struct FakeWindow
    {
        std::wstring title     = L"Window";
        std::wstring className = L"FakeWindowClass";
        DWORD pid              = 100;
        bool visible           = true;
        bool enabled           = true;
        DWORD cloak            = 0;
        LONG_PTR exStyle       = 0;
        HWND owner             = nullptr;
        HWND parent            = nullptr; // set for child windows
        HWND lastActivePopup   = nullptr; // nullptr = itself
        std::wstring aumid;
        bool minimized   = false;
        bool maximized   = false;
        bool hung        = false;
        HMONITOR monitor = reinterpret_cast<HMONITOR>(static_cast<std::uintptr_t>(1));
        RECT bounds      = {100, 100, 900, 700};
    };

    class FakeWindowSystem : public WindowModel::IWindowSystem
    {
    public:
        // Adds a window on top of the z-order and returns its handle.
        HWND Add(FakeWindow window)
        {
            const HWND hwnd = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(m_next++ * 16));
            m_windows[hwnd] = std::move(window);
            if (!m_windows[hwnd].parent)
            {
                m_zOrder.insert(m_zOrder.begin(), hwnd);
            }
            return hwnd;
        }

        FakeWindow& Get(HWND hwnd)
        {
            auto found = m_windows.find(hwnd);
            if (found == m_windows.end())
            {
                throw std::out_of_range("no such fake window");
            }
            return found->second;
        }

        void Remove(HWND hwnd)
        {
            m_windows.erase(hwnd);
            m_zOrder.erase(std::remove(m_zOrder.begin(), m_zOrder.end(), hwnd), m_zOrder.end());
            if (m_foreground == hwnd)
            {
                m_foreground = nullptr;
            }
        }

        void BringToTop(HWND hwnd)
        {
            m_zOrder.erase(std::remove(m_zOrder.begin(), m_zOrder.end(), hwnd), m_zOrder.end());
            m_zOrder.insert(m_zOrder.begin(), hwnd);
        }

        void SetForeground(HWND hwnd)
        {
            m_foreground = hwnd;
            if (hwnd)
            {
                BringToTop(hwnd);
            }
        }

        void SetProcess(DWORD pid, WindowModel::ProcessInfo info) { m_processes[pid] = std::move(info); }
        int ProcessQueries() const noexcept { return m_processQueries; }

        // IWindowSystem
        std::vector<HWND> TopLevelWindows() override { return m_zOrder; }
        bool Exists(HWND hwnd) override { return m_windows.count(hwnd) != 0; }
        bool IsTopLevel(HWND hwnd) override { return Exists(hwnd) && Get(hwnd).parent == nullptr; }
        bool IsVisible(HWND hwnd) override { return Exists(hwnd) && Get(hwnd).visible; }
        bool IsEnabled(HWND hwnd) override { return Exists(hwnd) && Get(hwnd).enabled; }
        DWORD CloakFlags(HWND hwnd) override { return Exists(hwnd) ? Get(hwnd).cloak : 0; }
        LONG_PTR ExStyle(HWND hwnd) override { return Exists(hwnd) ? Get(hwnd).exStyle : 0; }
        HWND Owner(HWND hwnd) override { return Exists(hwnd) ? Get(hwnd).owner : nullptr; }
        HWND LastActivePopup(HWND hwnd) override
        {
            if (!Exists(hwnd))
            {
                return nullptr;
            }
            HWND popup = Get(hwnd).lastActivePopup;
            return popup ? popup : hwnd;
        }
        HWND FindChild(HWND parent, std::wstring_view className) override
        {
            for (auto& [hwnd, window] : m_windows)
            {
                if (window.parent == parent && window.className == className)
                {
                    return hwnd;
                }
            }
            return nullptr;
        }
        std::wstring Title(HWND hwnd) override { return Exists(hwnd) ? Get(hwnd).title : L""; }
        std::wstring ClassName(HWND hwnd) override { return Exists(hwnd) ? Get(hwnd).className : L""; }
        std::wstring AppUserModelId(HWND hwnd) override { return Exists(hwnd) ? Get(hwnd).aumid : L""; }
        DWORD ProcessId(HWND hwnd) override { return Exists(hwnd) ? Get(hwnd).pid : 0; }
        HWND Foreground() override { return m_foreground; }
        bool IsMinimized(HWND hwnd) override { return Exists(hwnd) && Get(hwnd).minimized; }
        bool IsMaximized(HWND hwnd) override { return Exists(hwnd) && Get(hwnd).maximized; }
        bool IsHung(HWND hwnd) override { return Exists(hwnd) && Get(hwnd).hung; }
        HMONITOR Monitor(HWND hwnd) override { return Exists(hwnd) ? Get(hwnd).monitor : nullptr; }
        RECT Bounds(HWND hwnd) override { return Exists(hwnd) ? Get(hwnd).bounds : RECT{}; }
        RECT MonitorBounds(HMONITOR) override { return RECT{0, 0, 1920, 1080}; }
        WindowModel::ProcessInfo QueryProcess(DWORD pid) override
        {
            ++m_processQueries;
            auto found = m_processes.find(pid);
            if (found != m_processes.end())
            {
                return found->second;
            }
            return {true, L"C:\\Apps\\app" + std::to_wstring(pid) + L".exe", false};
        }

    private:
        std::map<HWND, FakeWindow> m_windows;
        std::vector<HWND> m_zOrder;
        std::map<DWORD, WindowModel::ProcessInfo> m_processes;
        HWND m_foreground     = nullptr;
        std::uintptr_t m_next = 1;
        int m_processQueries  = 0;
    };
}
