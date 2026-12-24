#include <gtest/gtest.h>

#include <Windows.h>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "AltTabPlus.Engine/Activator.h"

using namespace AltTabPlus::Engine;
using namespace std::chrono_literals;

namespace
{
    HWND Handle(std::uintptr_t n)
    {
        return reinterpret_cast<HWND>(n * 16);
    }

    // Foreground-lock simulator. Each step can be told to work or not.
    class FakeActivationApi : public IActivationApi
    {
    public:
        HWND foreground = Handle(1);
        std::map<HWND, HWND> owners; // window -> owner (for dialogs)
        std::map<HWND, bool> minimized;
        bool setForegroundWorks = true;
        bool attachWorks        = true;
        bool attachedSetWorks   = true;
        bool altTapSetWorks     = true;
        bool targetExists       = true;
        HWND redirectTo         = nullptr; // activating the target actually focuses this (e.g. its dialog)
        bool reportsSuccess     = false;   // SetForeground says yes even when nothing happens
        std::vector<std::string> calls;

        bool Exists(HWND) override { return targetExists; }
        HWND Foreground() override { return foreground; }
        HWND RootOwner(HWND hwnd) override
        {
            while (owners.count(hwnd))
            {
                hwnd = owners[hwnd];
            }
            return hwnd;
        }
        bool IsMinimized(HWND hwnd) override { return minimized[hwnd]; }
        void Restore(HWND hwnd) override
        {
            calls.push_back("restore");
            minimized[hwnd] = false;
        }
        bool SetForeground(HWND hwnd) override
        {
            calls.push_back(m_altDown ? "set (alt)" : m_attached ? "set (attached)" : "set");
            const bool works = m_altDown ? altTapSetWorks : m_attached ? attachedSetWorks : setForegroundWorks;
            if (works)
            {
                foreground = redirectTo ? redirectTo : hwnd;
            }
            return works || reportsSuccess;
        }
        void BringToTop(HWND) override { calls.push_back("top"); }
        DWORD WindowThread(HWND hwnd) override { return static_cast<DWORD>(reinterpret_cast<std::uintptr_t>(hwnd)); }
        DWORD CurrentThread() override { return 99999; }
        bool AttachInput(DWORD, DWORD, bool attach) override
        {
            calls.push_back(attach ? "attach" : "detach");
            if (attach && attachWorks)
            {
                m_attached = true;
                return true;
            }
            if (!attach)
            {
                m_attached = false;
            }
            return attach ? attachWorks : true;
        }
        void AltDown() override
        {
            calls.push_back("alt down");
            m_altDown = true;
        }
        void AltUpMasked() override
        {
            calls.push_back("alt up");
            m_altDown = false;
        }
        void Flash(HWND) override { calls.push_back("flash"); }
        std::chrono::microseconds Wait(std::chrono::milliseconds duration) override
        {
            waited += duration;
            return duration;
        }

        std::chrono::milliseconds waited{0};

    private:
        bool m_attached = false;
        bool m_altDown  = false;
    };

    const HWND target = Handle(7);
    const ActivationOptions fast{5ms};
}

TEST(Activator, DirectSetForegroundWorks)
{
    FakeActivationApi api;
    EXPECT_EQ(Activate(api, target, fast), ActivationResult::Activated);
    EXPECT_EQ(api.foreground, target);
    EXPECT_EQ(api.calls, (std::vector<std::string>{"set"}));
    EXPECT_EQ(api.waited, 0ms) << "verified immediately";
}

TEST(Activator, MinimisedWindowIsRestoredFirst)
{
    FakeActivationApi api;
    api.minimized[target] = true;
    EXPECT_EQ(Activate(api, target, fast), ActivationResult::Activated);
    EXPECT_EQ(api.calls.front(), "restore");
}

TEST(Activator, FallsBackToAltTapBeforeAttachingInput)
{
    FakeActivationApi api;
    api.setForegroundWorks = false;
    EXPECT_EQ(Activate(api, target, fast), ActivationResult::ActivatedAfterAltTap);
    EXPECT_EQ(api.calls, (std::vector<std::string>{"set", "alt down", "set (alt)", "alt up"}))
        << "no waiting on another app's input thread when the Alt tap works";
}

TEST(Activator, FallsBackToAttachThreadInput)
{
    FakeActivationApi api;
    api.setForegroundWorks = false;
    api.altTapSetWorks     = false;
    EXPECT_EQ(Activate(api, target, fast), ActivationResult::ActivatedAfterAttach);
    EXPECT_EQ(api.calls, (std::vector<std::string>{"set", "alt down", "set (alt)", "alt up", "attach", "set (attached)",
                                                   "top", "detach"}));
}

TEST(Activator, AttachedButStillRefusedDetachesAndFails)
{
    FakeActivationApi api;
    api.setForegroundWorks = false;
    api.altTapSetWorks     = false;
    api.attachedSetWorks   = false;
    EXPECT_EQ(Activate(api, target, fast), ActivationResult::Failed);
    EXPECT_NE(std::find(api.calls.begin(), api.calls.end(), "detach"), api.calls.end()) << "always detaches";
}

TEST(Activator, EverythingFailingFlashesTheTaskbarButton)
{
    FakeActivationApi api;
    api.setForegroundWorks = false;
    api.attachWorks        = false;
    api.altTapSetWorks     = false;
    EXPECT_EQ(Activate(api, target, fast), ActivationResult::Failed);
    EXPECT_EQ(api.calls.back(), "flash");
    EXPECT_FALSE(Succeeded(ActivationResult::Failed));
}

TEST(Activator, GoneWindowIsReported)
{
    FakeActivationApi api;
    api.targetExists = false;
    EXPECT_EQ(Activate(api, target, fast), ActivationResult::WindowGone);
    EXPECT_TRUE(api.calls.empty());
    EXPECT_EQ(Activate(api, nullptr, fast), ActivationResult::WindowGone);
}

TEST(Activator, FocusLandingOnTheTargetsDialogCounts)
{
    FakeActivationApi api;
    const HWND dialog  = Handle(8);
    api.owners[dialog] = target;
    api.redirectTo     = dialog; // Windows puts focus on the modal dialog
    EXPECT_EQ(Activate(api, target, fast), ActivationResult::Activated);
}

TEST(Activator, NoAttachWhenForegroundIsOurOwnThread)
{
    FakeActivationApi api;
    api.setForegroundWorks = false;
    api.altTapSetWorks     = false;
    api.foreground         = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(99999)); // "our" thread id
    Activate(api, target, fast);
    EXPECT_EQ(std::find(api.calls.begin(), api.calls.end(), "attach"), api.calls.end());
}

TEST(Activator, WaitsUpToTheTimeoutWhenWindowsAcceptsButLags)
{
    FakeActivationApi api;
    api.setForegroundWorks = false;
    api.attachWorks        = false;
    api.altTapSetWorks     = false;
    api.reportsSuccess     = true;
    Activate(api, target, ActivationOptions{10ms});
    EXPECT_GE(api.waited, 20ms) << "two accepted steps timed out";
    EXPECT_LE(api.waited, 25ms);
}

TEST(Activator, ARefusalMovesOnWithoutWaiting)
{
    FakeActivationApi api;
    api.setForegroundWorks = false;
    EXPECT_EQ(Activate(api, target, ActivationOptions{50ms}), ActivationResult::ActivatedAfterAltTap);
    EXPECT_EQ(api.waited, 0ms) << "quick-switch budget: no timeouts on the way";
}
