#include "WinEventSource.h"

#include <utility>

#include "AltTabPlus.Common/Assert.h"
#include "AltTabPlus.Common/Log.h"

namespace AltTabPlus::WindowModel
{
    std::optional<WindowEvent> MapWinEvent(DWORD event, LONG objectId, LONG childId) noexcept
    {
        if (objectId != OBJID_WINDOW || childId != CHILDID_SELF)
        {
            return std::nullopt;
        }
        switch (event)
        {
        case EVENT_SYSTEM_FOREGROUND:     return WindowEvent::Foreground;
        case EVENT_OBJECT_CREATE:
        case EVENT_OBJECT_SHOW:           return WindowEvent::Shown;
        case EVENT_OBJECT_HIDE:           return WindowEvent::Hidden;
        case EVENT_OBJECT_DESTROY:        return WindowEvent::Destroyed;
        case EVENT_OBJECT_NAMECHANGE:     return WindowEvent::TitleChanged;
        case EVENT_SYSTEM_MINIMIZESTART:  return WindowEvent::MinimizeStart;
        case EVENT_SYSTEM_MINIMIZEEND:
        case EVENT_OBJECT_LOCATIONCHANGE: return WindowEvent::StateChanged;
        case EVENT_OBJECT_CLOAKED:
        case EVENT_OBJECT_UNCLOAKED:      return WindowEvent::CloakChanged;
        default:                          return std::nullopt;
        }
    }

    bool WinEventSource::Start(Handler handler, bool includeOwnProcess)
    {
        ATP_ASSERT_MSG(!IsRunning(), "WinEventSource started twice");
        ATP_ASSERT_MSG(t_instance == nullptr || t_instance == this, "one WinEventSource per thread");
        if (IsRunning())
        {
            return true;
        }
        m_handler  = std::move(handler);
        t_instance = this;

        // Contiguous event ranges, so each hook covers several events.
        const std::pair<DWORD, DWORD> ranges[] = {
            {EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND},
            {EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND},
            {EVENT_OBJECT_CREATE, EVENT_OBJECT_HIDE}, // create, destroy, show, hide
            // Not EVENT_OBJECT_LOCATIONCHANGE or NAMECHANGE: every app fires them constantly (the
            // caret, the cursor, accessible text), which would wake the engine all the time while
            // idle. Titles, window states and positions are refreshed when
            // the switcher takes its snapshot instead (WindowTracker::Snapshot).
            {EVENT_OBJECT_CLOAKED, EVENT_OBJECT_UNCLOAKED},
        };
        const DWORD flags = WINEVENT_OUTOFCONTEXT | (includeOwnProcess ? 0 : WINEVENT_SKIPOWNPROCESS);
        for (const auto& [first, last] : ranges)
        {
            HWINEVENTHOOK hook = SetWinEventHook(first, last, nullptr, &WinEventSource::Callback, 0, 0, flags);
            if (!hook)
            {
                ATP_LOG_ERROR("WinEventSource: SetWinEventHook({:#x}..{:#x}) failed (error {})", first, last,
                              GetLastError());
                Stop();
                return false;
            }
            m_hooks.push_back(hook);
        }
        return true;
    }

    void WinEventSource::Stop()
    {
        for (HWINEVENTHOOK hook : m_hooks)
        {
            UnhookWinEvent(hook);
        }
        m_hooks.clear();
        if (t_instance == this)
        {
            t_instance = nullptr;
        }
    }

    void CALLBACK WinEventSource::Callback(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG objectId, LONG childId, DWORD,
                                           DWORD)
    {
        WinEventSource* self = t_instance;
        if (!self || !hwnd || !self->m_handler)
        {
            return;
        }
        const auto mapped = MapWinEvent(event, objectId, childId);
        if (!mapped)
        {
            return;
        }
        // Most events are about child windows (controls); skip them cheaply.
        if (*mapped != WindowEvent::Destroyed && GetAncestor(hwnd, GA_ROOT) != hwnd)
        {
            return;
        }
        self->m_handler(*mapped, hwnd);
    }
}
