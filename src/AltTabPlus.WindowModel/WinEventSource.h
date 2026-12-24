#pragma once

#include <Windows.h>

#include <functional>
#include <optional>
#include <vector>

#include "WindowTracker.h"

namespace AltTabPlus::WindowModel
{
    // Maps a raw WinEvent to a tracker event. Returns nothing for events about anything other
    // than a whole window (child objects, the caret, the cursor, …).
    std::optional<WindowEvent> MapWinEvent(DWORD event, LONG objectId, LONG childId) noexcept;

    // Subscribes to system-wide window events with out-of-context WinEvent hooks and forwards
    // them to a handler (normally WindowTracker::OnEvent). The hooks deliver callbacks through
    // the message queue of the thread that called Start, so that thread must pump messages
    // (e.g. a Common::MessageThread). Only events for top-level windows are forwarded, except
    // destroy events, whose window may already be gone.
    class WinEventSource
    {
    public:
        using Handler = std::function<void(WindowEvent, HWND)>;

        WinEventSource() = default;
        ~WinEventSource() { Stop(); }

        WinEventSource(const WinEventSource&)            = delete;
        WinEventSource& operator=(const WinEventSource&) = delete;

        // Installs the hooks on the calling thread. One WinEventSource per thread.
        // includeOwnProcess: also report our own windows (integration tests only).
        bool Start(Handler handler, bool includeOwnProcess = false);

        // Removes the hooks. Must be called on the thread that called Start.
        void Stop();

        bool IsRunning() const noexcept { return !m_hooks.empty(); }

    private:
        static void CALLBACK Callback(HWINEVENTHOOK hook, DWORD event, HWND hwnd, LONG objectId, LONG childId,
                                      DWORD thread, DWORD time);

        inline static thread_local WinEventSource* t_instance = nullptr;

        std::vector<HWINEVENTHOOK> m_hooks;
        Handler m_handler;
    };
}
