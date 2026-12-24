#include "Win32WindowSystem.h"

#include <Windows.h>
#include <appmodel.h>
#include <dwmapi.h>
#include <propkey.h>
#include <propvarutil.h>
#include <ShObjIdl.h>
#include <shellapi.h>

#include <string>

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "propsys.lib")

namespace AltTabPlus::WindowModel
{
    namespace
    {
        // COM for the property-store calls, initialised once per calling thread.
        struct ComScope
        {
            bool initialized = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
            ~ComScope()
            {
                if (initialized)
                {
                    CoUninitialize();
                }
            }
        };

        void EnsureCom()
        {
            thread_local ComScope scope;
        }

        BOOL CALLBACK CollectWindow(HWND hwnd, LPARAM lParam)
        {
            reinterpret_cast<std::vector<HWND>*>(lParam)->push_back(hwnd);
            return TRUE;
        }

        struct HandleCloser
        {
            HANDLE handle;
            ~HandleCloser()
            {
                if (handle)
                {
                    CloseHandle(handle);
                }
            }
        };
    }

    std::vector<HWND> Win32WindowSystem::TopLevelWindows()
    {
        std::vector<HWND> windows;
        windows.reserve(256);
        EnumWindows(&CollectWindow, reinterpret_cast<LPARAM>(&windows));
        return windows;
    }

    bool Win32WindowSystem::Exists(HWND hwnd)
    {
        return IsWindow(hwnd) != FALSE;
    }

    bool Win32WindowSystem::IsTopLevel(HWND hwnd)
    {
        return GetAncestor(hwnd, GA_ROOT) == hwnd;
    }

    bool Win32WindowSystem::IsVisible(HWND hwnd)
    {
        return IsWindowVisible(hwnd) != FALSE;
    }

    bool Win32WindowSystem::IsEnabled(HWND hwnd)
    {
        return IsWindowEnabled(hwnd) != FALSE;
    }

    DWORD Win32WindowSystem::CloakFlags(HWND hwnd)
    {
        DWORD cloaked = 0;
        if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))))
        {
            return 0;
        }
        return cloaked;
    }

    LONG_PTR Win32WindowSystem::ExStyle(HWND hwnd)
    {
        return GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    }

    HWND Win32WindowSystem::Owner(HWND hwnd)
    {
        return GetWindow(hwnd, GW_OWNER);
    }

    HWND Win32WindowSystem::LastActivePopup(HWND hwnd)
    {
        return GetLastActivePopup(hwnd);
    }

    HWND Win32WindowSystem::FindChild(HWND parent, std::wstring_view className)
    {
        const std::wstring name(className);
        return FindWindowExW(parent, nullptr, name.c_str(), nullptr);
    }

    std::wstring Win32WindowSystem::Title(HWND hwnd)
    {
        // GetWindowTextW reads another process's title without sending it a message, but sends one to a
        // window of this process: the engine would wait for the UI thread, which may be busy with the
        // settings window or waiting for the engine. This documented call never sends one.
        DWORD process = 0;
        GetWindowThreadProcessId(hwnd, &process);
        if (process == GetCurrentProcessId())
        {
            wchar_t own[512];
            const int copied = InternalGetWindowText(hwnd, own, static_cast<int>(std::size(own)));
            return std::wstring(own, static_cast<std::size_t>(copied > 0 ? copied : 0));
        }
        const int length = GetWindowTextLengthW(hwnd);
        if (length <= 0)
        {
            return {};
        }
        std::wstring title(static_cast<std::size_t>(length) + 1, L'\0');
        const int copied = GetWindowTextW(hwnd, title.data(), length + 1);
        title.resize(static_cast<std::size_t>(copied > 0 ? copied : 0));
        return title;
    }

    std::wstring Win32WindowSystem::ClassName(HWND hwnd)
    {
        wchar_t name[256];
        const int length = GetClassNameW(hwnd, name, static_cast<int>(std::size(name)));
        return std::wstring(name, static_cast<std::size_t>(length > 0 ? length : 0));
    }

    std::wstring Win32WindowSystem::AppUserModelId(HWND hwnd)
    {
        EnsureCom();
        IPropertyStore* store = nullptr;
        if (FAILED(SHGetPropertyStoreForWindow(hwnd, IID_PPV_ARGS(&store))))
        {
            return {};
        }
        std::wstring result;
        PROPVARIANT value;
        PropVariantInit(&value);
        if (SUCCEEDED(store->GetValue(PKEY_AppUserModel_ID, &value)) && value.vt == VT_LPWSTR && value.pwszVal)
        {
            result = value.pwszVal;
        }
        PropVariantClear(&value);
        store->Release();
        return result;
    }

    DWORD Win32WindowSystem::ProcessId(HWND hwnd)
    {
        DWORD processId = 0;
        GetWindowThreadProcessId(hwnd, &processId);
        return processId;
    }

    HWND Win32WindowSystem::Foreground()
    {
        return GetForegroundWindow();
    }

    bool Win32WindowSystem::IsMinimized(HWND hwnd)
    {
        return IsIconic(hwnd) != FALSE;
    }

    bool Win32WindowSystem::IsMaximized(HWND hwnd)
    {
        return IsZoomed(hwnd) != FALSE;
    }

    bool Win32WindowSystem::IsHung(HWND hwnd)
    {
        return IsHungAppWindow(hwnd) != FALSE;
    }

    HMONITOR Win32WindowSystem::Monitor(HWND hwnd)
    {
        return MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    }

    RECT Win32WindowSystem::Bounds(HWND hwnd)
    {
        // The visible frame, without the invisible resize borders GetWindowRect includes.
        RECT rect{};
        if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect))))
        {
            GetWindowRect(hwnd, &rect);
        }
        return rect;
    }

    RECT Win32WindowSystem::MonitorBounds(HMONITOR monitor)
    {
        MONITORINFO info{sizeof(MONITORINFO)};
        GetMonitorInfoW(monitor, &info);
        return info.rcMonitor;
    }

    ProcessInfo Win32WindowSystem::QueryProcess(DWORD processId)
    {
        ProcessInfo info;
        HandleCloser process{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId)};
        if (!process.handle)
        {
            // Protected and system processes refuse even limited queries.
            info.elevated = GetLastError() == ERROR_ACCESS_DENIED;
            return info;
        }
        info.valid = true;

        wchar_t path[MAX_PATH * 2];
        DWORD size = static_cast<DWORD>(std::size(path));
        if (QueryFullProcessImageNameW(process.handle, 0, path, &size))
        {
            info.exePath.assign(path, size);
        }

        HANDLE rawToken = nullptr;
        if (OpenProcessToken(process.handle, TOKEN_QUERY, &rawToken))
        {
            HandleCloser token{rawToken};
            TOKEN_ELEVATION elevation{};
            DWORD returned = 0;
            if (GetTokenInformation(token.handle, TokenElevation, &elevation, sizeof(elevation), &returned))
            {
                info.elevated = elevation.TokenIsElevated != 0;
            }
        }
        else
        {
            // A non-elevated process can't read an elevated process's token.
            info.elevated = GetLastError() == ERROR_ACCESS_DENIED;
        }

        wchar_t aumid[APPLICATION_USER_MODEL_ID_MAX_LENGTH];
        UINT32 aumidLength = static_cast<UINT32>(std::size(aumid));
        if (GetApplicationUserModelId(process.handle, &aumidLength, aumid) == ERROR_SUCCESS && aumidLength > 0)
        {
            info.appUserModelId.assign(aumid, aumidLength - 1); // length includes the terminator
        }
        return info;
    }
}
