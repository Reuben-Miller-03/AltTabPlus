#include "SystemEvents.h"

namespace AltTabPlus::Engine
{
    SystemEventPlan PlanFor(SystemEvent event) noexcept
    {
        SystemEventPlan plan;
        switch (event)
        {
        case SystemEvent::Locked:
        case SystemEvent::Suspending:
        case SystemEvent::Disconnected:
            // Win+L while Alt is held, closing the lid mid-switch: never come back to a switcher
            // still open or a key that's "held" forever.
            plan.closeSwitcher = true;
            plan.resetKeys     = true;
            break;
        case SystemEvent::Unlocked:
        case SystemEvent::Resumed:
        case SystemEvent::Connected:
            plan.closeSwitcher   = true;
            plan.resetKeys       = true;
            plan.reinstallHooks  = true;
            plan.rescanWindows   = true;
            plan.refreshMonitors = true; // e.g. undocked while asleep, or an RDP session's own monitors
            plan.dropThumbnails  = true;
            break;
        case SystemEvent::DisplayChanged: plan.refreshMonitors = true; break;
        case SystemEvent::CompositionChanged:
            plan.dropThumbnails = true;
            plan.closeSwitcher  = true; // its previews are gone; reopening rebuilds them
            break;
        }
        return plan;
    }
}
