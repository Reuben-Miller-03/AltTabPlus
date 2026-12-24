#pragma once

#include <Windows.h>

#include <filesystem>
#include <functional>
#include <string>

#include "Payload.h"

namespace AltTabPlus::Setup
{
    // What setup does, one step per function so each can be tested on a temporary folder or key.
    // Needs administrator rights for the real places. Steps return false on failure; Install
    // undoes what it did.

    inline constexpr const wchar_t* kAppExe       = L"AltTabPlus_UI.exe";
    inline constexpr const wchar_t* kUninstallExe = L"Uninstall.exe";
    inline constexpr const wchar_t* kMarker       = L"installed"; // Common::InstallKindOf
    inline constexpr const wchar_t* kUninstallKey =
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\AltTabPlus";

    // Puts the files in `folder`, replacing an older version. What was there is moved aside
    // first, which works even for an exe that's running (the browser extension's host stays
    // open with the browser), and moved back if anything fails.
    bool InstallFiles(const Payload& files, const std::filesystem::path& folder,
                      const std::function<void(int percent)>& progress = {});

    struct UninstallEntry // Settings > Apps > Installed apps
    {
        std::wstring version;
        std::filesystem::path folder;
    };
    bool WriteUninstallEntry(HKEY root, const std::wstring& key, const UninstallEntry& entry);
    // Where the installed copy is, from its entry; empty if there's none.
    std::filesystem::path InstalledFolder(HKEY root, const std::wstring& key);
    std::wstring InstalledVersion(HKEY root, const std::wstring& key);

    bool WriteShortcut(const std::filesystem::path& link, const std::filesystem::path& exe);
    std::filesystem::path StartMenuShortcut();
    std::filesystem::path DefaultFolder(); // C:\Program Files\AltTabPlus

    // Asks the running app (in this session) to quit and waits. True once it has gone.
    bool CloseRunningApp();

    struct InstallOptions
    {
        std::filesystem::path folder;
        bool startWithWindows = true;
        std::wstring version;
    };
    // Empty on success, else what went wrong, for the user.
    std::wstring Install(const Payload& files, const InstallOptions& options,
                         const std::function<void(int percent)>& progress);
    std::wstring Uninstall(const std::filesystem::path& folder, bool removeSettings);
}
