#pragma once

#include <Windows.h>

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "AltTabPlus.WindowModel/WindowInfo.h"

namespace AltTabPlus::Engine
{
    enum class MonitorDirection
    {
        Previous,
        Next,
    };

    // Monitor indices sorted left to right, then top to bottom: the order "next monitor" follows.
    std::vector<std::size_t> MonitorOrder(const std::vector<RECT>& monitors);

    // The neighbouring monitor in MonitorOrder, wrapping around. Nothing with fewer than two monitors.
    std::optional<std::size_t> AdjacentMonitor(const std::vector<RECT>& monitors, std::size_t current,
                                               MonitorDirection direction);

    // Where a window lands when moved from one work area to another: same relative position
    // (by its centre), same size if it fits (shrunk if not), kept fully inside the target.
    RECT MoveRectToWorkArea(const RECT& window, const RECT& fromWorkArea, const RECT& toWorkArea);

    // Like MoveRectToWorkArea, but the size scales with the work area too
    // ("move to monitor N"): a window covering the left half of one monitor covers the left half
    // of the other, whatever their resolutions and DPIs.
    RECT ScaleRectToWorkArea(const RECT& window, const RECT& fromWorkArea, const RECT& toWorkArea);

    // Where the placement commands put a window, as the visible frame (physical pixels).
    enum class SnapTarget
    {
        LeftHalf,
        RightHalf,
        TopHalf,
        BottomHalf,
        TopLeft,
        TopRight,
        BottomLeft,
        BottomRight,
        LeftThird,
        CentreThird,
        RightThird,
        LeftTwoThirds,
        RightTwoThirds,
    };
    // The part of the work area a snap target covers. Odd pixels go to the right or bottom part,
    // so two halves always tile the work area exactly.
    RECT SnapRect(SnapTarget target, const RECT& workArea);
    // A position of the user's own (setting windows.positions), as fractions of the work area.
    struct CustomPosition
    {
        std::string name;
        double x = 0, y = 0, width = 1, height = 1;
        bool operator==(const CustomPosition&) const = default;
    };
    // "Reading = 20 0 60 100": a name, then left, top, width and height in percent of the
    // monitor. Nothing when it can't be read or doesn't fit on the monitor.
    std::optional<CustomPosition> ParsePosition(std::string_view text);
    // The text ParsePosition reads, in whole percent.
    std::string FormatPosition(const CustomPosition& position);
    // The position drawn by dragging from one corner to the other (fractions of the monitor, in
    // any direction, past its edges too), on a grid of 5 % and at least 10 % each way.
    CustomPosition PositionFromDrag(std::string name, double x0, double y0, double x1, double y1);
    RECT PositionRect(const CustomPosition& position, const RECT& workArea);
    // `count` windows arranged side by side: columns (rows on a portrait monitor) for up to three,
    // then a grid whose last row is stretched. They tile the work area exactly.
    std::vector<RECT> TileRects(std::size_t count, const RECT& workArea);
    // The same size (shrunk to fit), centred in the work area.
    RECT CentreRect(const RECT& window, const RECT& workArea);

    // Windows 10 and 11 draw most windows with invisible resize borders outside the visible frame
    // (DWMWA_EXTENDED_FRAME_BOUNDS); placing the window rectangle itself would leave gaps.
    struct FrameInsets
    {
        LONG left = 0, top = 0, right = 0, bottom = 0;
        bool operator==(const FrameInsets&) const = default;
    };
    FrameInsets InsetsOf(const RECT& windowRect, const RECT& visibleFrame); // never negative
    RECT WindowRectFor(const RECT& visibleFrame, const FrameInsets& insets);

    // "Restore previous placement": what a window looked like before the first placement command
    // of a run. Placing it again keeps the original; moving it by hand starts a new run. Bounded.
    template <typename Placement> class PlacementMemory
    {
    public:
        static constexpr std::size_t kCapacity = 64;
        // Before placing `hwnd` (now at `current`, which was `before` placement) at `placed`.
        void Note(HWND hwnd, const RECT& current, const Placement& before, const RECT& placed)
        {
            const auto found = m_items.find(hwnd);
            if (found == m_items.end() || !EqualRect(&found->second.placed, &current))
            {
                if (m_items.size() >= kCapacity && found == m_items.end())
                    m_items.erase(m_items.begin());
                m_items[hwnd] = {before, placed};
            }
            else
            {
                found->second.placed = placed;
            }
        }
        std::optional<Placement> Take(HWND hwnd)
        {
            const auto found = m_items.find(hwnd);
            if (found == m_items.end())
                return std::nullopt;
            Placement before = found->second.before;
            m_items.erase(found);
            return before;
        }

    private:
        struct Item
        {
            Placement before;
            RECT placed;
        };
        std::unordered_map<HWND, Item> m_items;
    };

