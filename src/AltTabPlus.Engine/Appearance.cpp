#include "Appearance.h"

#include <ShellScalingApi.h>

#pragma comment(lib, "shcore.lib")
#pragma comment(lib, "advapi32.lib")

namespace AltTabPlus::Engine
{
    double WindowAspect(const RECT& bounds) noexcept
    {
        const LONG width  = bounds.right - bounds.left;
        const LONG height = bounds.bottom - bounds.top;
        // Minimised windows sit at (-32000, -32000) with a tiny caption-only size.
        if (width < 100 || height < 100 || bounds.left <= -32000)
        {
            return 16.0 / 9.0;
        }
        return static_cast<double>(width) / height;
    }

    namespace
    {
        Customization::GeometryItem ItemFor(const SwitcherEntry& entry)
        {
            Customization::GeometryItem item;
            item.aspect = WindowAspect(entry.window.bounds);
            item.group  = entry.group;
            return item;
        }

        Customization::GeometryInput MonitorInput(const RECT& workArea, UINT dpi, POINT cursor, bool searchVisible)
        {
            const double scale = dpi > 0 ? dpi / 96.0 : 1.0;
            Customization::GeometryInput input;
            input.dpiScale = scale;
            input.workArea = {workArea.left / scale, workArea.top / scale, (workArea.right - workArea.left) / scale,
                              (workArea.bottom - workArea.top) / scale};
            input.cursorX  = cursor.x / scale;
            input.cursorY  = cursor.y / scale;
            input.searchVisible = searchVisible;
            return input;
        }
    }

    std::vector<Customization::MonitorPanelInput> PlanMonitorPanels(
        const std::vector<SwitcherEntry>& entries, int selected, const std::vector<WindowModel::MonitorInfo>& monitors,
        HMONITOR main, POINT cursor, bool searchVisible)
    {
        // The main monitor first, then the others in their order.
        std::vector<const WindowModel::MonitorInfo*> order;
        for (const auto& monitor : monitors)
        {
            if (monitor.handle == main)
                order.insert(order.begin(), &monitor);
            else
                order.push_back(&monitor);
        }
        const bool mainListed = !order.empty() && order.front()->handle == main;
        std::vector<Customization::MonitorPanelInput> panels(order.size() + (mainListed ? 0 : 1));
        const std::size_t first = mainListed ? 0 : 1; // panel of order[0]
        if (!mainListed)
        {
            // The switcher's monitor wasn't enumerated (it just went away): the first one stands in.
            panels[0].input = MonitorInput(RECT{0, 0, 1920, 1040}, 96, cursor, searchVisible);
            if (!order.empty())
                panels[0].input = MonitorInput(order.front()->work, order.front()->dpi, cursor, searchVisible);
        }
        for (std::size_t m = 0; m < order.size(); ++m)
        {
            auto& panel   = panels[first + m];
            panel.input   = MonitorInput(order[m]->work, order[m]->dpi, cursor, searchVisible && first + m == 0);
            panel.monitor = order[m]->number;
        }
        for (std::size_t i = 0; i < entries.size(); ++i)
        {
            const HMONITOR monitor = entries[i].IsWindowLike() ? entries[i].window.monitor : nullptr;
            std::size_t target     = 0;
            for (std::size_t m = 0; monitor && m < order.size(); ++m)
            {
                if (order[m]->handle == monitor)
                    target = first + m;
            }
            auto& panel = panels[target];
            if (static_cast<int>(i) == selected)
                panel.input.selected = static_cast<int>(panel.entries.size());
            panel.entries.push_back(static_cast<int>(i));
            panel.input.items.push_back(ItemFor(entries[i]));
        }
        // Monitors without windows show nothing (the main one always shows, for the search bar).
        std::vector<Customization::MonitorPanelInput> shown;
        for (std::size_t p = 0; p < panels.size(); ++p)
        {
            if (p == 0 || !panels[p].entries.empty())
                shown.push_back(std::move(panels[p]));
        }
        return shown;
    }

    Customization::GeometryInput MakeGeometryInput(const std::vector<SwitcherEntry>& entries, int selected,
                                                   const RECT& workArea, UINT dpi, POINT cursor, bool searchVisible)
    {
        Customization::GeometryInput input = MonitorInput(workArea, dpi, cursor, searchVisible);
        input.selected                     = selected;
        input.items.reserve(entries.size());
        for (const auto& entry : entries)
            input.items.push_back(ItemFor(entry));
        return input;
    }

    HMONITOR ChooseMonitor(Customization::MonitorRule rule)
    {
        switch (rule)
        {
        case Customization::MonitorRule::Cursor:
        {
            POINT cursor{};
            GetCursorPos(&cursor);
            return MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY);
        }
        case Customization::MonitorRule::Primary:    return MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
        case Customization::MonitorRule::Foreground:
        default:                                     return MonitorFromWindow(GetForegroundWindow(), MONITOR_DEFAULTTOPRIMARY);
        }
    }

    Customization::GeometryInput MeasureGeometryInput(const std::vector<SwitcherEntry>& entries, int selected,
                                                      bool searchVisible, Customization::MonitorRule rule)
    {
        HMONITOR monitor = ChooseMonitor(rule);
        MONITORINFO info{sizeof(info)};
        RECT workArea{0, 0, 1920, 1040};
        if (GetMonitorInfoW(monitor, &info))
        {
            workArea = info.rcWork;
        }
        UINT dpiX = 96, dpiY = 96;
        if (FAILED(GetDpiForMonitor(monitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)))
        {
            dpiX = 96;
        }
        POINT cursor{};
        GetCursorPos(&cursor);
        return MakeGeometryInput(entries, selected, workArea, dpiX, cursor, searchVisible);
    }

    double TextScaleFactor()
    {
        DWORD percent = 100, size = sizeof(percent);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Accessibility", L"TextScaleFactor", RRF_RT_REG_DWORD,
                         nullptr, &percent, &size) != ERROR_SUCCESS)
            return 1.0;
        return std::clamp(percent / 100.0, 1.0, 2.25);
    }

    bool AppsUseDarkMode()
    {
        DWORD value = 1;
        DWORD size  = sizeof(value);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                         L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
        {
            return false; // light is Windows' default
        }
        return value == 0;
    }
}
