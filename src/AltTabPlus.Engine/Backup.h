#pragma once

#include <filesystem>
#include <string>

#include "AltTabPlus.Settings/Json.h"

namespace AltTabPlus::Engine
{
    // Backups of a settings folder: every file in kUserFiles (UserFiles.h)
    // and every user theme, layout, keymap and card part, in one ".alttabplus" JSON file:
    //
    //   {"format": "alttabplus-backup", "version": 1, "created": "2026-10-29T08:00:00Z",
    //    "settings": {...}, "canvas": {...}, "rules": {...}, "profiles": {...}, "presets": {...},
    //    "workspaces": {...}, "themes": {"name": {...}}, "layouts": {...}, "keymaps": {...},
    //    "components": {...}}
    //
    // Every part is optional. Installed packages, pictures and videos aren't included.
    // Plain JSON, so it diffs and survives being emailed. File-system work only; any thread.
    inline constexpr std::string_view kBackupFormat     = "alttabplus-backup";
    inline constexpr std::wstring_view kBackupExtension = L".alttabplus";

    Settings::Json CreateBackup(const std::filesystem::path& folder);
    bool WriteBackup(const std::filesystem::path& folder, const std::filesystem::path& destination,
                     std::string* error = nullptr);

    struct RestoreResult
    {
        bool ok = false;
        std::string error;
        int files = 0;                    // files written
        std::filesystem::path safetyCopy; // backup of what was there before, in <folder>/backups
    };

    // Restores a backup into `folder`. First saves the current state to
    // <folder>/backups/before-restore-<time>.alttabplus, so a restore can always be undone. Files
    // in the backup replace files of the same name; other user files are kept. Entries with
    // unsafe or built-in names are skipped.
    RestoreResult RestoreBackup(const std::filesystem::path& folder, const Settings::Json& backup);
    RestoreResult RestoreBackupFile(const std::filesystem::path& folder, const std::filesystem::path& source);
}
