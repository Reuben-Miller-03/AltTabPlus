#pragma once

#include <chrono>
#include <filesystem>
#include <optional>
#include <vector>

#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Customization/Profiles.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"
#include "EngineCore.h"
#include "OverlayModel.h"

namespace AltTabPlus::Engine
{
    // %LOCALAPPDATA%\AltTabPlus: logs, crash dumps and the pointer to the settings folder.
    // Always on this PC. A portable copy (PortableDataFolder) keeps everything next to the exe.
    std::filesystem::path LocalDataFolder();

    // Portable mode: a file named "portable" next to the exe means
    // settings, logs and crash dumps live in "<exe folder>\data" instead, so the app can run
    // from a USB stick or a synced folder without touching the PC. Returns that folder, or
    // nothing when not portable.
    std::optional<std::filesystem::path> PortableDataFolder(const std::filesystem::path& exeFolder);

    // The settings folder: settings.json and the user's other files and folders (UserFiles.h).
    // LocalDataFolder() unless the user moved it (e.g. into OneDrive to sync between PCs); then
    // `<local>/location.json` names it. If that folder isn't available (a drive that isn't
    // connected), the local folder is used for now. Cached; any thread.
    std::filesystem::path AppDataFolder();

    // The settings folder `local`/location.json points to (`local` itself if none). Exposed for tests.
    std::filesystem::path ResolveSettingsFolder(const std::filesystem::path& local);

    struct MoveSettingsResult
    {
        bool ok = false;
        std::string error;
        bool adoptedExisting = false; // the new folder already had settings, which are now used
    };

    // Points the app at another settings folder (empty or `local` = back to the default).
    // Settings and user files are copied there unless it already has a settings.json, in which
    // case those settings are used instead (joining a folder another PC already syncs). Nothing
    // is deleted from the old folder. The caller restarts its file watcher and reloads.
    MoveSettingsResult MoveSettingsFolder(const std::filesystem::path& local, const std::filesystem::path& target);
    MoveSettingsResult MoveSettingsFolder(const std::filesystem::path& target); // uses LocalDataFolder()

    // The app's configuration from settings.json: engine options plus
    // what the UI needs. A missing or broken file gives the defaults (problems in `issues`).
    struct AppConfig
    {
        EngineCore::Options engine;
        bool reducedMotion          = false; // resolved: the setting, or Windows' animation setting
        bool hoverSelect            = false;
        bool showPerformance        = false;                    // timings drawn in the overlay
        bool lastFramePreviews      = true;                     // keep pictures of windows for when they're minimised
        std::string language        = "system";                 // general.language, applied at startup
        Common::Log::Level logLevel = Common::Log::Level::Info; // logging.level (apply with Log::SetLevel)
        bool checkForUpdates        = true;
        bool autoUpdate             = true;  // general.autoUpdate (the installed app only)
        bool adminNotice            = true;  // general.adminNotice: say when an administrator's window blocks Alt+Tab
        bool automation             = false; // automation.enabled: the local pipe API
        AppIdentity appIdentity     = AppIdentity::AppId; // windows.appIdentity (apply with SetAppIdentity)
        std::chrono::milliseconds hoverDelay{250};
        std::vector<Settings::ValidationIssue> issues;
        // profiles.json, and the profile whose settings are laid over settings.json ("" = none).
        Customization::ProfilesDocument profiles;
        std::string activeProfile;
        std::string chosenProfile; // the "profiles.active" setting ("" = automatic)
    };

    // The tabs setting ("auto", "off", "recent", "all", "byApp") as a mode and a count. "auto"
    // follows Windows' "Show tabs from apps" (MultiTaskingAltTabFilter: 1 all tabs, 2 the 5 most
    // recent, 3 none, 4 or unset the 3 most recent).
    struct ResolvedTabs
    {
        SwitcherOptions::TabMode mode = SwitcherOptions::TabMode::Off;
        int recent                    = 3;
    };
    ResolvedTabs ResolveTabMode(const std::string& setting, int recentCount,
                                std::optional<unsigned long> windowsFilter);
    std::optional<unsigned long> WindowsAltTabFilter(); // Windows' value, if it's set

    // The search.* settings and switcher.sort.
    SwitcherOptions::SearchOptions ReadSearchOptions(const Settings::SettingsValues& values);
    SortMode ReadSortMode(const std::string& setting);

    // What the PC is doing now, for automatic profiles: monitor count, battery, local time,
    // presentation/full-screen/do-not-disturb, and the foreground app's process name.
    Customization::SystemConditions QuerySystemConditions();

    // Reads settings.json, then lays the active profile (the "profiles.active" setting, or the
    // first automatic profile whose conditions hold in `conditions`) over it.
    AppConfig LoadAppConfig(const std::filesystem::path& folder               = AppDataFolder(),
                            const Customization::SystemConditions& conditions = QuerySystemConditions());
}
