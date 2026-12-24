#include "Elevation.h"

#include <ole2.h>

#include <exdisp.h>
#include <shellapi.h>
#include <shldisp.h>
#include <shlguid.h>
#include <shlobj.h>
#include <wrl/client.h>

#include <thread>

#include "Log.h"
#include "StringConvert.h"

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")

namespace AltTabPlus::Common
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        bool TokenElevated(HANDLE token)
        {
            TOKEN_ELEVATION elevation{};
            DWORD size = 0;
            return GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size) &&
                   elevation.TokenIsElevated != 0;
        }

        // The desktop's folder view gives Explorer's own Shell object: what it starts is
        // Explorer's child, with Explorer's (normal) rights.
        HRESULT ExplorerShell(ComPtr<IShellDispatch2>& shell)
        {
            ComPtr<IShellWindows> windows;
            HRESULT hr = CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&windows));
            if (FAILED(hr))
                return hr;
            VARIANT desktop{};
            desktop.vt   = VT_I4;
            desktop.lVal = CSIDL_DESKTOP;
            VARIANT empty{};
            long hwnd = 0;
            ComPtr<IDispatch> found;
            hr = windows->FindWindowSW(&desktop, &empty, SWC_DESKTOP, &hwnd, SWFO_NEEDDISPATCH, &found);
            if (hr != S_OK || !found)
                return FAILED(hr) ? hr : E_FAIL;
            ComPtr<IServiceProvider> services;
            ComPtr<IShellBrowser> browser;
            ComPtr<IShellView> view;
            ComPtr<IDispatch> background;
            ComPtr<IShellFolderViewDual> folderView;
            ComPtr<IDispatch> application;
            if (FAILED(hr = found.As(&services)) ||
                FAILED(hr = services->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser))) ||
                FAILED(hr = browser->QueryActiveShellView(&view)) ||
                FAILED(hr = view->GetItemObject(SVGIO_BACKGROUND, IID_PPV_ARGS(&background))) ||
                FAILED(hr = background.As(&folderView)) || FAILED(hr = folderView->get_Application(&application)))
                return hr;
            return application.As(&shell);
        }

        VARIANT Text(BSTR text)
        {
            VARIANT value{};
            value.vt      = VT_BSTR;
            value.bstrVal = text;
            return value;
        }

        void OpenThroughExplorer(const std::wstring& target, const std::wstring& arguments)
        {
            HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
            if (FAILED(hr))
                return;
            {
                ComPtr<IShellDispatch2> shell;
                hr = ExplorerShell(shell);
                if (SUCCEEDED(hr))
                {
                    AllowSetForegroundWindow(ASFW_ANY); // so what opens can come to the front
                    BSTR file = SysAllocString(target.c_str());
                    BSTR args = SysAllocString(arguments.c_str());
                    BSTR verb = SysAllocString(L"open");
                    VARIANT show{};
                    show.vt   = VT_I4;
                    show.lVal = SW_SHOWNORMAL;
                    hr        = shell->ShellExecute(file, Text(args), VARIANT{}, Text(verb), show);
                    SysFreeString(verb);
                    SysFreeString(args);
                    SysFreeString(file);
                }
            }
            CoUninitialize();
            if (SUCCEEDED(hr))
                ATP_LOG_INFO("Asked Explorer to open {}", ToUtf8(target));
            else
                ATP_LOG_WARN("Couldn't open {} through Explorer (0x{:08X}); not opening it as administrator",
                             ToUtf8(target), static_cast<unsigned>(hr));
        }
    }

    InstallKind InstallKindOf(const std::filesystem::path& exeFolder)
    {
        std::error_code error;
        if (std::filesystem::exists(exeFolder / L"installed", error))
            return InstallKind::Installed;
        if (std::filesystem::exists(exeFolder / L"portable", error))
            return InstallKind::Portable;
        return InstallKind::Loose;
    }

    Rights CurrentRights()
    {
        HANDLE token = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
            return Rights::Standard;
        Rights rights = Rights::Standard;
        if (TokenElevated(token))
        {
            rights = Rights::Elevated;
        }
        else
        {
            TOKEN_ELEVATION_TYPE type = TokenElevationTypeDefault;
            DWORD size                = 0;
            if (GetTokenInformation(token, TokenElevationType, &type, sizeof(type), &size) &&
                type == TokenElevationTypeLimited)
                rights = Rights::CanElevate;
        }
        CloseHandle(token);
        return rights;
    }

    bool IsProcessElevated(DWORD pid)
    {
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!process)
            return GetLastError() == ERROR_ACCESS_DENIED;
        HANDLE token        = nullptr;
        const bool opened   = OpenProcessToken(process, TOKEN_QUERY, &token) != FALSE;
        const bool elevated = opened ? TokenElevated(token) : GetLastError() == ERROR_ACCESS_DENIED;
        if (token)
            CloseHandle(token);
        CloseHandle(process);
        return elevated;
    }

    bool RunElevated(const std::filesystem::path& file, const std::wstring& arguments)
    {
        SHELLEXECUTEINFOW info{};
        info.cbSize       = sizeof(info);
        info.fMask        = SEE_MASK_NOASYNC;
        info.lpVerb       = L"runas";
        info.lpFile       = file.c_str();
        info.lpParameters = arguments.c_str();
        info.nShow        = SW_SHOWNORMAL;
        return ShellExecuteExW(&info) != FALSE;
    }

    bool OpenAsUser(const std::wstring& target, const std::wstring& arguments)
    {
        if (IsElevated())
        {
            std::thread([target, arguments] { OpenThroughExplorer(target, arguments); }).detach();
            return true;
        }
        SHELLEXECUTEINFOW info{};
        info.cbSize       = sizeof(info);
        info.fMask        = SEE_MASK_ASYNCOK | SEE_MASK_FLAG_NO_UI;
        info.lpVerb       = L"open";
        info.lpFile       = target.c_str();
        info.lpParameters = arguments.empty() ? nullptr : arguments.c_str();
        info.nShow        = SW_SHOWNORMAL;
        const bool ok     = ShellExecuteExW(&info) != FALSE;
        if (!ok)
            ATP_LOG_WARN("Couldn't open {} (error {})", ToUtf8(target), GetLastError());
        return ok;
    }
}
