// AltTabPlus-<version>-setup-<x64|arm64>.exe: installs the app into Program Files and registers the task
// that runs it as administrator. The same exe without a payload is installed as Uninstall.exe.
//
//   setup.exe [--quiet] [--no-startup] [--no-launch]
//   Uninstall.exe [--uninstall] [--quiet] [--remove-settings]
//
// The build puts the payload in: AltTabPlus.Tests.exe --pack-setup <stub> <app folder> <out.exe>.
#include <Windows.h>

#include <objbase.h>

#include <commctrl.h>
#include <sddl.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "AltTabPlus.Common/StartupTask.h"
#include "AltTabPlus.Common/Version.h"
#include "Installer.h"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "user32.lib")

using namespace AltTabPlus;
namespace fs = std::filesystem;

namespace
{
    constexpr int kInstallButton = 100;
#if defined(_M_ARM64)
    constexpr const wchar_t* kArchitecture = L"arm64";
#else
    constexpr const wchar_t* kArchitecture = L"x64";
#endif

    struct Arguments
    {
        std::vector<std::wstring> all;
        bool Has(std::wstring_view name) const { return std::find(all.begin(), all.end(), name) != all.end(); }
        std::wstring After(std::wstring_view name) const
        {
            const auto it = std::find(all.begin(), all.end(), name);
            return it == all.end() || it + 1 == all.end() ? std::wstring() : *(it + 1);
        }
    };

    Arguments ReadArguments()
    {
        int count     = 0;
        LPWSTR* texts = CommandLineToArgvW(GetCommandLineW(), &count);
        Arguments arguments;
        if (texts)
            arguments.all.assign(texts + 1, texts + count);
        LocalFree(texts);
        return arguments;
    }

    fs::path OwnPath()
    {
        wchar_t path[MAX_PATH * 2] = {};
        GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
        return path;
    }

    std::wstring Version()
    {
        const std::string_view version = Common::kVersion;
        return {version.begin(), version.end()};
    }

    void Show(const wchar_t* title, const std::wstring& text, PCWSTR icon)
    {
        TaskDialog(nullptr, GetModuleHandleW(nullptr), L"AltTab+ Setup", title, text.c_str(), TDCBF_CLOSE_BUTTON, icon,
                   nullptr);
    }

    // One dialog that turns from the question into the progress bar and then closes.
    struct Wizard
    {
        TASKDIALOGCONFIG progressPage{sizeof(progressPage)};
        std::function<std::wstring(const std::function<void(int)>&)> work;
        std::atomic<bool> checked{true};
        std::thread worker;
        std::wstring problem;
        bool done = false;

        static HRESULT CALLBACK Question(HWND window, UINT message, WPARAM wParam, LPARAM, LONG_PTR data)
        {
            auto& self = *reinterpret_cast<Wizard*>(data);
            if (message == TDN_VERIFICATION_CLICKED)
                self.checked = wParam != 0;
            if (message == TDN_BUTTON_CLICKED && wParam == kInstallButton)
            {
                SendMessageW(window, TDM_NAVIGATE_PAGE, 0, reinterpret_cast<LPARAM>(&self.progressPage));
                return S_FALSE; // the dialog stays open, on the progress page
            }
            return S_OK;
        }

        static HRESULT CALLBACK Progress(HWND window, UINT message, WPARAM, LPARAM, LONG_PTR data)
        {
            auto& self = *reinterpret_cast<Wizard*>(data);
            if (message == TDN_NAVIGATED)
            {
                SendMessageW(window, TDM_ENABLE_BUTTON, IDCANCEL, FALSE); // never half installed
                self.worker = std::thread(
                    [&self, window]
                    {
                        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
                        self.problem      = self.work(
                            [window](int percent)
                            { PostMessageW(window, TDM_SET_PROGRESS_BAR_POS, static_cast<WPARAM>(percent), 0); });
                        if (SUCCEEDED(com))
                            CoUninitialize();
                        self.done = true;
                        PostMessageW(window, TDM_ENABLE_BUTTON, IDCANCEL, TRUE);
                        PostMessageW(window, TDM_CLICK_BUTTON, IDCANCEL, 0);
                    });
            }
            if (message == TDN_BUTTON_CLICKED)
                return self.done ? S_OK : S_FALSE;
            return S_OK;
        }

