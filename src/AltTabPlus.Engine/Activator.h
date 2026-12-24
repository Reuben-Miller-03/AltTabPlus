#pragma once

#include <Windows.h>

#include <chrono>
#include <string_view>

namespace AltTabPlus::Engine
{
    // The Win32 calls activation needs, behind an interface so the fallback chain can be
    // tested with a scripted fake. Win32ActivationApi is the real one.
    class IActivationApi
    {
    public:
        virtual ~IActivationApi() = default;

        virtual bool Exists(HWND hwnd)                              = 0;
        virtual HWND Foreground()                                   = 0;
        virtual HWND RootOwner(HWND hwnd)                           = 0; // GetAncestor(GA_ROOTOWNER)
        virtual bool IsMinimized(HWND hwnd)                         = 0;
        virtual void Restore(HWND hwnd)                             = 0; // ShowWindowAsync(SW_RESTORE)
        virtual bool SetForeground(HWND hwnd)                       = 0;
        virtual void BringToTop(HWND hwnd)                          = 0;
        virtual DWORD WindowThread(HWND hwnd)                       = 0;
        virtual DWORD CurrentThread()                               = 0;
        virtual bool AttachInput(DWORD from, DWORD to, bool attach) = 0;
        // Alt down / (mask key tap + Alt up): pressing Alt lifts the foreground lock; the
        // mask key stops the Alt release opening a menu bar. Sent with our mask signature,
        // so our own keyboard hook ignores them.
        virtual void AltDown()        = 0;
        virtual void AltUpMasked()    = 0;
        virtual void Flash(HWND hwnd) = 0;
        // Waits about `duration` and returns how long it really took (Sleep rounds up to the
        // ~15.6 ms system timer tick, so callers must count real time, not calls).
        virtual std::chrono::microseconds Wait(std::chrono::milliseconds duration) = 0;
    };

    enum class ActivationResult
    {
        Activated,            // SetForegroundWindow worked
        ActivatedAfterAttach, // needed AttachThreadInput with the foreground thread
        ActivatedAfterAltTap, // needed the Alt key trick
        Failed,               // nothing worked; the taskbar button was flashed
        WindowGone,
    };

    std::string_view ToString(ActivationResult result) noexcept;
    inline bool Succeeded(ActivationResult result) noexcept
    {
        return result != ActivationResult::Failed && result != ActivationResult::WindowGone;
    }

    struct ActivationOptions
    {
        // How long each step waits for the foreground to change before trying the next.
        std::chrono::milliseconds verifyTimeout{50};
    };

    // Brings `target` to the front: restore if minimised, then
    // SetForegroundWindow → AttachThreadInput retry → Alt-key retry → flash the taskbar button.
    // Each step is verified; success means the target, or a window it owns (e.g. its open
    // dialog), is in the foreground.
    ActivationResult Activate(IActivationApi& api, HWND target, const ActivationOptions& options = {});

    class Win32ActivationApi final : public IActivationApi
    {
    public:
        bool Exists(HWND hwnd) override;
        HWND Foreground() override;
        HWND RootOwner(HWND hwnd) override;
        bool IsMinimized(HWND hwnd) override;
        void Restore(HWND hwnd) override;
        bool SetForeground(HWND hwnd) override;
        void BringToTop(HWND hwnd) override;
        DWORD WindowThread(HWND hwnd) override;
        DWORD CurrentThread() override;
        bool AttachInput(DWORD from, DWORD to, bool attach) override;
        void AltDown() override;
        void AltUpMasked() override;
        void Flash(HWND hwnd) override;
        std::chrono::microseconds Wait(std::chrono::milliseconds duration) override;
    };
}
