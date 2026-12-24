#pragma once

namespace AltTabPlus::Engine
{
    // Things the system does around the app, from the UI's hidden
    // window: session changes (WM_WTSSESSION_CHANGE), power (WM_POWERBROADCAST), displays and
    // DWM restarts.
    enum class SystemEvent
    {
        Locked, // Win+L, or the lock screen came up
        Unlocked,
        Suspending, // sleep or hibernate
        Resumed,
        Disconnected,       // fast user switching away, or a Remote Desktop session ended
        Connected,          // back to this session (console or Remote Desktop)
        DisplayChanged,     // monitors added, removed or rearranged
        CompositionChanged, // DWM restarted: live thumbnails are gone
    };

    struct SystemEventPlan
    {
        bool closeSwitcher   = false; // nobody's at the keyboard any more
        bool resetKeys       = false; // key-ups were missed: forget what's held
        bool reinstallHooks  = false; // Windows may have dropped the hooks meanwhile
        bool rescanWindows   = false; // windows came and went without events reaching us
        bool refreshMonitors = false;
        bool dropThumbnails  = false;
    };

    // What to do for each event. Pure.
    SystemEventPlan PlanFor(SystemEvent event) noexcept;
}