        // False if the user cancelled.
        bool Run(const std::wstring& title, const std::wstring& text, const wchar_t* button, const wchar_t* checkbox,
                 bool checkedAtFirst, const wchar_t* working)
        {
            const TASKDIALOG_BUTTON go{kInstallButton, button};
            checked = checkedAtFirst;
            TASKDIALOGCONFIG page{sizeof(page)};
            page.hInstance           = GetModuleHandleW(nullptr);
            page.dwFlags             = checkedAtFirst ? TDF_VERIFICATION_FLAG_CHECKED : 0;
            page.dwCommonButtons     = TDCBF_CANCEL_BUTTON;
            page.pszWindowTitle      = L"AltTab+ Setup";
            page.pszMainIcon         = MAKEINTRESOURCEW(1);
            page.pszMainInstruction  = title.c_str();
            page.pszContent          = text.c_str();
            page.cButtons            = 1;
            page.pButtons            = &go;
            page.nDefaultButton      = kInstallButton;
            page.pszVerificationText = checkbox;
            page.pfCallback          = &Wizard::Question;
            page.lpCallbackData      = reinterpret_cast<LONG_PTR>(this);

            progressPage.hInstance          = page.hInstance;
            progressPage.dwFlags            = TDF_SHOW_PROGRESS_BAR;
            progressPage.dwCommonButtons    = TDCBF_CANCEL_BUTTON;
            progressPage.pszWindowTitle     = page.pszWindowTitle;
            progressPage.pszMainIcon        = page.pszMainIcon;
            progressPage.pszMainInstruction = working;
            progressPage.pfCallback         = &Wizard::Progress;
            progressPage.lpCallbackData     = reinterpret_cast<LONG_PTR>(this);

            TaskDialogIndirect(&page, nullptr, nullptr, nullptr);
            if (worker.joinable())
                worker.join();
            return done;
        }
    };

    int InstallFlow(const Arguments& arguments)
    {
        const bool quiet   = arguments.Has(L"--quiet");
        const auto payload = Setup::OwnPayload();
        if (!payload)
        {
            if (!quiet && Setup::HasPayload())
                Show(L"This setup file is damaged", L"Download it again.", TD_ERROR_ICON);
            else if (!quiet) // straight from a build: packaging puts the app in
                Show(L"There's no app in this file",
                     L"This is the empty setup program that a build makes. Run the finished one instead: "
                     L"dist\\AltTabPlus-" +
                         Version() + L"-setup-" + kArchitecture + L".exe.",
                     TD_ERROR_ICON);
            return 1;
        }
        const std::wstring before = Setup::InstalledVersion(HKEY_LOCAL_MACHINE, Setup::kUninstallKey);
        Setup::InstallOptions options;
        options.folder  = Setup::DefaultFolder();
        options.version = Version();
        // An update keeps the choice made before.
        const Common::StartupTask task;
        options.startWithWindows = task.Exists() ? task.StartsAtSignIn() : !arguments.Has(L"--no-startup");

        std::wstring problem;
        if (quiet)
        {
            problem = Setup::Install(*payload, options, {});
        }
        else
        {
            Wizard wizard;
            wizard.work = [&](const std::function<void(int)>& progress)
            {
                options.startWithWindows = wizard.checked;
                return Setup::Install(*payload, options, progress);
            };
            const bool update = !before.empty();
            if (!wizard.Run(update ? L"Update AltTab+ to " + options.version + L"?"
                                   : L"Install AltTab+ " + options.version + L"?",
                            L"AltTab+ replaces Alt+Tab. It runs as administrator, so it also works while an "
                            L"administrator's window is in front. Windows won't ask again after this.",
                            update ? L"&Update" : L"&Install", L"&Start when I sign in to Windows",
                            options.startWithWindows, update ? L"Updating…" : L"Installing…"))
                return ERROR_CANCELLED;
            problem = wizard.problem;
        }
        const fs::path exe   = options.folder / Setup::kAppExe;
        const bool installed = fs::exists(exe) && (problem.empty() || problem.starts_with(L"AltTab+ is installed"));
        if (!problem.empty() && !quiet)
            Show(installed ? L"Almost there" : L"AltTab+ wasn't installed", problem,
                 installed ? TD_WARNING_ICON : TD_ERROR_ICON);
        if (installed && !arguments.Has(L"--no-launch"))
            Common::StartupTask().Run(quiet ? L"" : L"--settings");
        return installed ? 0 : 1;
    }

