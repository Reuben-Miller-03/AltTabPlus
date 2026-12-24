#include "MouseTriggers.h"

namespace AltTabPlus::Input
{
    const ScreenRect* MouseTriggerFilter::MonitorAt(int x, int y) const noexcept
    {
        for (const auto& monitor : m_monitors)
        {
            if (x >= monitor.left && x < monitor.right && y >= monitor.top && y < monitor.bottom)
                return &monitor;
        }
        return nullptr;
    }

    bool MouseTriggerFilter::OnAnyMonitor(int x, int y) const noexcept
    {
        return MonitorAt(x, y) != nullptr;
    }

    bool MouseTriggerFilter::AtCorner(int x, int y) const noexcept
    {
        const ScreenRect* monitor = MonitorAt(x, y);
        if (!monitor)
            return false;
        int cornerX = 0, cornerY = 0, outX = 0, outY = 0;
        switch (m_triggers.corner)
        {
        case MouseTriggers::Corner::TopLeft:
            cornerX = monitor->left, cornerY = monitor->top, outX = -1, outY = -1;
            break;
        case MouseTriggers::Corner::TopRight:
            cornerX = monitor->right - 1, cornerY = monitor->top, outX = 1, outY = -1;
            break;
        case MouseTriggers::Corner::BottomLeft:
            cornerX = monitor->left, cornerY = monitor->bottom - 1, outX = -1, outY = 1;
            break;
        case MouseTriggers::Corner::BottomRight:
            cornerX = monitor->right - 1, cornerY = monitor->bottom - 1, outX = 1, outY = 1;
            break;
        case MouseTriggers::Corner::None: return false;
        }
        const bool near = (x - cornerX) * outX >= -kCornerSize + 1 && (x - cornerX) * outX <= 0 &&
                          (y - cornerY) * outY >= -kCornerSize + 1 && (y - cornerY) * outY <= 0;
        // The outer corner of the desktop: nowhere to go beyond it, sideways or up/down.
        return near && !OnAnyMonitor(cornerX + outX, cornerY) && !OnAnyMonitor(cornerX, cornerY + outY);
    }

    bool MouseTriggerFilter::AtEdge(int x, int y) const noexcept
    {
        const ScreenRect* monitor = MonitorAt(x, y);
        if (!monitor)
            return false;
        switch (m_triggers.edge)
        {
        case MouseTriggers::Edge::Top:    return y == monitor->top && !OnAnyMonitor(x, y - 1);
        case MouseTriggers::Edge::Bottom: return y == monitor->bottom - 1 && !OnAnyMonitor(x, y + 1);
        case MouseTriggers::Edge::Left:   return x == monitor->left && !OnAnyMonitor(x - 1, y);
        case MouseTriggers::Edge::Right:  return x == monitor->right - 1 && !OnAnyMonitor(x + 1, y);
        case MouseTriggers::Edge::None:   return false;
        }
        return false;
    }

    MouseDecision MouseTriggerFilter::Process(const MouseHookEvent& event)
    {
        MouseDecision decision;
        if (event.injected)
            return decision;

        if ((event.kind == MouseHookEvent::Kind::ButtonDown || event.kind == MouseHookEvent::Kind::ButtonUp) &&
            m_triggers.button != MouseTriggers::Button::None && event.button == m_triggers.button)
        {
            if (event.kind == MouseHookEvent::Kind::ButtonDown)
            {
                m_buttonDown     = true;
                decision.swallow = true;
                decision.fire    = true;
            }
            else if (m_buttonDown)
            {
                m_buttonDown     = false;
                decision.swallow = true; // only if we swallowed its press
            }
            return decision;
        }

        if (event.kind != MouseHookEvent::Kind::Move)
            return decision;
        const bool atSpot = (m_triggers.corner != MouseTriggers::Corner::None && AtCorner(event.x, event.y)) ||
                            (m_triggers.edge != MouseTriggers::Edge::None && AtEdge(event.x, event.y));
        if (!atSpot)
        {
            m_pushes = 0;
            m_fired  = false;
            return decision;
        }
        if (!m_fired && ++m_pushes >= kPushEvents)
        {
            m_fired       = true;
            decision.fire = true;
        }
        return decision;
    }
}
