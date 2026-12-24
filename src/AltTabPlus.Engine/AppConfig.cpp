#include "AppConfig.h"
#include "Startup.h"

#include <shellapi.h>

#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Settings/ConfigFile.h"
#include "Appearance.h"
#include "AltTabPlus.WindowModel/Desktops.h"
#include "OverlayModel.h"
#include "UserFiles.h"

#include <mutex>
#include <optional>

namespace AltTabPlus::Engine
{
    namespace
    {
        std::mutex g_folderLock;
        std::optional<std::filesystem::path> g_folder; // cached AppDataFolder()
    }

    std::optional<std::filesystem::path> PortableDataFolder(const std::filesystem::path& exeFolder)
    {
        std::error_code error;
        if (std::filesystem::is_regular_file(exeFolder / L"portable", error))
            return exeFolder / L"data";
        return std::nullopt;
    }

    std::filesystem::path LocalDataFolder()
    {
        static const std::optional<std::filesystem::path> portable =
            PortableDataFolder(CurrentExecutable().parent_path());
        if (portable)
            return *portable;
        wchar_t buffer[MAX_PATH] = {};
        const DWORD length       = GetEnvironmentVariableW(L"LOCALAPPDATA", buffer, MAX_PATH);
        const std::filesystem::path base =
            length > 0 && length < MAX_PATH ? std::filesystem::path(buffer) : std::filesystem::temp_directory_path();
        return base / L"AltTabPlus";
    }

    std::filesystem::path ResolveSettingsFolder(const std::filesystem::path& local)
    {
        const auto text = Settings::ReadTextFile(local / L"location.json");
        if (!text)
            return local;
        auto parsed = Settings::ParseJson(*text);
        if (!parsed || !parsed.value->is_object() || !(*parsed.value)["settingsFolder"].is_string())
        {
            ATP_LOG_WARN("location.json is damaged; using the default settings folder");
            return local;
        }
        const std::filesystem::path folder = Common::ToUtf16((*parsed.value)["settingsFolder"].get<std::string>());
        std::error_code error;
        if (!folder.is_absolute() || !std::filesystem::is_directory(folder, error))
        {
            ATP_LOG_WARN("The settings folder {} isn't available; using the default one for now",
                         Common::ToUtf8(folder.wstring()));
            return local;
        }
        return folder;
    }

    std::filesystem::path AppDataFolder()
    {
        std::lock_guard lock(g_folderLock);
        if (!g_folder)
            g_folder = ResolveSettingsFolder(LocalDataFolder());
        return *g_folder;
    }

    MoveSettingsResult MoveSettingsFolder(const std::filesystem::path& local, const std::filesystem::path& target)
    {
        MoveSettingsResult result;
        const std::filesystem::path current     = ResolveSettingsFolder(local);
        const bool toDefault                    = target.empty() || target == local;
        const std::filesystem::path destination = toDefault ? local : target;
        std::error_code error;
        if (!destination.is_absolute())
        {
            result.error = "Choose a full folder path";
            return result;
        }
        std::filesystem::create_directories(destination, error);
        if (!std::filesystem::is_directory(destination, error))
        {
            result.error = "That folder can't be created";
            return result;
        }
        if (std::filesystem::equivalent(current, destination, error))
        {
            result.ok = true;
            return result;
        }
        // Prove we can write there before pointing at it.
        const auto probe = destination / L".alttabplus-write-test";
        if (!Settings::WriteTextFileAtomic(probe, "ok"))
        {
            result.error = "AltTabPlus can't write to that folder";
            return result;
        }
        std::filesystem::remove(probe, error);

        if (std::filesystem::exists(destination / L"settings.json", error))
        {
            result.adoptedExisting = true;
        }
        else
        {
            std::vector<std::wstring_view> items(std::begin(kUserFolders), std::end(kUserFolders));
            for (const auto& file : kUserFiles)
                items.push_back(file.name); // settings.json last: it's what marks a folder as in use
            for (const auto item : items)
            {
                const auto from = current / item;
                if (!std::filesystem::exists(from, error))
                    continue;
                std::filesystem::copy(
                    from, destination / item,
                    std::filesystem::copy_options::recursive | std::filesystem::copy_options::skip_existing, error);
                if (error)
                {
                    result.error = "Copying the settings failed: " + error.message();
                    return result;
                }
            }
        }

        std::filesystem::create_directories(local, error);
        if (toDefault)
        {
            std::filesystem::remove(local / L"location.json", error);
        }
        else
        {
            Settings::Json location;
            location["settingsFolder"] = Common::ToUtf8(destination.wstring());
            if (!Settings::WriteTextFileAtomic(local / L"location.json", Settings::DumpJson(location), &result.error))
                return result;
        }
        {
            std::lock_guard lock(g_folderLock);
            g_folder.reset();
        }
        ATP_LOG_INFO("Settings folder is now {}", Common::ToUtf8(destination.wstring()));
        result.ok = true;
        return result;
    }

