#include "Installer.h"

#include <ole2.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <fstream>
#include <set>
#include <vector>

#include "AltTabPlus.Common/StartupTask.h"

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")

namespace AltTabPlus::Setup
{
    namespace
    {
        namespace fs = std::filesystem;
        using Microsoft::WRL::ComPtr;

        fs::path KnownFolder(REFKNOWNFOLDERID id)
        {
            PWSTR text = nullptr;
            fs::path path;
            if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &text)))
                path = text;
            CoTaskMemFree(text);
            return path;
        }

        std::wstring ReadString(HKEY root, const std::wstring& key, const wchar_t* name)
        {
            wchar_t text[1024] = {};
            DWORD size         = sizeof(text);
            return RegGetValueW(root, key.c_str(), name, RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, text, &size) ==
                           ERROR_SUCCESS
                       ? std::wstring(text)
                       : std::wstring();
        }

        // Lower case, to compare names the way the file system does.
        std::wstring Key(const fs::path& path)
        {
            std::wstring text = path.wstring();
            CharLowerBuffW(text.data(), static_cast<DWORD>(text.size()));
            return text;
        }

        // Deletes what can go now; the rest (an exe still running) goes when Windows restarts.
        void DeleteOrLater(const fs::path& folder)
        {
            std::error_code error;
            fs::remove_all(folder, error);
            if (!fs::exists(folder, error))
                return;
            std::vector<fs::path> left;
            for (const auto& entry : fs::recursive_directory_iterator(folder, error))
                left.push_back(entry.path());
            std::reverse(left.begin(), left.end()); // contents before their folder
            left.push_back(folder);
            for (const auto& path : left)
            {
                if (!fs::remove(path, error))
                    MoveFileExW(path.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
            }
        }
    }

    bool InstallFiles(const Payload& files, const fs::path& folder, const std::function<void(int percent)>& progress)
    {
        std::error_code error;
        fs::create_directories(folder, error);
        if (error)
            return false;
        // A name nothing else has, so a leftover from last time can't be in the way.
        const fs::path old = folder / (L".old-" + std::to_wstring(GetTickCount64()));

        std::vector<std::pair<fs::path, fs::path>> moved; // from, to
        std::vector<fs::path> written;
        const auto undo = [&]
        {
            std::error_code ignored;
            for (const auto& path : written)
                fs::remove(path, ignored);
            for (auto it = moved.rbegin(); it != moved.rend(); ++it)
                fs::rename(it->second, it->first, ignored);
            fs::remove_all(old, ignored);
            return false;
        };

        // Everything that's there now moves aside: files the new version no longer has go too.
        std::vector<fs::path> existing;
        for (auto it = fs::recursive_directory_iterator(folder, error); it != fs::recursive_directory_iterator(); ++it)
        {
            if (it->is_directory() && it->path().filename().wstring().starts_with(L".old-"))
            {
                it.disable_recursion_pending();
                DeleteOrLater(it->path());
            }
            else if (it->is_regular_file())
            {
                existing.push_back(it->path());
            }
        }
        for (const auto& path : existing)
        {
            const fs::path target = old / fs::relative(path, folder);
            fs::create_directories(target.parent_path(), error);
            fs::rename(path, target, error);
            if (error)
                return undo();
            moved.emplace_back(path, target);
        }

        std::size_t done = 0;
        for (const auto& file : files)
        {
            const fs::path target = folder / file.name;
            fs::create_directories(target.parent_path(), error);
            written.push_back(target);
            std::ofstream stream(target, std::ios::binary | std::ios::trunc);
            stream.write(reinterpret_cast<const char*>(file.data.data()),
                         static_cast<std::streamsize>(file.data.size()));
            stream.close();
            if (!stream)
                return undo();
            if (progress)
                progress(static_cast<int>(++done * 100 / files.size()));
        }
        DeleteOrLater(old);
        return true;
    }

    bool WriteUninstallEntry(HKEY root, const std::wstring& key, const UninstallEntry& entry)
    {
        HKEY opened = nullptr;
        if (RegCreateKeyExW(root, key.c_str(), 0, nullptr, 0, KEY_WRITE | KEY_WOW64_64KEY, nullptr, &opened, nullptr) !=
            ERROR_SUCCESS)
            return false;
        bool ok           = true;
        const auto string = [&](const wchar_t* name, const std::wstring& value)
        {
            ok = RegSetValueExW(opened, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                                static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS &&
                 ok;
        };
        const auto number = [&](const wchar_t* name, DWORD value)
        {
            ok = RegSetValueExW(opened, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value)) ==
                     ERROR_SUCCESS &&
                 ok;
        };
        std::uint64_t bytes = 0;
        std::error_code error;
        for (const auto& file : fs::recursive_directory_iterator(entry.folder, error))
        {
            if (file.is_regular_file())
                bytes += file.file_size();
        }
        const std::wstring uninstall = L"\"" + (entry.folder / kUninstallExe).wstring() + L"\" --uninstall";
        string(L"DisplayName", L"AltTab+");
        string(L"DisplayVersion", entry.version);
        string(L"DisplayIcon", (entry.folder / kAppExe).wstring());
        string(L"Publisher", L"Reuben Miller");
        string(L"InstallLocation", entry.folder.wstring());
        string(L"UninstallString", uninstall);
        string(L"QuietUninstallString", uninstall + L" --quiet");
        string(L"URLInfoAbout", L"https://github.com/Reuben-Miller-03/AltTabPlus");
        number(L"EstimatedSize", static_cast<DWORD>(bytes / 1024));
        number(L"NoModify", 1);
        number(L"NoRepair", 1);
        RegCloseKey(opened);
        return ok;
    }

    fs::path InstalledFolder(HKEY root, const std::wstring& key)
    {
        return ReadString(root, key, L"InstallLocation");
    }

    std::wstring InstalledVersion(HKEY root, const std::wstring& key)
    {
        return ReadString(root, key, L"DisplayVersion");
    }

    bool WriteShortcut(const fs::path& link, const fs::path& exe)
    {
        ComPtr<IShellLinkW> shortcut;
        ComPtr<IPersistFile> file;
        return SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&shortcut))) &&
               SUCCEEDED(shortcut->SetPath(exe.c_str())) && SUCCEEDED(shortcut->SetArguments(L"--settings")) &&
               SUCCEEDED(shortcut->SetWorkingDirectory(exe.parent_path().c_str())) &&
               SUCCEEDED(shortcut->SetDescription(L"A faster, customisable Alt+Tab")) &&
               SUCCEEDED(shortcut.As(&file)) && SUCCEEDED(file->Save(link.c_str(), TRUE));
    }

    fs::path StartMenuShortcut()
    {
        return KnownFolder(FOLDERID_CommonPrograms) / L"AltTab+.lnk";
    }

    fs::path DefaultFolder()
    {
        return KnownFolder(FOLDERID_ProgramFiles) / L"AltTabPlus";
    }

    bool CloseRunningApp()
    {
        // The app's notification-area window takes WM_CLOSE as Quit (TrayIcon.cpp).
        for (int i = 0; i < 4; ++i)
        {
            const HWND window = FindWindowW(L"AltTabPlus.TrayWindow", nullptr);
            if (!window)
                return true;
            DWORD pid = 0;
            GetWindowThreadProcessId(window, &pid);
            const HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
            PostMessageW(window, WM_CLOSE, 0, 0);
            if (process)
            {
                WaitForSingleObject(process, 5000);
                CloseHandle(process);
            }
        }
        return FindWindowW(L"AltTabPlus.TrayWindow", nullptr) == nullptr;
    }

    std::wstring Install(const Payload& files, const InstallOptions& options,
                         const std::function<void(int percent)>& progress)
    {
        if (!CloseRunningApp())
            return L"AltTab+ is running and didn't close. Quit it from its icon in the notification area, then try "
                   L"again.";
        if (!InstallFiles(files, options.folder, progress))
            return L"The files couldn't be written to " + options.folder.wstring() + L". Nothing was changed.";
        // From here the app is usable, so later problems are reported but don't undo it.
        const fs::path exe = options.folder / kAppExe;
        std::wstring problems;
        if (!WriteUninstallEntry(HKEY_LOCAL_MACHINE, kUninstallKey, {options.version, options.folder}))
            problems += L"\nIt couldn't be added to Windows' list of installed apps.";
        if (!WriteShortcut(StartMenuShortcut(), exe))
            problems += L"\nThe Start menu shortcut couldn't be made.";
        if (!Common::StartupTask().Register(exe, options.startWithWindows))
            problems += L"\nWindows didn't accept the scheduled task, so AltTab+ will ask for permission each time "
                        L"it starts.";
        return problems.empty() ? problems : L"AltTab+ is installed, but:" + problems;
    }

    std::wstring Uninstall(const fs::path& folder, bool removeSettings)
    {
        if (!CloseRunningApp())
            return L"AltTab+ is running and didn't close. Quit it from its icon in the notification area, then try "
                   L"again.";
        // The app cleans up what belongs to the user (AltTabPlus_UI.exe --uninstall).
        const fs::path exe = folder / kAppExe;
        std::wstring command =
            L"\"" + exe.wstring() + L"\" --uninstall " + (removeSettings ? L"--remove-settings" : L"--keep-settings");
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION process{};
        if (CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, folder.c_str(), &startup,
                           &process))
        {
            WaitForSingleObject(process.hProcess, 60000);
            CloseHandle(process.hProcess);
            CloseHandle(process.hThread);
        }
        std::error_code error;
        Common::StartupTask::RemoveAll();
        fs::remove(StartMenuShortcut(), error);
        DeleteOrLater(folder);
        RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kUninstallKey, KEY_WOW64_64KEY, 0);
        return {};
    }
}
