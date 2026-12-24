#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace AltTabPlus::Engine
{
    // The one list of what the user's settings folder holds, used by everything that treats the
    // folder as a whole: backups, moving the folder, uninstalling and watching it for changes.
    // A new kind of user file is added here and nowhere else. Constant data; any thread.
    struct UserFile
    {
        std::wstring_view name;     // in the settings folder
        std::string_view backupKey; // in a .alttabplus backup
        bool watched;               // a change made outside the app is loaded straight away
    };
    // settings.json comes last: restoring it makes the app reload, and by then the rest is there.
    inline constexpr UserFile kUserFiles[] = {
        {L"canvas.json", "canvas", false}, // written on every drag; only the engine reads it
        {L"rules.json", "rules", true},       {L"profiles.json", "profiles", true},
        {L"presets.json", "presets", true},   {L"workspaces.json", "workspaces", true},
        {L"settings.json", "settings", true},
    };

    // Folders of the user's own files. Themes, layouts and keymaps are the catalog's kinds;
    // components are card parts; packages are installed as they came (pictures included).
    inline constexpr std::wstring_view kUserFolders[] = {L"themes", L"layouts", L"keymaps", L"components", L"packages"};

    // Files that hold window titles or what the user typed. They always stay in the local
    // folder, never in a synced one or a backup, and uninstalling always removes them.
    inline constexpr std::wstring_view kPrivateFiles[] = {L"search-history.json", L"history.json"};

    // Whether a change to `path` means the settings should be loaded again: a watched file of
    // `folder`, or anything inside one of its user folders.
    bool IsWatchedUserFile(const std::filesystem::path& folder, const std::filesystem::path& path);

    // Whether a file or folder directly in a settings folder is AltTabPlus's: the lists above with
    // their kept copies (`rules.invalid.json`, `settings.v1.json`…), schemas, logs and the like.
    bool IsAltTabPlusEntry(const std::wstring& name);
}
