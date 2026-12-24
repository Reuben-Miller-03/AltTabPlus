#pragma once

#include <Windows.h>

#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

#include "Eligibility.h"
#include "MruList.h"
#include "WindowInfo.h"
#include "WindowSystem.h"

namespace AltTabPlus::WindowModel
{
    // Window events the tracker reacts to (from WinEvent hooks; see WinEventSource).
    enum class WindowEvent
    {
        Foreground,    // EVENT_SYSTEM_FOREGROUND
        Shown,         // EVENT_OBJECT_CREATE / EVENT_OBJECT_SHOW
        Hidden,        // EVENT_OBJECT_HIDE
        Destroyed,     // EVENT_OBJECT_DESTROY
        TitleChanged,  // EVENT_OBJECT_NAMECHANGE
        StateChanged,  // EVENT_SYSTEM_MINIMIZEEND, EVENT_OBJECT_LOCATIONCHANGE
        MinimizeStart, // EVENT_SYSTEM_MINIMIZESTART (a state change; also the last moment to keep a picture)
        CloakChanged,  // EVENT_OBJECT_CLOAKED / EVENT_OBJECT_UNCLOAKED
    };

    // The live list of switcher entries in most-recently-used order.
    // Single-threaded: owned by the engine thread, which feeds it window events.
    class WindowTracker
    {
    public:
        struct Options
        {
            EligibilityOptions eligibility;
            // Return true to keep a window out of snapshots (user "hide" rules). The window is
            // still tracked, so it reappears in its MRU position if the rule changes.
            std::function<bool(const WindowInfo&)> hide;
            // Return true to show a window Windows' own rules would leave out (a tool window,
            // an owned popup, an untitled window; never hidden, cloaked or shell windows).
            std::function<bool(const WindowInfo&)> alwaysShow;
        };

        WindowTracker(IWindowSystem& system, Options options);

        // Full enumeration. The first scan seeds the MRU order from z-order (foreground first);
        // later scans keep the existing order, drop windows that are gone and add new ones.
        void Rescan();

        void OnEvent(WindowEvent event, HWND hwnd);

        // Visible entries in MRU order (hung state refreshed).
        std::vector<WindowInfo> Snapshot();

        const WindowInfo* Find(HWND hwnd) const;
        std::size_t TrackedCount() const noexcept { return m_entries.size(); }

        // Increments on every change to the list or any entry.
        std::uint64_t Version() const noexcept { return m_version; }

        // Called after every change (on the tracker's thread).
        void SetOnChanged(std::function<void()> onChanged) { m_onChanged = std::move(onChanged); }
        // Called when a listed window is destroyed (closed), with what was known about it, before
        // the change notification. Windows that hid just before being destroyed count too.
        void SetOnClosed(std::function<void(const WindowInfo&)> onClosed) { m_onClosed = std::move(onClosed); }

        // Re-apply Options::hide and alwaysShow (e.g. after the rules changed).
        void RulesChanged();

        // The settings for which windows count changed: scans again if they differ. Our own
        // process stays excluded as it was.
        void SetEligibility(EligibilityOptions eligibility);

        // Re-read every entry's details, e.g. after the display layout changed (monitor
        // handles, fullscreen state).
        void RefreshAll();

    private:
        bool Qualifies(HWND hwnd);
        bool Evaluate(HWND hwnd);       // add, refresh or remove one window; true if anything changed
        bool Refresh(WindowInfo& info); // re-read the fields that can change; true if anything changed
        WindowInfo Build(HWND hwnd);
        bool Remove(HWND hwnd);
        void Activate(HWND hwnd);
        HWND ResolveTracked(HWND hwnd); // the tracked entry for a window or one of its dialogs
        const ProcessInfo& Process(DWORD processId);
        void ForgetUnusedProcesses();
        void Changed();

        IWindowSystem& m_system;
        Options m_options;
        std::unordered_map<HWND, WindowInfo> m_entries;
        MruList m_mru;
        std::unordered_map<DWORD, ProcessInfo> m_processes; // cache: one query per process
        std::function<void()> m_onChanged;
        std::function<void(const WindowInfo&)> m_onClosed;
        // The last few windows taken off the list, in case they're destroyed next: apps often
        // hide a window before destroying it.
        std::vector<WindowInfo> m_recentlyRemoved;
        std::uint64_t m_version         = 0;
        std::uint64_t m_activationCount = 0;
        bool m_seeded                   = false;
    };
}