    // An exe can't delete itself, so the uninstaller works from a copy, in a folder only
    // administrators can write to (it runs with their rights).
    int RunFromCopy(const Arguments& arguments)
    {
        wchar_t windows[MAX_PATH] = {};
        GetSystemWindowsDirectoryW(windows, MAX_PATH);
        const fs::path folder =
            fs::path(windows) / L"Temp" / (L"AltTabPlus-uninstall-" + std::to_wstring(GetTickCount64()));
        SECURITY_ATTRIBUTES security{sizeof(security)};
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
                L"D:P(A;OICI;FA;;;BA)(A;OICI;FA;;;SY)", SDDL_REVISION_1, &security.lpSecurityDescriptor, nullptr))
            return 1;
        const bool made = CreateDirectoryW(folder.c_str(), &security) != FALSE;
        LocalFree(security.lpSecurityDescriptor);
        const fs::path copy = folder / Setup::kUninstallExe;
        if (!made || !CopyFileW(OwnPath().c_str(), copy.c_str(), TRUE))
            return 1;
        std::wstring command = L"\"" + copy.wstring() + L"\" --uninstall-from \"" + OwnPath().parent_path().wstring() +
                               L"\"" + (arguments.Has(L"--quiet") ? L" --quiet" : L"") +
                               (arguments.Has(L"--remove-settings") ? L" --remove-settings" : L"");
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(copy.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &startup,
                            &process))
            return 1;
        CloseHandle(process.hProcess);
        CloseHandle(process.hThread);
        return 0;
    }

    int UninstallFlow(const Arguments& arguments)
    {
        // Only a folder that is our installation: this deletes it.
        const fs::path folder = arguments.After(L"--uninstall-from");
        std::error_code error;
        if (!fs::exists(folder / Setup::kMarker, error) ||
            !fs::equivalent(folder, Setup::InstalledFolder(HKEY_LOCAL_MACHINE, Setup::kUninstallKey), error))
            return 1;
        std::wstring problem;
        const bool quiet = arguments.Has(L"--quiet");
        if (quiet)
        {
            problem = Setup::Uninstall(folder, arguments.Has(L"--remove-settings"));
        }
        else
        {
            Wizard wizard;
            wizard.work = [&](const std::function<void(int)>& progress)
            {
                progress(30);
                return Setup::Uninstall(folder, wizard.checked);
            };
            if (!wizard.Run(L"Uninstall AltTab+?", L"Windows' own Alt+Tab comes back straight away.", L"&Uninstall",
                            L"&Remove my settings, themes and layouts too", false, L"Uninstalling…"))
                return ERROR_CANCELLED;
            problem = wizard.problem;
            Show(problem.empty() ? L"AltTab+ is uninstalled" : L"AltTab+ wasn't uninstalled", problem,
                 problem.empty() ? TD_INFORMATION_ICON : TD_ERROR_ICON);
        }
        // This copy goes at the next restart.
        MoveFileExW(OwnPath().c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        MoveFileExW(OwnPath().parent_path().c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        return problem.empty() ? 0 : 1;
    }
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    // Setup is often run from Downloads: never load a DLL from beside it.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    const Arguments arguments = ReadArguments();
    const HRESULT com         = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    // The installed Uninstall.exe is this program without an app in it: opened by hand, it uninstalls.
    std::error_code error;
    const bool uninstaller = !Setup::HasPayload() && fs::exists(OwnPath().parent_path() / Setup::kMarker, error);
    const int result       = arguments.Has(L"--uninstall-from")             ? UninstallFlow(arguments)
                             : uninstaller || arguments.Has(L"--uninstall") ? RunFromCopy(arguments)
                                                                            : InstallFlow(arguments);
    if (SUCCEEDED(com))
        CoUninitialize();
    return result;
}