    MoveSettingsResult MoveSettingsFolder(const std::filesystem::path& target)
    {
        return MoveSettingsFolder(LocalDataFolder(), target);
    }

    Customization::SystemConditions QuerySystemConditions()
    {
        Customization::SystemConditions conditions;
        conditions.monitors = GetSystemMetrics(SM_CMONITORS);
        SYSTEM_POWER_STATUS power{};
        if (GetSystemPowerStatus(&power))
            conditions.onBattery = power.ACLineStatus == 0;
        SYSTEMTIME now{};
        GetLocalTime(&now);
        conditions.minuteOfDay = now.wHour * 60 + now.wMinute;
        QUERY_USER_NOTIFICATION_STATE state{};
        if (SUCCEEDED(SHQueryUserNotificationState(&state)))
            conditions.busy =
                state == QUNS_BUSY || state == QUNS_RUNNING_D3D_FULL_SCREEN || state == QUNS_PRESENTATION_MODE;
        // Only the process name of the window in front; the window itself is left alone.
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        if (HANDLE process = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : nullptr)
        {
            wchar_t path[MAX_PATH * 2];
            DWORD size = static_cast<DWORD>(std::size(path));
            if (QueryFullProcessImageNameW(process, 0, path, &size))
                conditions.foregroundProcess = std::filesystem::path(path).filename().wstring();
            CloseHandle(process);
        }
        conditions.monitorNames = WindowModel::AllMonitorNames();
        conditions.darkMode     = AppsUseDarkMode();
        // Slate mode only means something on PCs with touch (desktops can report it too).
        conditions.tablet = GetSystemMetrics(SM_MAXIMUMTOUCHES) > 0 && GetSystemMetrics(SM_CONVERTIBLESLATEMODE) == 0;
        return conditions;
    }

    ResolvedTabs ResolveTabMode(const std::string& setting, int recentCount, std::optional<unsigned long> windowsFilter)
    {
        using TabMode = SwitcherOptions::TabMode;
        if (setting == "off")
            return {TabMode::Off, recentCount};
        if (setting == "recent")
            return {TabMode::Recent, recentCount};
        if (setting == "all")
            return {TabMode::All, recentCount};
        if (setting == "byApp")
            return {TabMode::ByApp, recentCount};
        if (setting == "grouped")
            return {TabMode::Grouped, recentCount};
        switch (windowsFilter.value_or(4))
        {
        case 1:  return {TabMode::All, recentCount};
        case 2:  return {TabMode::Recent, 5};
        case 3:  return {TabMode::Off, recentCount};
        default: return {TabMode::Recent, 3};
        }
    }

    std::optional<unsigned long> WindowsAltTabFilter()
    {
        DWORD value = 0;
        DWORD size  = sizeof(value);
        if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced",
                         L"MultiTaskingAltTabFilter", RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
        {
            return std::nullopt;
        }
        return value;
    }

