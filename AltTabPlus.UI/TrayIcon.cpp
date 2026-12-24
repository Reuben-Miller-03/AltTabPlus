#include "pch.h"

#include "TrayIcon.h"

#include "AltTabPlus.Common/Localization.h"

#include <WtsApi32.h>
#pragma comment(lib, "wtsapi32.lib")

#include <shellapi.h>

#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"

namespace AltTabPlus::UI
{
    using Common::Tr;
    namespace
    {
        constexpr UINT kCallbackMessage = WM_APP + 10;
        constexpr UINT kIconId          = 1;
        constexpr const wchar_t* kClass = L"AltTabPlus.TrayWindow";

        enum MenuId : UINT
        {
            Pause = 1,
            Settings,
            OpenFolder,
            Quit,
            RestartNormally,
            Update,
            SaveWorkspace,
            RestartElevated,
            ProfileBase   = 100, // + 0 = automatic, + 1 + i = profile i
            WorkspaceBase = 200, // + i = workspace i
        };
    }

    TrayIcon::TrayIcon(Callbacks callbacks) : m_callbacks(std::move(callbacks))
    {
        const HINSTANCE instance = GetModuleHandleW(nullptr);
        WNDCLASSEXW windowClass{sizeof(windowClass)};
        windowClass.lpfnWndProc   = &TrayIcon::WindowProc;
        windowClass.hInstance     = instance;
        windowClass.lpszClassName = kClass;
        RegisterClassExW(&windowClass);

        // A real (hidden) top-level window: message-only windows don't get TaskbarCreated.
        m_window = CreateWindowExW(WS_EX_TOOLWINDOW, kClass, L"AltTabPlus", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                                   instance, this);
        m_taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        // Lock, unlock and session switches arrive as WM_WTSSESSION_CHANGE once registered.
        // A normal program may ask these two even when we run as administrator: a second copy
        // started from the Start menu, and quitting (which any user of the PC can do anyway).
        ChangeWindowMessageFilterEx(m_window, RegisterWindowMessageW(L"AltTabPlus.OpenSettings"), MSGFLT_ALLOW,
                                    nullptr);
        ChangeWindowMessageFilterEx(m_window, m_taskbarCreated, MSGFLT_ALLOW, nullptr); // Explorer runs without
        if (m_window)
            WTSRegisterSessionNotification(m_window, NOTIFY_FOR_THIS_SESSION);
        // The exe's icon (resources/App.rc) at the notification area's size.
        const UINT dpi = GetDpiForSystem();
        m_icon         = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                                       GetSystemMetricsForDpi(SM_CXSMICON, dpi),
                                                       GetSystemMetricsForDpi(SM_CYSMICON, dpi), LR_DEFAULTCOLOR));
        m_ownsIcon     = m_icon != nullptr;
        if (!m_ownsIcon)
        {
            m_icon = LoadIconW(nullptr, IDI_APPLICATION);
        }
        Add();
    }

    TrayIcon::~TrayIcon()
    {
        if (m_added)
        {
            NOTIFYICONDATAW data{sizeof(data)};
            data.hWnd = m_window;
            data.uID  = kIconId;
            Shell_NotifyIconW(NIM_DELETE, &data);
        }
        if (m_window)
        {
            WTSUnRegisterSessionNotification(m_window);
            DestroyWindow(m_window);
        }
        if (m_ownsIcon)
        {
            DestroyIcon(m_icon);
        }
    }

    void TrayIcon::Add()
    {
        NOTIFYICONDATAW data{sizeof(data)};
        data.hWnd             = m_window;
        data.uID              = kIconId;
        data.uFlags           = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
        data.uCallbackMessage = kCallbackMessage;
        data.hIcon            = m_icon;
        wcsncpy_s(data.szTip, m_tooltip.c_str(), _TRUNCATE);
        m_added = Shell_NotifyIconW(NIM_ADD, &data) != FALSE;
        if (m_added)
        {
            data.uVersion = NOTIFYICON_VERSION_4;
            Shell_NotifyIconW(NIM_SETVERSION, &data);
        }
        else
        {
            ATP_LOG_WARN("Tray icon could not be added");
        }
    }

    void TrayIcon::SetTooltip(const std::wstring& text)
    {
        m_tooltip = text;
        if (!m_added)
        {
            return;
        }
        NOTIFYICONDATAW data{sizeof(data)};
        data.hWnd   = m_window;
        data.uID    = kIconId;
        data.uFlags = NIF_TIP | NIF_SHOWTIP;
        wcsncpy_s(data.szTip, m_tooltip.c_str(), _TRUNCATE);
        Shell_NotifyIconW(NIM_MODIFY, &data);
    }

    void TrayIcon::Notify(const std::wstring& title, const std::wstring& text, std::function<void()> clicked)
    {
        if (!m_added)
            return;
        m_notificationClicked = std::move(clicked);
        NOTIFYICONDATAW data{sizeof(data)};
        data.hWnd         = m_window;
        data.uID          = kIconId;
        data.uFlags       = NIF_INFO;
        data.dwInfoFlags  = NIIF_USER | NIIF_LARGE_ICON | NIIF_RESPECT_QUIET_TIME;
        data.hBalloonIcon = nullptr; // the tray icon
        wcsncpy_s(data.szInfoTitle, title.c_str(), _TRUNCATE);
        wcsncpy_s(data.szInfo, text.c_str(), _TRUNCATE);
        Shell_NotifyIconW(NIM_MODIFY, &data);
    }

    void TrayIcon::ShowMenu()
    {
        HMENU menu        = CreatePopupMenu();
        const bool paused = m_callbacks.isPaused && m_callbacks.isPaused();
        if (m_callbacks.isSafeMode && m_callbacks.isSafeMode())
        {
            AppendMenuW(menu, MF_STRING | MF_GRAYED, 0,
                        Tr("tray.safeMode", L"Safe mode: built-in look, no extras").c_str());
            AppendMenuW(menu, MF_STRING, MenuId::RestartNormally,
                        Tr("tray.restartNormally", L"&Restart normally").c_str());
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        }
        if (const std::wstring update = m_callbacks.updateText ? m_callbacks.updateText() : std::wstring();
            !update.empty())
        {
            AppendMenuW(menu, MF_STRING, MenuId::Update, update.c_str());
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        }
        const auto profiles = m_callbacks.profileNames ? m_callbacks.profileNames() : std::vector<std::string>{};
        if (!profiles.empty())
        {
            const std::string chosen = m_callbacks.chosenProfile ? m_callbacks.chosenProfile() : std::string();
            const std::string active = m_callbacks.activeProfile ? m_callbacks.activeProfile() : std::string();
            HMENU sub                = CreatePopupMenu();
            const std::wstring automatic =
                active.empty() ? Tr("tray.profileAuto", L"&Automatic")
                               : Common::Localization::Format(Tr("tray.profileAutoActive", L"&Automatic (now {0})"),
                                                              {Common::ToUtf16(active)});
            AppendMenuW(sub, MF_STRING | (chosen.empty() ? MF_CHECKED : 0), MenuId::ProfileBase, automatic.c_str());
            for (std::size_t i = 0; i < profiles.size() && i < 50; ++i)
            {
                AppendMenuW(sub, MF_STRING | (profiles[i] == chosen ? MF_CHECKED : 0),
                            MenuId::ProfileBase + 1 + static_cast<UINT>(i), Common::ToUtf16(profiles[i]).c_str());
            }
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(sub), Tr("tray.profile", L"P&rofile").c_str());
        }
        const auto workspaces =
            m_callbacks.workspaces ? m_callbacks.workspaces() : std::vector<std::pair<std::string, std::string>>{};
        if (m_callbacks.saveWorkspace)
        {
            HMENU sub = CreatePopupMenu();
            AppendMenuW(sub, MF_STRING, MenuId::SaveWorkspace,
                        Tr("tray.saveWorkspace", L"&Save the open windows").c_str());
            if (!workspaces.empty())
                AppendMenuW(sub, MF_SEPARATOR, 0, nullptr);
            for (std::size_t i = 0; i < workspaces.size() && i < 50; ++i)
            {
                const auto& [name, display] = workspaces[i];
                AppendMenuW(sub, MF_STRING, MenuId::WorkspaceBase + static_cast<UINT>(i),
                            Common::Localization::Format(Tr("tray.restoreWorkspace", L"Restore {0}"),
                                                         {Common::ToUtf16(display.empty() ? name : display)})
                                .c_str());
            }
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(sub), Tr("tray.workspaces", L"&Workspaces").c_str());
        }
        AppendMenuW(menu, MF_STRING | (paused ? MF_CHECKED : 0), MenuId::Pause,
                    Tr("tray.pause", L"&Pause (use Windows' Alt+Tab)").c_str());
        AppendMenuW(menu, MF_STRING, MenuId::Settings, Tr("tray.settings", L"&Settings…").c_str());
        SetMenuDefaultItem(menu, MenuId::Settings, FALSE);
        AppendMenuW(menu, MF_STRING, MenuId::OpenFolder, Tr("tray.openFolder", L"Open settings &folder").c_str());
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        if (m_callbacks.canRestartElevated && m_callbacks.canRestartElevated())
            AppendMenuW(menu, MF_STRING, MenuId::RestartElevated,
                        Tr("tray.restartElevated", L"Restart as &administrator").c_str());
        AppendMenuW(menu, MF_STRING, MenuId::Quit, Tr("tray.quit", L"&Quit AltTab+").c_str());

        POINT cursor{};
        GetCursorPos(&cursor);
        // Required for the menu to close when clicking elsewhere.
        SetForegroundWindow(m_window);
        const UINT chosen = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, cursor.x, cursor.y,
                                             m_window, nullptr);
        PostMessageW(m_window, WM_NULL, 0, 0);
        DestroyMenu(menu);

        switch (chosen)
        {
        case MenuId::Pause:
            if (m_callbacks.togglePause)
                m_callbacks.togglePause();
            break;
        case MenuId::Settings:
            if (m_callbacks.openSettings)
                m_callbacks.openSettings();
            break;
        case MenuId::OpenFolder:
            if (m_callbacks.openSettingsFolder)
                m_callbacks.openSettingsFolder();
            break;
        case MenuId::Update:
            if (m_callbacks.openUpdate)
                m_callbacks.openUpdate();
            break;
        case MenuId::RestartNormally:
            if (m_callbacks.restartNormally)
                m_callbacks.restartNormally();
            break;
        case MenuId::RestartElevated:
            if (m_callbacks.restartElevated)
                m_callbacks.restartElevated();
            break;
        case MenuId::Quit:
            if (m_callbacks.quit)
                m_callbacks.quit();
            break;
        case MenuId::SaveWorkspace:
            if (m_callbacks.saveWorkspace)
                m_callbacks.saveWorkspace();
            break;
        default:
            if (chosen >= MenuId::WorkspaceBase && chosen < MenuId::WorkspaceBase + workspaces.size() &&
                m_callbacks.restoreWorkspace)
            {
                m_callbacks.restoreWorkspace(workspaces[chosen - MenuId::WorkspaceBase].first);
                break;
            }
            if (chosen >= MenuId::ProfileBase && chosen <= MenuId::ProfileBase + profiles.size() &&
                m_callbacks.chooseProfile)
            {
                m_callbacks.chooseProfile(chosen == MenuId::ProfileBase ? std::string()
                                                                        : profiles[chosen - MenuId::ProfileBase - 1]);
            }
            break;
        }
    }

    LRESULT TrayIcon::Handle(UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == kCallbackMessage)
        {
            switch (LOWORD(lParam))
            {
            case WM_CONTEXTMENU: ShowMenu(); break;
            case NIN_SELECT:
            case NIN_KEYSELECT:
                // Clicking the icon opens settings; right-click shows the menu.
                if (m_callbacks.openSettings)
                    m_callbacks.openSettings();
                else
                    ShowMenu();
                break;
            case NIN_BALLOONUSERCLICK:
                if (const auto clicked = std::exchange(m_notificationClicked, nullptr))
                    clicked();
                break;
            default: break;
            }
            return 0;
        }
        // The app was started again: the second copy sends this and leaves.
        static const UINT openSettings = RegisterWindowMessageW(L"AltTabPlus.OpenSettings");
        if (message == openSettings && openSettings != 0)
        {
            if (m_callbacks.openSettings)
                m_callbacks.openSettings();
            return 0;
        }
        // Setup asks a running copy to quit before it replaces the files.
        if (message == WM_CLOSE)
        {
            if (m_callbacks.quit)
                m_callbacks.quit();
            return 0;
        }
        using ::AltTabPlus::Engine::SystemEvent;
        const auto system = [this](SystemEvent event)
        {
            if (m_callbacks.systemEvent)
                m_callbacks.systemEvent(event);
        };
        if (message == WM_WTSSESSION_CHANGE)
        {
            switch (wParam)
            {
            case WTS_SESSION_LOCK:       system(SystemEvent::Locked); break;
            case WTS_SESSION_UNLOCK:     system(SystemEvent::Unlocked); break;
            case WTS_CONSOLE_DISCONNECT:
            case WTS_REMOTE_DISCONNECT:  system(SystemEvent::Disconnected); break;
            case WTS_CONSOLE_CONNECT:
            case WTS_REMOTE_CONNECT:     system(SystemEvent::Connected); break;
            default:                     break;
            }
            return 0;
        }
        if (message == WM_POWERBROADCAST && wParam == PBT_APMSUSPEND)
        {
            system(SystemEvent::Suspending);
            return TRUE;
        }
        if (message == WM_POWERBROADCAST && wParam == PBT_APMRESUMEAUTOMATIC)
        {
            system(SystemEvent::Resumed);
            return TRUE;
        }
        if (message == WM_DWMCOMPOSITIONCHANGED)
        {
            system(SystemEvent::CompositionChanged);
            return 0;
        }
        if (message == WM_POWERBROADCAST && wParam == PBT_APMPOWERSTATUSCHANGE)
        {
            if (m_callbacks.powerChanged)
                m_callbacks.powerChanged();
            return TRUE;
        }
        if (message == WM_DISPLAYCHANGE || (message == WM_SETTINGCHANGE && wParam == SPI_SETWORKAREA))
        {
            if (m_callbacks.displayChanged)
                m_callbacks.displayChanged();
            if (message == WM_DISPLAYCHANGE)
                return DefWindowProcW(m_window, message, wParam, lParam);
        }
        // Top-level windows get these broadcasts, so the tray window passes them on.
        if (message == WM_SETTINGCHANGE || message == WM_SYSCOLORCHANGE || message == WM_DWMCOLORIZATIONCOLORCHANGED)
        {
            const bool colors =
                message != WM_SETTINGCHANGE ||
                (lParam && std::wstring_view(reinterpret_cast<const wchar_t*>(lParam)) == L"ImmersiveColorSet") ||
                wParam == SPI_SETHIGHCONTRAST ||
                // A 2-in-1 switched between tablet and laptop: profiles can depend on it, and the
                // reload this triggers checks them again.
                (lParam && std::wstring_view(reinterpret_cast<const wchar_t*>(lParam)) == L"ConvertibleSlateMode");
            if (colors && m_callbacks.systemColorsChanged)
            {
                m_callbacks.systemColorsChanged();
            }
            return DefWindowProcW(m_window, message, wParam, lParam);
        }
        if (message == m_taskbarCreated && m_taskbarCreated != 0)
        {
            Add(); // Explorer restarted
            return 0;
        }
        return DefWindowProcW(m_window, message, wParam, lParam);
    }

    LRESULT CALLBACK TrayIcon::WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_NCCREATE)
        {
            auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        auto* self = reinterpret_cast<TrayIcon*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self && self->m_window == hwnd)
        {
            return self->Handle(message, wParam, lParam);
        }
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }
}
