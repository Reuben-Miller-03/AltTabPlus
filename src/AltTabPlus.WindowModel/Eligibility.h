#pragma once

#include <Windows.h>

#include <string_view>

#include "WindowSystem.h"

namespace AltTabPlus::WindowModel
{
    struct EligibilityOptions
    {
        DWORD ownProcessId       = 0;     // our own windows never appear (0 = don't check)
        bool includeShellCloaked = false; // windows on other virtual desktops (cloaked by the shell)
        bool includeUntitled     = false;

        bool operator==(const EligibilityOptions&) const = default;
    };

    // Why a window is (not) in the switcher. Anything other than Eligible is a reason to skip it.
    enum class Eligibility
    {
        Eligible,
        NotAWindow,
        ChildWindow,
        NotVisible,
        OwnProcess,
        ShellWindow,          // desktop, taskbar, shell flyouts
        Cloaked,              // hidden by DWM: other virtual desktop, suspended UWP frame, …
        ToolWindow,           // WS_EX_TOOLWINDOW without WS_EX_APPWINDOW
        NoActivate,           // WS_EX_NOACTIVATE without WS_EX_APPWINDOW
        OwnedByVisibleWindow, // a dialog or popup: its visible owner represents it
        Untitled,
    };

    std::string_view ToString(Eligibility eligibility) noexcept;

    // Decides whether a window gets its own entry in the switcher:
    //  - top-level, visible, not ours, not a shell window, not cloaked;
    //  - WS_EX_APPWINDOW always qualifies;
    //  - otherwise tool windows and no-activate windows are skipped;
    //  - an owned window is skipped when its owner is visible (the owner's entry covers it),
    //    but kept when the owner is hidden (frameworks that use a hidden owner window);
    //  - untitled windows are skipped.
    Eligibility CheckEligibility(IWindowSystem& windows, HWND hwnd, const EligibilityOptions& options);

    // The window to actually activate for an entry: its last active visible popup (e.g. an open
    // dialog), or the window itself.
    HWND ActivationTarget(IWindowSystem& windows, HWND hwnd);
}