    SwitcherOptions::SearchOptions ReadSearchOptions(const Settings::SettingsValues& values)
    {
        SwitcherOptions::SearchOptions search;
        const std::string mode = values.GetString("search.mode");
        search.mode            = mode == "wordPrefix"  ? Search::MatchMode::WordPrefix
                                 : mode == "substring" ? Search::MatchMode::Substring
                                                       : Search::MatchMode::Fuzzy;
        search.foldAccents     = values.GetBool("search.foldAccents");
        search.typos           = values.GetBool("search.typos");
        search.pinyin          = values.GetBool("search.pinyin");
        search.processName     = values.GetBool("search.fields.processName");
        search.exePath         = values.GetBool("search.fields.exePath");
        search.monitor         = values.GetBool("search.fields.monitor");
        search.desktop         = values.GetBool("search.fields.desktop");
        search.ruleGroup       = values.GetBool("search.fields.ruleGroup");
        search.windowTitle     = values.GetBool("search.fields.windowTitle");
        search.screenText      = values.GetBool("search.fields.screenText");
        search.recency         = values.GetDouble("search.ranking.recency");
        search.frequency       = values.GetDouble("search.ranking.frequency");
        search.learn           = values.GetBool("search.learn");
        search.unified         = values.GetBool("search.unifiedResults");
        return search;
    }

    SortMode ReadSortMode(const std::string& setting)
    {
        return setting == "app"       ? SortMode::App
               : setting == "monitor" ? SortMode::Monitor
               : setting == "desktop" ? SortMode::Desktop
               : setting == "title"   ? SortMode::Title
                                      : SortMode::Recent;
    }

