#pragma once

#include <cstdint>
#include <vector>

namespace AltTabPlus::Input
{
    // Optional ways to open the switcher with the mouse.
    struct MouseTriggers
    {
        enum class Corner : std::uint8_t
        {
            None,
            TopLeft,
            TopRight,
            BottomLeft,
            BottomRight,
        };
        enum class Edge : std::uint8_t
        {
            None,
            Top,
            Bottom,
            Left,
            Right,
        };
        enum class Button : std::uint8_t
        {
            None,
            Back,    // XBUTTON1
            Forward, // XBUTTON2
        };
        Corner corner = Corner::None;
        Edge edge     = Edge::None;
        Button button = Button::None;

        bool Any() const noexcept { return corner != Corner::None || edge != Edge::None || button != Button::None; }
        bool operator==(const MouseTriggers&) const = default;
    };

    struct ScreenRect
    {
        int left = 0, top = 0, right = 0, bottom = 0; // right/bottom exclusive, like RECT
    };

    struct MouseHookEvent
    {
        enum class Kind : std::uint8_t
        {
            Move,
            ButtonDown,
            ButtonUp,
            Other,
        };
        Kind kind = Kind::Move;
        int x = 0, y = 0;
        MouseTriggers::Button button = MouseTriggers::Button::None; // for ButtonDown/Up
        bool injected                = false;
    };

    struct MouseDecision
    {
        bool swallow = false; // keep the button press from the app under the pointer
        bool fire    = false; // open the switcher
    };

    // Every decision of the mouse hook, pure and fast (it runs on every mouse move).
    //  - A corner or edge counts only on the outside of the desktop (where the pointer can't go
    //    further: not between two monitors) and only after kPushEvents moves in a row there,
    //    so passing through (e.g. to a maximised window's close button) doesn't fire. It fires
    //    once, then re-arms when the pointer leaves the spot.
    //  - The trigger button's press and release are swallowed; the press fires.
    //  - Injected input never fires anything.
    class MouseTriggerFilter
    {
    public:
        static constexpr int kPushEvents = 4;
        static constexpr int kCornerSize = 3; // px from the corner that count

        void SetTriggers(const MouseTriggers& triggers) noexcept { m_triggers = triggers; }
        void SetMonitors(std::vector<ScreenRect> monitors) { m_monitors = std::move(monitors); }
        const MouseTriggers& Triggers() const noexcept { return m_triggers; }

        MouseDecision Process(const MouseHookEvent& event);

    private:
        bool AtCorner(int x, int y) const noexcept;
        bool AtEdge(int x, int y) const noexcept;
        bool OnAnyMonitor(int x, int y) const noexcept;
        const ScreenRect* MonitorAt(int x, int y) const noexcept;

        MouseTriggers m_triggers;
        std::vector<ScreenRect> m_monitors;
        int m_pushes      = 0;
        bool m_fired      = false; // fired at this spot; re-armed when the pointer leaves it
        bool m_buttonDown = false;
    };
}
