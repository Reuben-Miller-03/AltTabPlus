#pragma once

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "AltTabPlus.Common/MessageThread.h"
#include "AltTabPlus.Common/Queues.h"
#include "HookFilter.h"
#include "HookWatchdog.h"
#include "InputEvent.h"
#include "Keymap.h"
#include "MouseTriggers.h"

namespace AltTabPlus::Input
{
    // The keyboard side of the engine: a dedicated "Input" thread that owns the
    // WH_KEYBOARD_LL hook and does nothing else. The hook runs HookFilter, injects the menu
    // mask key when asked, and pushes InputEvents onto a lock-free queue for the consumer
    // (the engine), which drains it with PopEvent() after being notified.
    //
    // Only one InputSystem can run at a time (a low-level hook callback has no user pointer).
    class InputSystem
    {
    public:
        struct Options
        {
            // Executable names (e.g. L"mstsc.exe") whose windows get the real Alt+Tab when focused.
            std::vector<std::wstring> excludedProcesses;
            // Leave chords alone while an exclusive-fullscreen game is in front.
            bool passThroughFullscreen = true;
            std::chrono::milliseconds watchdogInterval{5000};
            std::size_t queueCapacity = 1024;
            // Integration tests only: let SendInput drive the hook (see HookFilter::SetAcceptInjected).
            bool acceptInjectedInput = false;
            // Hot corner, screen edge or mouse button that runs `mouseCommand` (a low-level
            // mouse hook is installed only while one is set), and the monitors in screen pixels.
            MouseTriggers mouseTriggers;
            CommandIndex mouseCommand      = kNoCommand;
            std::uint8_t fastSearchKey     = 0; // see HookFilter::SetFastSearch
            CommandIndex fastSearchCommand = kNoCommand;
            std::vector<ScreenRect> monitors;
        };

        InputSystem() = default;
        ~InputSystem();

        InputSystem(const InputSystem&)            = delete;
        InputSystem& operator=(const InputSystem&) = delete;

        // Starts the input thread and installs the hook. `onEvents` runs on the hook thread
        // right after an event is queued; it must be fast and non-blocking (e.g.
        // MessageThread::Wake or PostThreadMessage). Returns false if the hook couldn't be
        // installed or another InputSystem is running.
        bool Start(Options options, std::vector<ResolvedBinding> globalBindings, std::function<void()> onEvents);

        // Removes the hook and stops the thread. Safe to call more than once.
        void Stop();

        // Consumer side: next queued event, if any. Call from a single consumer thread.
        std::optional<InputEvent> PopEvent();

        // Replace the global bindings (e.g. after the keymap changes). Applied on the input thread.
        void SetBindings(std::vector<ResolvedBinding> globalBindings);
        void SetExcludedProcesses(std::vector<std::wstring> processes);
        void SetPassThroughFullscreen(bool on); // see Options::passThroughFullscreen
        // The fast search key and the command it opens the switcher with (HookFilter::SetFastSearch).
        void SetFastSearch(std::uint8_t key, CommandIndex command);

        // Shortcut recorder: key presses are swallowed and queued as Recorded events instead of
        // acting (see HookFilter). Safe from any thread.
        void SetRecording(bool recording) noexcept { m_filter.SetRecording(recording); }

        // Mouse triggers changed (installs or removes the mouse hook) / the monitors changed.
        // Safe from any thread.
        void SetMouseTriggers(MouseTriggers triggers, CommandIndex command);
        void SetMonitors(std::vector<ScreenRect> monitors);

        // After a lock, sleep or session switch: forget held keys (their key-ups never came) and,
        // if asked, put the hooks back in case Windows dropped them. Safe from any thread.
        void Recover(bool reinstallHooks);
        bool IsMouseHookInstalled() const noexcept { return m_mouseHook.load() != nullptr; }

        // The engine closes the switcher with SetSwitcherOpen(false); the hook opens it.
        void SetSwitcherOpen(bool open) noexcept { m_open.store(open, std::memory_order_release); }
        bool IsSwitcherOpen() const noexcept { return m_open.load(std::memory_order_acquire); }
        // The open switcher stays open when its keys are released (see HookFilter::RequestSticky).
        void MakeSwitcherSticky() noexcept { m_filter.RequestSticky(); }

        // Pause removes the hook entirely, so Windows' own Alt+Tab works again. Both wait for
        // the input thread and return whether the hook is in the requested state.
        bool Pause();
        bool Resume();
        bool IsPaused() const noexcept { return m_paused.load(); }

        bool IsRunning() const noexcept { return m_thread.IsRunning(); }
        bool IsHookInstalled() const noexcept { return m_hook.load() != nullptr; }

        // Diagnostics.
        std::uint64_t DroppedEvents() const noexcept { return m_dropped.load(); }
        std::uint64_t HookReinstalls() const noexcept { return m_reinstalls.load(); }
        std::uint64_t SlowHookCalls() const noexcept { return m_slowCalls.load(); }

    private:
        static LRESULT CALLBACK HookProc(int code, WPARAM wParam, LPARAM lParam);
        static LRESULT CALLBACK MouseProc(int code, WPARAM wParam, LPARAM lParam);
        void UpdateMouseHook(); // input thread: hook installed exactly while triggers are set
        void QueueEvent(const InputEvent& event);
        static void CALLBACK WatchdogTimerProc(HWND, UINT, UINT_PTR, DWORD);
        static void EmergencyUnhook(void* self) noexcept;

        // Input thread only.
        bool InstallHook();
        void RemoveHook();
        void OnWatchdogTick();
        bool ShouldPassThrough();
        bool RunOnInputThread(std::function<bool()> work);

        static bool SendKeyTap(std::uint8_t vk, std::uintptr_t signature) noexcept;

        inline static std::atomic<InputSystem*> s_active{nullptr};

        Options m_options;
        Common::MessageThread m_thread{"Input"};
        std::atomic<bool> m_open{false};
        HookFilter m_filter{m_open};
        MouseTriggerFilter m_mouse;               // input thread
        CommandIndex m_mouseCommand = kNoCommand; // input thread
        std::atomic<HHOOK> m_mouseHook{nullptr};
        HookWatchdog m_watchdog;
        std::unique_ptr<Common::SpscQueue<InputEvent>> m_queue;
        std::function<void()> m_onEvents;

        std::atomic<HHOOK> m_hook{nullptr};
        std::atomic<bool> m_paused{false};
        UINT_PTR m_timer           = 0;
        int m_cleanupId            = -1;
        std::uint64_t m_hookEvents = 0; // input thread only

        // Pass-through cache (input thread only).
        std::vector<std::wstring> m_excluded;
        HWND m_cachedWindow   = nullptr;
        bool m_cachedExcluded = false;

        std::atomic<std::uint64_t> m_dropped{0};
        std::atomic<std::uint64_t> m_reinstalls{0};
        std::atomic<std::uint64_t> m_slowCalls{0};
    };
}
