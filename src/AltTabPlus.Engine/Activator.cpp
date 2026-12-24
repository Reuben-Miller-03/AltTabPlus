#include "Activator.h"

#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Input/HookFilter.h"

namespace AltTabPlus::Engine
{
    namespace
    {
        bool IsActive(IActivationApi& api, HWND target)
        {
            const HWND foreground = api.Foreground();
            return foreground && (foreground == target || api.RootOwner(foreground) == api.RootOwner(target));
        }

        bool WaitForActive(IActivationApi& api, HWND target, std::chrono::milliseconds timeout)
        {
            using namespace std::chrono_literals;
            for (std::chrono::microseconds waited{0}; waited <= timeout;)
            {
                if (IsActive(api, target))
                {
                    return true;
                }
                waited += api.Wait(1ms);
            }
            return IsActive(api, target);
        }
    }

    std::string_view ToString(ActivationResult result) noexcept
    {
        switch (result)
        {
        case ActivationResult::Activated:            return "activated";
        case ActivationResult::ActivatedAfterAttach: return "activated after attaching input";
        case ActivationResult::ActivatedAfterAltTap: return "activated after Alt tap";
        case ActivationResult::Failed:               return "failed";
        case ActivationResult::WindowGone:           return "window gone";
        }
        return "unknown";
    }

    ActivationResult Activate(IActivationApi& api, HWND target, const ActivationOptions& options)
    {
        if (!target || !api.Exists(target))
        {
            return ActivationResult::WindowGone;
        }
        if (api.IsMinimized(target))
        {
            api.Restore(target);
        }

        // 1. Normally allowed: our process handled the last input event (the Alt release).
        // Each step only waits for the switch when Windows accepted the call; a refusal moves
        // straight on, so the fallbacks cost milliseconds, not timeouts.
        if (api.SetForeground(target) && WaitForActive(api, target, options.verifyTimeout))
        {
            return ActivationResult::Activated;
        }

        // 2. A key press from us lifts the lock. Tried before attaching input, which ties our
        //    thread to the foreground app's input queue and can stall if that app is hung.
        api.AltDown();
        const bool acceptedAfterTap = api.SetForeground(target);
        api.AltUpMasked();
        if (acceptedAfterTap && WaitForActive(api, target, options.verifyTimeout))
        {
            return ActivationResult::ActivatedAfterAltTap;
        }

        // 3. Share the foreground thread's input state, which satisfies the foreground lock.
        const DWORD ourThread        = api.CurrentThread();
        const DWORD foregroundThread = api.Foreground() ? api.WindowThread(api.Foreground()) : 0;
        if (foregroundThread != 0 && foregroundThread != ourThread &&
            api.AttachInput(ourThread, foregroundThread, true))
        {
            const bool acceptedAttached = api.SetForeground(target);
            api.BringToTop(target);
            api.AttachInput(ourThread, foregroundThread, false);
            if (acceptedAttached && WaitForActive(api, target, options.verifyTimeout))
            {
                return ActivationResult::ActivatedAfterAttach;
            }
        }

        // 4. Give up gracefully.
        api.Flash(target);
        ATP_LOG_WARN("Could not activate window {}; flashed its taskbar button instead",
                     reinterpret_cast<std::uintptr_t>(target));
        return ActivationResult::Failed;
    }

    // ---- Win32 ------------------------------------------------------------------------------

    bool Win32ActivationApi::Exists(HWND hwnd)
    {
        return IsWindow(hwnd) != FALSE;
    }

    HWND Win32ActivationApi::Foreground()
    {
        return GetForegroundWindow();
    }

    HWND Win32ActivationApi::RootOwner(HWND hwnd)
    {
        return GetAncestor(hwnd, GA_ROOTOWNER);
    }

    bool Win32ActivationApi::IsMinimized(HWND hwnd)
    {
        return IsIconic(hwnd) != FALSE;
    }

    void Win32ActivationApi::Restore(HWND hwnd)
    {
        ShowWindowAsync(hwnd, SW_RESTORE); // async: a hung app can't block us
    }

    bool Win32ActivationApi::SetForeground(HWND hwnd)
    {
        return SetForegroundWindow(hwnd) != FALSE;
    }

    void Win32ActivationApi::BringToTop(HWND hwnd)
    {
        BringWindowToTop(hwnd);
    }

    DWORD Win32ActivationApi::WindowThread(HWND hwnd)
    {
        return GetWindowThreadProcessId(hwnd, nullptr);
    }

    DWORD Win32ActivationApi::CurrentThread()
    {
        return GetCurrentThreadId();
    }

    bool Win32ActivationApi::AttachInput(DWORD from, DWORD to, bool attach)
    {
        return AttachThreadInput(from, to, attach ? TRUE : FALSE) != FALSE;
    }

    void Win32ActivationApi::AltDown()
    {
        INPUT input{};
        input.type           = INPUT_KEYBOARD;
        input.ki.wVk         = VK_MENU;
        input.ki.dwExtraInfo = Input::kMaskSignature;
        SendInput(1, &input, sizeof(INPUT));
        // SendInput only queues the key; the trick only works once Windows has processed it.
        // Wait by the clock: Sleep(1) really sleeps a whole timer tick (~15.6 ms).
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(50);
        while ((GetAsyncKeyState(VK_MENU) & 0x8000) == 0 && std::chrono::steady_clock::now() < deadline)
        {
            Sleep(1);
        }
    }

    void Win32ActivationApi::AltUpMasked()
    {
        INPUT inputs[3]{};
        for (INPUT& input : inputs)
        {
            input.type           = INPUT_KEYBOARD;
            input.ki.dwExtraInfo = Input::kMaskSignature;
        }
        inputs[0].ki.wVk     = Input::kMaskKey;
        inputs[1].ki.wVk     = Input::kMaskKey;
        inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
        inputs[2].ki.wVk     = VK_MENU;
        inputs[2].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(3, inputs, sizeof(INPUT));
    }

    void Win32ActivationApi::Flash(HWND hwnd)
    {
        FLASHWINFO flash{sizeof(FLASHWINFO), hwnd, FLASHW_TRAY | FLASHW_TIMERNOFG, 0, 0};
        FlashWindowEx(&flash);
    }

    std::chrono::microseconds Win32ActivationApi::Wait(std::chrono::milliseconds duration)
    {
        const auto start = std::chrono::steady_clock::now();
        Sleep(static_cast<DWORD>(duration.count()));
        return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start);
    }
}