    // Minimises everything to show the desktop, or brings it all back (Win+D). Returns at once: it
    // asks File Explorer, on a thread-pool thread.
    void ToggleShowDesktop();

    // Window actions behind an interface so the switcher can be tested with a fake.
    // All of them return quickly even if the target app is hung.
    class IWindowActions
    {
    public:
        virtual ~IWindowActions() = default;

        // Asks the window to close (like its title-bar X); the app may still ask to save.
        virtual bool Close(HWND hwnd)                                     = 0;
        virtual bool Minimize(HWND hwnd)                                  = 0;
        virtual bool ToggleMaximize(HWND hwnd)                            = 0;
        virtual bool MoveToMonitor(HWND hwnd, MonitorDirection direction) = 0;
        // Ends the process immediately (unsaved work is lost; the caller confirms first).
        virtual bool TerminateProcess(DWORD processId) = 0;

        // Placement, on the window's monitor's work area. Maximised and
        // minimised windows are restored first.
        virtual bool Snap(HWND hwnd, SnapTarget target)                = 0;
        virtual bool SnapTo(HWND hwnd, const CustomPosition& position) = 0;
        // Arranges the windows on the first one's monitor (TileRects).
        virtual bool Tile(const std::vector<HWND>& windows) = 0;
        // Puts the window just behind `front` without activating it (restored if minimised).
        virtual bool StackBehind(HWND hwnd, HWND front)         = 0;
        virtual bool Centre(HWND hwnd)                          = 0;
        virtual bool RestorePlacement(HWND hwnd)                = 0; // false: nothing to go back to
        virtual bool MoveToMonitorNumber(HWND hwnd, int number) = 0; // 1-based, reading order
        virtual bool ToggleTopmost(HWND hwnd)                   = 0;
        virtual bool CopyToClipboard(const std::wstring& text)  = 0;
        virtual bool ShowInExplorer(const std::wstring& path)   = 0; // a folder with the file selected

        // Workspaces. The visible frame the window has when restored
        // (for maximised and minimised windows, where it goes back to), in physical pixels.
        virtual bool NormalFrame(HWND hwnd, RECT& frame) = 0;
        // Puts the window's restored frame at `frame`, then maximises or minimises it as `state` says.
        virtual bool Place(HWND hwnd, const RECT& frame, WindowModel::WindowState state) = 0;
    };

    class Win32WindowActions final : public IWindowActions
    {
    public:
        bool Close(HWND hwnd) override;
        bool Minimize(HWND hwnd) override;
        bool ToggleMaximize(HWND hwnd) override;
        bool MoveToMonitor(HWND hwnd, MonitorDirection direction) override;
        bool TerminateProcess(DWORD processId) override;
        bool Snap(HWND hwnd, SnapTarget target) override;
        bool SnapTo(HWND hwnd, const CustomPosition& position) override;
        bool Tile(const std::vector<HWND>& windows) override;
        bool StackBehind(HWND hwnd, HWND front) override;
        bool Centre(HWND hwnd) override;
        bool RestorePlacement(HWND hwnd) override;
        bool MoveToMonitorNumber(HWND hwnd, int number) override;
        bool ToggleTopmost(HWND hwnd) override;
        bool CopyToClipboard(const std::wstring& text) override;
        bool ShowInExplorer(const std::wstring& path) override;
        bool NormalFrame(HWND hwnd, RECT& frame) override;
        bool Place(HWND hwnd, const RECT& frame, WindowModel::WindowState state) override;

    private:
        // Puts the window's visible frame at `frame` (physical pixels), noting where it was.
        bool PlaceFrame(HWND hwnd, const RECT& frame);
        PlacementMemory<WINDOWPLACEMENT> m_memory;
    };
}
