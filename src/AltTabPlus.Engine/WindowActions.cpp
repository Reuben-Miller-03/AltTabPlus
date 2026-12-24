#include "WindowActions.h"

#include <dwmapi.h>
#include <objbase.h>
#include <shldisp.h>
#include <shlobj.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>
#include <sstream>

#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.WindowModel/Desktops.h"

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace AltTabPlus::Engine
{
    namespace
    {
        LONG Width(const RECT& r) noexcept
        {
            return r.right - r.left;
        }
        LONG Height(const RECT& r) noexcept
        {
            return r.bottom - r.top;
        }

        struct MonitorEntry
        {
            HMONITOR handle;
            RECT work;
        };

        BOOL CALLBACK CollectMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM lParam)
        {
            MONITORINFO info{sizeof(MONITORINFO)};
            if (GetMonitorInfoW(monitor, &info))
            {
                reinterpret_cast<std::vector<MonitorEntry>*>(lParam)->push_back({monitor, info.rcWork});
            }
            return TRUE;
        }

        // Window coordinates differ between DPI-unaware and per-monitor-aware threads; do the
        // move per-monitor aware so every rectangle is in real pixels.
        struct PerMonitorDpiScope
        {
            DPI_AWARENESS_CONTEXT previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            ~PerMonitorDpiScope()
            {
                if (previous)
                {
                    SetThreadDpiAwarenessContext(previous);
                }
            }
        };
    }

    std::vector<std::size_t> MonitorOrder(const std::vector<RECT>& monitors)
    {
        std::vector<std::size_t> order(monitors.size());
        std::iota(order.begin(), order.end(), std::size_t{0});
        std::stable_sort(order.begin(), order.end(),
                         [&](std::size_t a, std::size_t b)
                         {
                             if (monitors[a].left != monitors[b].left)
                             {
                                 return monitors[a].left < monitors[b].left;
                             }
                             return monitors[a].top < monitors[b].top;
                         });
        return order;
    }

    std::optional<std::size_t> AdjacentMonitor(const std::vector<RECT>& monitors, std::size_t current,
                                               MonitorDirection direction)
    {
        if (monitors.size() < 2 || current >= monitors.size())
        {
            return std::nullopt;
        }
        const auto order    = MonitorOrder(monitors);
        const auto position = static_cast<std::size_t>(std::find(order.begin(), order.end(), current) - order.begin());
        const std::size_t count = order.size();
        const std::size_t next =
            direction == MonitorDirection::Next ? (position + 1) % count : (position + count - 1) % count;
        return order[next];
    }

    RECT MoveRectToWorkArea(const RECT& window, const RECT& from, const RECT& to)
    {
        const LONG width  = std::min(Width(window), Width(to));
        const LONG height = std::min(Height(window), Height(to));

        // Keep the centre at the same relative spot.
        const double relX = Width(from) > 0 ? ((window.left + window.right) / 2.0 - from.left) / Width(from) : 0.5;
        const double relY = Height(from) > 0 ? ((window.top + window.bottom) / 2.0 - from.top) / Height(from) : 0.5;
        LONG left         = static_cast<LONG>(to.left + relX * Width(to) - width / 2.0);
        LONG top          = static_cast<LONG>(to.top + relY * Height(to) - height / 2.0);

        left = std::clamp(left, to.left, to.right - width);
        top  = std::clamp(top, to.top, to.bottom - height);
        return RECT{left, top, left + width, top + height};
    }

    RECT ScaleRectToWorkArea(const RECT& window, const RECT& from, const RECT& to)
    {
        if (Width(from) <= 0 || Height(from) <= 0)
            return MoveRectToWorkArea(window, from, to);
        const double sx = static_cast<double>(Width(to)) / Width(from);
        const double sy = static_cast<double>(Height(to)) / Height(from);
        const auto map  = [](LONG v, LONG fromStart, LONG toStart, double scale)
        { return static_cast<LONG>(std::lround(toStart + (v - fromStart) * scale)); };
        RECT scaled       = {map(window.left, from.left, to.left, sx), map(window.top, from.top, to.top, sy),
                             map(window.right, from.left, to.left, sx), map(window.bottom, from.top, to.top, sy)};
        const LONG width  = std::min(Width(scaled), Width(to));
        const LONG height = std::min(Height(scaled), Height(to));
        const LONG left   = std::clamp(scaled.left, to.left, to.right - width);
        const LONG top    = std::clamp(scaled.top, to.top, to.bottom - height);
        return RECT{left, top, left + width, top + height};
    }

    RECT SnapRect(SnapTarget target, const RECT& work)
    {
        const LONG midX = work.left + Width(work) / 2;
        const LONG midY = work.top + Height(work) / 2;
        const LONG oneX = work.left + Width(work) / 3;
        const LONG twoX = work.left + Width(work) * 2 / 3;
        switch (target)
        {
        case SnapTarget::LeftHalf:       return {work.left, work.top, midX, work.bottom};
        case SnapTarget::RightHalf:      return {midX, work.top, work.right, work.bottom};
        case SnapTarget::TopHalf:        return {work.left, work.top, work.right, midY};
        case SnapTarget::BottomHalf:     return {work.left, midY, work.right, work.bottom};
        case SnapTarget::TopLeft:        return {work.left, work.top, midX, midY};
        case SnapTarget::TopRight:       return {midX, work.top, work.right, midY};
        case SnapTarget::BottomLeft:     return {work.left, midY, midX, work.bottom};
        case SnapTarget::BottomRight:    return {midX, midY, work.right, work.bottom};
        case SnapTarget::LeftThird:      return {work.left, work.top, oneX, work.bottom};
        case SnapTarget::CentreThird:    return {oneX, work.top, twoX, work.bottom};
        case SnapTarget::RightThird:     return {twoX, work.top, work.right, work.bottom};
        case SnapTarget::LeftTwoThirds:  return {work.left, work.top, twoX, work.bottom};
        case SnapTarget::RightTwoThirds: return {oneX, work.top, work.right, work.bottom};
        }
        return work;
    }

    std::optional<CustomPosition> ParsePosition(std::string_view text)
    {
        const auto equals = text.rfind('=');
        if (equals == std::string_view::npos)
            return std::nullopt;
        CustomPosition position;
        position.name = std::string(text.substr(0, equals));
        while (!position.name.empty() && position.name.back() == ' ')
            position.name.pop_back();
        position.name.erase(0, std::min(position.name.find_first_not_of(' '), position.name.size()));
        std::string numbers(text.substr(equals + 1));
        for (char& c : numbers)
        {
            if (c == ',' || c == '%')
                c = ' ';
        }
        std::istringstream in(numbers);
        double left = 0, top = 0, width = 0, height = 0;
        std::string rest;
        if (position.name.empty() || !(in >> left >> top >> width >> height) || (in >> rest))
            return std::nullopt;
        if (left < 0 || top < 0 || width < 5 || height < 5 || left + width > 100 || top + height > 100)
            return std::nullopt;
        position.x      = left / 100;
        position.y      = top / 100;
        position.width  = width / 100;
        position.height = height / 100;
        return position;
    }

    std::string FormatPosition(const CustomPosition& position)
    {
        const auto percent = [](double fraction) { return std::to_string(std::lround(fraction * 100)); };
        return position.name + " = " + percent(position.x) + " " + percent(position.y) + " " + percent(position.width) +
               " " + percent(position.height);
    }

    CustomPosition PositionFromDrag(std::string name, double x0, double y0, double x1, double y1)
    {
        static constexpr double kCells = 20; // 5 % each
        constexpr double kLeast        = 2;
        // The cells from `a` to `b`: where the first starts, and how many.
        const auto span = [](double a, double b)
        {
            const double from = std::clamp(std::floor(std::min(a, b) * kCells + 1e-9), 0.0, kCells - kLeast);
            const double to   = std::clamp(std::ceil(std::max(a, b) * kCells - 1e-9), from + kLeast, kCells);
            return std::pair{from / kCells, (to - from) / kCells};
        };
        const auto [x, width]  = span(x0, x1);
        const auto [y, height] = span(y0, y1);
        return {std::move(name), x, y, width, height};
    }

    RECT PositionRect(const CustomPosition& p, const RECT& work)
    {
        // Edges, not sizes, are rounded: positions that share an edge meet exactly.
        const auto x = [&](double at) { return work.left + std::lround(at * Width(work)); };
        const auto y = [&](double at) { return work.top + std::lround(at * Height(work)); };
        return {x(p.x), y(p.y), x(p.x + p.width), y(p.y + p.height)};
    }

    std::vector<RECT> TileRects(std::size_t count, const RECT& work)
    {
        std::vector<RECT> rects;
        if (count == 0)
            return rects;
        const bool portrait = Height(work) > Width(work);
        std::size_t rows    = 1;
        if (count <= 3)
            rows = portrait ? count : 1;
        else
            rows = static_cast<std::size_t>(std::lround(std::sqrt(static_cast<double>(count))));
        const std::size_t columns = (count + rows - 1) / rows;
        const auto part           = [](LONG from, LONG size, std::size_t i, std::size_t n)
        {
            return from + static_cast<LONG>(static_cast<long long>(size) * static_cast<long long>(i) /
                                            static_cast<long long>(n));
        };
        for (std::size_t i = 0; i < count; ++i)
        {
            const std::size_t row    = i / columns;
            const std::size_t inRow  = std::min(columns, count - row * columns);
            const std::size_t column = i % columns;
            rects.push_back({part(work.left, Width(work), column, inRow), part(work.top, Height(work), row, rows),
                             part(work.left, Width(work), column + 1, inRow),
                             part(work.top, Height(work), row + 1, rows)});
        }
        return rects;
    }

    RECT CentreRect(const RECT& window, const RECT& work)
    {
        const LONG width  = std::min(Width(window), Width(work));
        const LONG height = std::min(Height(window), Height(work));
        const LONG left   = work.left + (Width(work) - width) / 2;
        const LONG top    = work.top + (Height(work) - height) / 2;
        return RECT{left, top, left + width, top + height};
    }

    FrameInsets InsetsOf(const RECT& windowRect, const RECT& frame)
    {
        return {std::max(0L, frame.left - windowRect.left), std::max(0L, frame.top - windowRect.top),
                std::max(0L, windowRect.right - frame.right), std::max(0L, windowRect.bottom - frame.bottom)};
    }

    RECT WindowRectFor(const RECT& frame, const FrameInsets& insets)
    {
        return {frame.left - insets.left, frame.top - insets.top, frame.right + insets.right,
                frame.bottom + insets.bottom};
    }

    namespace
    {
        // rcNormalPosition is in "workspace" coordinates: offset by the primary monitor's taskbar
        // when it's on the left or top. The offset to screen coordinates.
        POINT WorkspaceOffset()
        {
            MONITORINFO primary{sizeof(MONITORINFO)};
            GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &primary);
            return {primary.rcWork.left - primary.rcMonitor.left, primary.rcWork.top - primary.rcMonitor.top};
        }

        RECT WorkAreaOf(HMONITOR monitor)
        {
            MONITORINFO info{sizeof(MONITORINFO)};
            GetMonitorInfoW(monitor, &info);
            return info.rcWork;
        }

        // The invisible borders of a maximised or minimised window can't be measured, so they're
        // what Windows gives a resizable window at that DPI (none on top).
        FrameInsets TypicalInsets(HWND hwnd)
        {
            const auto style = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
            if (!(style & WS_THICKFRAME))
                return {};
            const UINT dpi = GetDpiForWindow(hwnd);
            const LONG border =
                GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
            return {border, 0, border, border};
        }

        // The visible frame now, and the invisible borders around it.
        bool CurrentFrame(HWND hwnd, RECT& frame, FrameInsets& insets)
        {
            if (IsZoomed(hwnd) || IsIconic(hwnd))
            {
                WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
                if (!GetWindowPlacement(hwnd, &placement))
                    return false;
                const POINT offset = WorkspaceOffset();
                RECT normal        = placement.rcNormalPosition;
                OffsetRect(&normal, offset.x, offset.y);
                insets = TypicalInsets(hwnd);
                frame  = {normal.left + insets.left, normal.top + insets.top, normal.right - insets.right,
                          normal.bottom - insets.bottom};
                return true;
            }
            RECT window{};
            if (!GetWindowRect(hwnd, &window))
                return false;
            if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame))))
                frame = window;
            insets = InsetsOf(window, frame);
            return true;
        }
    }

    bool Win32WindowActions::PlaceFrame(HWND hwnd, const RECT& frame)
    {
        WINDOWPLACEMENT before{sizeof(WINDOWPLACEMENT)};
        RECT current{}, currentFrame{};
        FrameInsets insets;
        if (!GetWindowPlacement(hwnd, &before) || !GetWindowRect(hwnd, &current) ||
            !CurrentFrame(hwnd, currentFrame, insets))
            return false;
        const RECT target = WindowRectFor(frame, insets);
        if (IsZoomed(hwnd) || IsIconic(hwnd))
        {
            // One step: restore to the new normal rectangle, without activating.
            WINDOWPLACEMENT placement  = before;
            const POINT offset         = WorkspaceOffset();
            placement.rcNormalPosition = target;
            OffsetRect(&placement.rcNormalPosition, -offset.x, -offset.y);
            placement.showCmd = SW_SHOWNOACTIVATE;
            placement.flags   = 0;
            if (!SetWindowPlacement(hwnd, &placement))
                return false;
        }
        else
        {
            constexpr UINT kFlags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS;
            // Across monitors with different DPIs, the app resizes itself when it gets
            // WM_DPICHANGED: move first, then set the size, so ours wins.
            const HMONITOR from = MonitorFromRect(&current, MONITOR_DEFAULTTONEAREST);
            const HMONITOR to   = MonitorFromRect(&target, MONITOR_DEFAULTTONEAREST);
            if (from != to)
                SetWindowPos(hwnd, nullptr, target.left, target.top, 0, 0, kFlags | SWP_NOSIZE);
            if (!SetWindowPos(hwnd, nullptr, target.left, target.top, target.right - target.left,
                              target.bottom - target.top, kFlags))
            {
                ATP_LOG_WARN("Could not place window (error {})", GetLastError());
                return false;
            }
        }
        m_memory.Note(hwnd, current, before, target);
        return true;
    }

    bool Win32WindowActions::NormalFrame(HWND hwnd, RECT& frame)
    {
        FrameInsets insets;
        return IsWindow(hwnd) && CurrentFrame(hwnd, frame, insets);
    }

    bool Win32WindowActions::Place(HWND hwnd, const RECT& frame, WindowModel::WindowState state)
    {
        if (!IsWindow(hwnd) || !PlaceFrame(hwnd, frame))
            return false;
        // Queued behind the move (both go through the window's own thread), so it maximises
        // on the monitor it was just moved to.
        if (state == WindowModel::WindowState::Maximized)
            ShowWindowAsync(hwnd, SW_MAXIMIZE);
        else if (state == WindowModel::WindowState::Minimized)
            ShowWindowAsync(hwnd, SW_SHOWMINNOACTIVE);
        return true;
    }

    bool Win32WindowActions::Snap(HWND hwnd, SnapTarget target)
    {
        if (!IsWindow(hwnd))
            return false;
        const PerMonitorDpiScope dpi;
        return PlaceFrame(hwnd, SnapRect(target, WorkAreaOf(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST))));
    }

    void ToggleShowDesktop()
    {
        const auto work = [](PTP_CALLBACK_INSTANCE, void*)
        {
            const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            if (FAILED(init))
                return;
            {
                Microsoft::WRL::ComPtr<IShellDispatch4> shell;
                HRESULT result = CoCreateInstance(CLSID_Shell, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&shell));
                if (SUCCEEDED(result))
                    result = shell->ToggleDesktop();
                if (FAILED(result))
                    ATP_LOG_WARN("Could not show the desktop (0x{:08X})", static_cast<unsigned>(result));
            }
            CoUninitialize();
        };
        if (!TrySubmitThreadpoolCallback(work, nullptr, nullptr))
            ATP_LOG_WARN("Could not show the desktop (error {})", GetLastError());
    }

    bool Win32WindowActions::SnapTo(HWND hwnd, const CustomPosition& position)
    {
        if (!IsWindow(hwnd))
            return false;
        const PerMonitorDpiScope dpi;
        return PlaceFrame(hwnd, PositionRect(position, WorkAreaOf(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST))));
    }

    bool Win32WindowActions::Tile(const std::vector<HWND>& windows)
    {
        if (windows.empty())
            return false;
        const PerMonitorDpiScope dpi;
        const auto rects =
            TileRects(windows.size(), WorkAreaOf(MonitorFromWindow(windows.front(), MONITOR_DEFAULTTONEAREST)));
        bool all = true;
        for (std::size_t i = 0; i < windows.size(); ++i)
            all = IsWindow(windows[i]) && PlaceFrame(windows[i], rects[i]) && all;
        return all;
    }

    bool Win32WindowActions::StackBehind(HWND hwnd, HWND front)
    {
        if (!IsWindow(hwnd) || !IsWindow(front) || hwnd == front)
            return false;
        if (IsIconic(hwnd))
            ShowWindowAsync(hwnd, SW_SHOWNOACTIVATE);
        return SetWindowPos(hwnd, front, 0, 0, 0, 0,
                            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS) != FALSE;
    }

    bool Win32WindowActions::Centre(HWND hwnd)
    {
        if (!IsWindow(hwnd))
            return false;
        const PerMonitorDpiScope dpi;
        RECT frame{};
        FrameInsets insets;
        if (!CurrentFrame(hwnd, frame, insets))
            return false;
        return PlaceFrame(hwnd, CentreRect(frame, WorkAreaOf(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST))));
    }

    bool Win32WindowActions::RestorePlacement(HWND hwnd)
    {
        if (!IsWindow(hwnd))
            return false;
        const PerMonitorDpiScope dpi;
        auto before = m_memory.Take(hwnd);
        if (!before)
            return false;
        if (before->showCmd != SW_SHOWMAXIMIZED && before->showCmd != SW_SHOWMINIMIZED)
            before->showCmd = SW_SHOWNOACTIVATE;
        before->flags = 0;
        return SetWindowPlacement(hwnd, &*before) != FALSE;
    }

    bool Win32WindowActions::MoveToMonitorNumber(HWND hwnd, int number)
    {
        if (!IsWindow(hwnd))
            return false;
        const PerMonitorDpiScope dpi;
        const auto monitors = WindowModel::EnumerateMonitors();
        const auto target =
            std::find_if(monitors.begin(), monitors.end(), [number](const auto& m) { return m.number == number; });
        const HMONITOR here = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        if (target == monitors.end() || target->handle == here)
            return false;
        const RECT from = WorkAreaOf(here);
        if (IsZoomed(hwnd))
        {
            // Stays maximised, on the other monitor: move the normal rectangle and re-maximise.
            WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
            if (!GetWindowPlacement(hwnd, &placement))
                return false;
            const POINT offset = WorkspaceOffset();
            RECT normal        = placement.rcNormalPosition;
            OffsetRect(&normal, offset.x, offset.y);
            normal = ScaleRectToWorkArea(normal, from, target->work);
            OffsetRect(&normal, -offset.x, -offset.y);
            placement.rcNormalPosition = normal;
            placement.flags            = 0;
            return SetWindowPlacement(hwnd, &placement) != FALSE;
        }
        RECT frame{};
        FrameInsets insets;
        if (!CurrentFrame(hwnd, frame, insets))
            return false;
        return PlaceFrame(hwnd, ScaleRectToWorkArea(frame, from, target->work));
    }

    bool Win32WindowActions::ToggleTopmost(HWND hwnd)
    {
        if (!IsWindow(hwnd))
            return false;
        const bool topmost = (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
        return SetWindowPos(hwnd, topmost ? HWND_NOTOPMOST : HWND_TOPMOST, 0, 0, 0, 0,
                            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS) != FALSE;
    }

    bool Win32WindowActions::CopyToClipboard(const std::wstring& text)
    {
        // SetClipboardData needs the clipboard opened by a window (OpenClipboard(nullptr) makes it
        // fail), so a message-only window owns it for the moment. Plain text stays after it's gone.
        HWND owner = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
        if (!owner)
            return false;
        bool copied = false;
        if (OpenClipboard(owner))
        {
            EmptyClipboard();
            const std::size_t bytes = (text.size() + 1) * sizeof(wchar_t);
            if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes))
            {
                if (void* data = GlobalLock(memory))
                {
                    std::memcpy(data, text.c_str(), bytes);
                    GlobalUnlock(memory);
                    copied = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
                }
                if (!copied)
                    GlobalFree(memory);
            }
            CloseClipboard();
        }
        DestroyWindow(owner);
        return copied;
    }

    bool Win32WindowActions::ShowInExplorer(const std::wstring& path)
    {
        if (path.empty())
            return false;
        // SHOpenFolderAndSelectItems needs COM on this thread.
        const HRESULT com     = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        PIDLIST_ABSOLUTE item = nullptr;
        bool shown            = false;
        if (SUCCEEDED(SHParseDisplayName(path.c_str(), nullptr, &item, 0, nullptr)) && item)
        {
            shown = SUCCEEDED(SHOpenFolderAndSelectItems(item, 0, nullptr, 0));
            CoTaskMemFree(item);
        }
        if (SUCCEEDED(com))
            CoUninitialize();
        if (!shown)
            ATP_LOG_WARN("Could not show the file location");
        return shown;
    }

    bool Win32WindowActions::Close(HWND hwnd)
    {
        // Posted, not sent: a hung app can't block us. Same as clicking the title-bar X.
        return PostMessageW(hwnd, WM_SYSCOMMAND, SC_CLOSE, 0) != FALSE;
    }

    bool Win32WindowActions::Minimize(HWND hwnd)
    {
        return IsWindow(hwnd) && ShowWindowAsync(hwnd, SW_MINIMIZE) != FALSE;
    }

    bool Win32WindowActions::ToggleMaximize(HWND hwnd)
    {
        if (!IsWindow(hwnd))
        {
            return false;
        }
        return ShowWindowAsync(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE) != FALSE;
    }

    bool Win32WindowActions::MoveToMonitor(HWND hwnd, MonitorDirection direction)
    {
        if (!IsWindow(hwnd))
        {
            return false;
        }
        const PerMonitorDpiScope dpi;

        std::vector<MonitorEntry> monitors;
        EnumDisplayMonitors(nullptr, nullptr, &CollectMonitor, reinterpret_cast<LPARAM>(&monitors));
        std::vector<RECT> workAreas;
        std::size_t current      = 0;
        const HMONITOR onMonitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        for (std::size_t i = 0; i < monitors.size(); ++i)
        {
            workAreas.push_back(monitors[i].work);
            if (monitors[i].handle == onMonitor)
            {
                current = i;
            }
        }
        const auto target = AdjacentMonitor(workAreas, current, direction);
        if (!target)
        {
            return false; // only one monitor
        }

        WINDOWPLACEMENT placement{sizeof(WINDOWPLACEMENT)};
        if (!GetWindowPlacement(hwnd, &placement))
        {
            return false;
        }
        // rcNormalPosition is in "workspace" coordinates (offset by the primary monitor's
        // taskbar). The offset is the same for every rectangle, so convert, move, convert back.
        MONITORINFO primary{sizeof(MONITORINFO)};
        GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &primary);
        const LONG dx = primary.rcWork.left - primary.rcMonitor.left;
        const LONG dy = primary.rcWork.top - primary.rcMonitor.top;
        RECT normal   = placement.rcNormalPosition;
        OffsetRect(&normal, dx, dy);
        RECT moved = MoveRectToWorkArea(normal, workAreas[current], workAreas[*target]);
        OffsetRect(&moved, -dx, -dy);
        placement.rcNormalPosition = moved;

        // A maximised window re-maximises on the monitor that holds its normal rectangle.
        if (placement.showCmd != SW_SHOWMAXIMIZED && placement.showCmd != SW_SHOWMINIMIZED)
        {
            placement.showCmd = SW_SHOWNOACTIVATE;
        }
        if (!SetWindowPlacement(hwnd, &placement))
        {
            ATP_LOG_WARN("Could not move window to another monitor (error {})", GetLastError());
            return false;
        }
        return true;
    }

    bool Win32WindowActions::TerminateProcess(DWORD processId)
    {
        // Never ourselves, System Idle (0) or System (4).
        if (processId == 0 || processId == 4 || processId == GetCurrentProcessId())
        {
            return false;
        }
        HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, processId);
        if (!process)
        {
            ATP_LOG_WARN("Could not open process {} to end it (error {})", processId, GetLastError());
            return false;
        }
        const bool ended = ::TerminateProcess(process, 1) != FALSE;
        CloseHandle(process);
        return ended;
    }
}
