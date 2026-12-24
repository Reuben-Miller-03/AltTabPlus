#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "Startup.h"

namespace AltTabPlus::Engine
{
    // Cleaning up after AltTabPlus, for an uninstaller or a portable
    // user: AltTabPlus_UI.exe --uninstall. The keyboard and mouse hooks need nothing: Windows
    // removes them when the process ends, and the app unhooks on every exit path anyway.
    struct UninstallPlan
    {
        // Logs, crash dumps, location.json, search memory and closed windows (always removed).
        std::filesystem::path localFolder;
        std::filesystem::path settingsFolder; // the user's files (UserFiles.h)
        bool removeSettings = false;          // the user chose to remove their settings too
        StartupRegistration startup;          // the Start with Windows entry (always removed)
        // Also always removed: the browser extension's host registration (localFolderrowser).
    };

    struct UninstallResult
    {
        bool ok = true;
        std::vector<std::string> problems; // what couldn't be removed (e.g. a file in use)
    };

    // Removes the startup entry, the local folder and, if asked, the settings folder. A settings
    // folder somewhere else (e.g. OneDrive) is only removed when asked, and never if it holds
    // anything that isn't AltTabPlus's (it's someone's synced folder, not ours to empty).
    UninstallResult Uninstall(const UninstallPlan& plan);
}
