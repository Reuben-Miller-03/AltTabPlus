#include "Eligibility.h"

#include <dwmapi.h>

#include <array>

namespace AltTabPlus::WindowModel
{
    namespace
    {
        bool IsShellClass(std::wstring_view className) noexcept
        {
            // Top-level CoreWindows are shell surfaces (Start, Search, notification centre);
            // real UWP apps are represented by their ApplicationFrameWindow.
            static constexpr std::array<std::wstring_view, 5> shellClasses = {
                L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", WindowClasses::CoreWindow};
            for (auto shellClass : shellClasses)
            {
                if (className == shellClass)
                {
                    return true;
                }
            }
            return false;
        }
    }

    std::string_view ToString(Eligibility eligibility) noexcept
    {
        switch (eligibility)
        {
        case Eligibility::Eligible:             return "eligible";
        case Eligibility::NotAWindow:           return "not a window";
        case Eligibility::ChildWindow:          return "child window";
        case Eligibility::NotVisible:           return "not visible";
        case Eligibility::OwnProcess:           return "own process";
        case Eligibility::ShellWindow:          return "shell window";
        case Eligibility::Cloaked:              return "cloaked";
        case Eligibility::ToolWindow:           return "tool window";
        case Eligibility::NoActivate:           return "no-activate window";
        case Eligibility::OwnedByVisibleWindow: return "owned by a visible window";
        case Eligibility::Untitled:             return "untitled";
        }
        return "unknown";
    }

    Eligibility CheckEligibility(IWindowSystem& windows, HWND hwnd, const EligibilityOptions& options)
    {
        if (!hwnd || !windows.Exists(hwnd))
        {
            return Eligibility::NotAWindow;
        }
        if (!windows.IsTopLevel(hwnd))
        {
            return Eligibility::ChildWindow;
        }
        if (!windows.IsVisible(hwnd))
        {
            return Eligibility::NotVisible;
        }
        if (options.ownProcessId != 0 && windows.ProcessId(hwnd) == options.ownProcessId)
        {
            return Eligibility::OwnProcess;
        }
        if (IsShellClass(windows.ClassName(hwnd)))
        {
            return Eligibility::ShellWindow;
        }
        if (const DWORD cloak = windows.CloakFlags(hwnd); cloak != 0)
        {
            const bool otherDesktopOnly = cloak == DWM_CLOAKED_SHELL;
            if (!(otherDesktopOnly && options.includeShellCloaked))
            {
                return Eligibility::Cloaked;
            }
        }

        const LONG_PTR exStyle = windows.ExStyle(hwnd);
        if ((exStyle & WS_EX_APPWINDOW) == 0)
        {
            if (exStyle & WS_EX_TOOLWINDOW)
            {
                return Eligibility::ToolWindow;
            }
            if (exStyle & WS_EX_NOACTIVATE)
            {
                return Eligibility::NoActivate;
            }
            if (HWND owner = windows.Owner(hwnd); owner && windows.IsVisible(owner))
            {
                return Eligibility::OwnedByVisibleWindow;
            }
        }

        if (!options.includeUntitled && windows.Title(hwnd).empty())
        {
            return Eligibility::Untitled;
        }
        return Eligibility::Eligible;
    }

    HWND ActivationTarget(IWindowSystem& windows, HWND hwnd)
    {
        HWND popup = windows.LastActivePopup(hwnd);
        if (popup && popup != hwnd && windows.IsVisible(popup) && windows.IsEnabled(popup))
        {
            return popup;
        }
        return hwnd;
    }
}