    AppConfig LoadAppConfig(const std::filesystem::path& folder, const Customization::SystemConditions& conditions)
    {
        Settings::SettingsRegistry registry;
        Settings::RegisterCoreSettings(registry);
        Settings::ConfigFile::Options fileOptions;
        fileOptions.path     = folder / L"settings.json";
        fileOptions.validate = [&registry](const Settings::Json& document) { return registry.Validate(document); };
        Settings::ConfigFile file(fileOptions);
        auto loaded = file.Load();

        AppConfig config;
        config.issues = std::move(loaded.issues);
        if (loaded.error)
        {
            ATP_LOG_WARN("settings.json: {}", *loaded.error);
        }
        // The active profile's settings go on top of settings.json.
        Settings::Json document = loaded.document;
        if (const auto text = Settings::ReadTextFile(folder / L"profiles.json"))
        {
            if (auto parsed = Settings::ParseJson(*text))
                config.profiles = Customization::ParseProfiles(*parsed.value, registry, &config.issues);
            else
                config.issues.push_back(
                    {Settings::ValidationIssue::Severity::Error, "", "profiles.json: " + parsed.error});
        }
        if (const auto text = Settings::ReadTextFile(folder / L"presets.json"))
        {
            if (auto parsed = Settings::ParseJson(*text))
            {
                std::vector<Settings::ValidationIssue> presetIssues;
                config.engine.presets = Customization::ParsePresets(*parsed.value, &presetIssues).presets;
                for (auto& issue : presetIssues)
                {
                    issue.path = "presets.json" + issue.path;
                    config.issues.push_back(std::move(issue));
                }
            }
            else
                config.issues.push_back(
                    {Settings::ValidationIssue::Severity::Error, "", "presets.json: " + parsed.error});
        }
        if (const auto text = Settings::ReadTextFile(folder / L"workspaces.json"))
        {
            if (auto parsed = Settings::ParseJson(*text))
            {
                std::vector<Settings::ValidationIssue> workspaceIssues;
                config.engine.workspaces = Customization::ParseWorkspaces(*parsed.value, &workspaceIssues).workspaces;
                for (auto& issue : workspaceIssues)
                {
                    issue.path = "workspaces.json" + issue.path;
                    config.issues.push_back(std::move(issue));
                }
            }
            else
                config.issues.push_back(
                    {Settings::ValidationIssue::Severity::Error, "", "workspaces.json: " + parsed.error});
        }
        const std::string chosen = Settings::SettingsValues(registry, document).GetString("profiles.active");
        config.chosenProfile     = chosen;
        const auto* profile      = Customization::ChooseProfile(config.profiles, conditions, chosen);
        if (profile)
        {
            document             = Settings::MergeJson(document, profile->settings);
            config.activeProfile = profile->name;
        }
        const Settings::SettingsValues values(registry, document);

        auto& options = config.engine;
        if (profile)
        {
            for (const auto& override : profile->monitorOverrides)
                options.monitorLayouts.push_back({Common::ToUtf16(override.monitor), override.layout});
        }
        options.customizationFolder = folder;
        // Learned searches and closed windows hold titles: they stay on this PC, never in a synced folder.
        options.localDataFolder    = folder == AppDataFolder() ? LocalDataFolder() : folder;
        options.layoutName         = values.GetString("appearance.layout");
        options.portraitLayoutName = values.GetString("appearance.portraitLayout");
        {
            using Input::MouseTriggers;
            const std::string corner = values.GetString("mouse.hotCorner");
            const std::string edge   = values.GetString("mouse.screenEdge");
            const std::string button = values.GetString("mouse.triggerButton");
            auto& triggers           = options.input.mouseTriggers;
            triggers.corner          = corner == "topLeft"       ? MouseTriggers::Corner::TopLeft
                                       : corner == "topRight"    ? MouseTriggers::Corner::TopRight
                                       : corner == "bottomLeft"  ? MouseTriggers::Corner::BottomLeft
                                       : corner == "bottomRight" ? MouseTriggers::Corner::BottomRight
                                                                 : MouseTriggers::Corner::None;
            triggers.edge            = edge == "top"      ? MouseTriggers::Edge::Top
                                       : edge == "bottom" ? MouseTriggers::Edge::Bottom
                                       : edge == "left"   ? MouseTriggers::Edge::Left
                                       : edge == "right"  ? MouseTriggers::Edge::Right
                                                          : MouseTriggers::Edge::None;
            triggers.button          = button == "back"      ? MouseTriggers::Button::Back
                                       : button == "forward" ? MouseTriggers::Button::Forward
                                                             : MouseTriggers::Button::None;
        }
        {
            const auto fingers = [&](const char* key)
            {
                const std::string value = values.GetString(key);
                return value == "threeFingers" ? 3 : value == "fourFingers" ? 4 : 0;
            };
            options.devices.touchpadFingers    = fingers("gestures.touchpad");
            options.devices.touchScreenFingers = fingers("gestures.touchScreen");
            options.devices.gamepad            = values.GetBool("gestures.controller");
        }
        options.themeName                  = values.GetString("appearance.theme");
        options.textScale                  = values.GetDouble("appearance.textScale");
        options.previewScale               = values.GetDouble("appearance.previewScale");
        options.keymapName                 = values.GetString("input.keymap");
        options.switcher.showDelay         = std::chrono::milliseconds(values.GetInt("switcher.showDelayMs"));
        options.switcher.stickyIdleTimeout = std::chrono::seconds(values.GetInt("switcher.stickyIdleTimeoutSeconds"));
        const std::string colorMode        = values.GetString("appearance.colorMode");
        if (colorMode != "system")
        {
            options.darkMode = colorMode == "dark";
        }
        for (const auto& process : values.GetStringList("input.excludedProcesses"))
        {
            options.input.excludedProcesses.push_back(Common::ToUtf16(process));
        }

        const std::string fastKey       = values.GetString("search.fastKey");
        options.input.fastSearchKey     = fastKey == "capsLock"    ? std::uint8_t{VK_CAPITAL}
                                          : fastKey == "rightCtrl" ? std::uint8_t{VK_RCONTROL}
                                          : fastKey == "rightAlt"  ? std::uint8_t{VK_RMENU}
                                                                   : std::uint8_t{0};
        options.switcher.predict        = values.GetBool("switcher.predict");
        options.switcher.oneEntryPerApp = values.GetBool("switcher.oneEntryPerApp");
        options.switcher.desktopEntry   = values.GetBool("switcher.desktopEntry");
        options.switcher.gameMode       = values.GetBool("switcher.gameMode");
        options.switcher.soundBadges    = values.GetBool("appearance.soundBadges");
        options.switcher.peek           = values.GetBool("appearance.peek");
        options.switcher.peekDelay      = std::chrono::milliseconds(values.GetInt("appearance.peekDelayMs"));
        options.siteIcons               = values.GetBool("tabs.siteIcons");
        options.saveAddresses           = values.GetBool("tabs.saveAddresses");
        options.winTab                  = values.GetBool("input.winTab");
        for (const auto& text : values.GetStringList("windows.positions"))
        {
            if (auto position = ParsePosition(text))
                options.positions.push_back(std::move(*position));
            else
                config.issues.push_back({Settings::ValidationIssue::Severity::Warning, "/windows/positions",
                                         "\"" + text +
                                             "\" isn't a position. Write a name, then left, top, width and "
                                             "height in percent: Reading = 20 0 60 100"});
        }
        // Game mode needs the key that the other setting would leave to the game.
        options.input.passThroughFullscreen =
            values.GetBool("input.passThroughFullscreen") && !options.switcher.gameMode;
        config.logLevel = Common::Log::ParseLevel(values.GetString("logging.level")).value_or(Common::Log::Level::Info);

        const std::string hints       = values.GetString("hints.mode");
        using HintMode                = SwitcherOptions::HintMode;
        options.switcher.hintMode     = hints == "off"      ? HintMode::Off
                                        : hints == "always" ? HintMode::Always
                                                            : HintMode::OnKey;
        options.switcher.hintAlphabet = Common::ToUtf16(values.GetString("hints.alphabet"));
        config.hoverSelect            = values.GetBool("mouse.hoverSelect");
        config.showPerformance        = values.GetBool("advanced.showPerformance");
        config.language               = values.GetString("general.language");
        config.checkForUpdates        = values.GetBool("general.checkForUpdates");
        config.autoUpdate             = values.GetBool("general.autoUpdate");
        config.adminNotice            = values.GetBool("general.adminNotice");
        options.switcher.monitorOnly  = values.GetBool("windows.currentMonitorOnly");
        const auto tabs = ResolveTabMode(values.GetString("tabs.mode"),
                                         static_cast<int>(values.GetInt("tabs.recentCount")), WindowsAltTabFilter());
        options.switcher.tabMode    = tabs.mode;
        options.switcher.recentTabs = tabs.recent;
        options.switcher.springLoad = std::chrono::milliseconds(values.GetInt("tabs.springLoadMs"));
        options.switcher.search     = ReadSearchOptions(values);
        options.switcher.sort       = ReadSortMode(values.GetString("switcher.sort"));
        options.switcher.showClosed = values.GetBool("history.inSwitcher");
        options.persistHistory      = values.GetBool("history.persist");
        for (const char* source : {"extension", "edge", "chrome", "explorer", "terminal", "notepad", "firefox"})
        {
            if (values.GetBool(std::string("tabs.") + source))
                options.tabSources.emplace_back(source);
        }
        config.appIdentity =
            values.GetString("windows.appIdentity") == "executable" ? AppIdentity::Executable : AppIdentity::AppId;
        options.eligibility.includeShellCloaked = values.GetBool("windows.includeOtherDesktops");
        options.eligibility.includeUntitled     = values.GetBool("windows.includeUntitled");
        config.hoverDelay                       = std::chrono::milliseconds(values.GetInt("mouse.hoverDelayMs"));

        config.lastFramePreviews = values.GetBool("appearance.lastFramePreviews");
        config.automation        = values.GetBool("automation.enabled");
        const std::string motion = values.GetString("appearance.reducedMotion");
        if (motion == "system")
        {
            BOOL animations = TRUE;
            SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
            config.reducedMotion = !animations;
        }
        else
        {
            config.reducedMotion = motion == "on";
        }
        return config;
    }
}
