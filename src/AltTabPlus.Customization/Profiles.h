#pragma once

#include <optional>
#include <string>
#include <vector>

#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"

namespace AltTabPlus::Customization
{
    // A named set of setting overrides, e.g. "Presentation" with a
    // high-contrast theme, or "Gaming" with the hook passing Alt+Tab through. `settings` is a
    // partial settings.json laid over the real one. With a `when`, the profile switches on by
    // itself while every condition in it holds; without one it's only used when chosen.
    struct Profile
    {
        std::string name;
        Settings::Json settings = Settings::Json::object();

        struct When
        {
            std::optional<int> minMonitors;
            std::optional<int> maxMonitors;
            std::optional<bool> onBattery; // "power": "battery" / "ac"
            std::optional<int> fromMinute; // "time": {"from": "22:00", "to": "07:00"}, minutes
            std::optional<int> toMinute;   //   after midnight; may wrap past midnight
            std::optional<bool> busy;      // presentation mode, full-screen app or do not disturb
            std::string app;               // foreground process name, wildcards allowed
            std::string monitor;           // a connected monitor's name or device id, wildcards allowed
            std::optional<bool> darkMode;  // "theme": "dark" / "light" (Windows' app mode)
            std::optional<bool> tablet;    // "posture": "tablet" / "laptop" (2-in-1 PCs)
            bool Empty() const noexcept
            {
                return !minMonitors && !maxMonitors && !onBattery && !fromMinute && !busy && app.empty() &&
                       monitor.empty() && !darkMode && !tablet;
            }
        };
        std::optional<When> when;

        // A different layout on particular monitors while this profile is active,
        // e.g. the ultrawide at the office: {"match": {"monitor": "*U3419W*"},
        // "settings": {"appearance": {"layout": "row"}}}. Only appearance.layout differs per
        // monitor for now; other settings are reported and ignored.
        struct MonitorOverride
        {
            std::string monitor; // wildcard on the monitor's name or device id
            std::string layout;
        };
        std::vector<MonitorOverride> monitorOverrides;
        // A workspace (workspaces.json) restored when this profile becomes active.
        std::string workspace;
    };

    struct ProfilesDocument
    {
        std::vector<Profile> profiles;
    };

    // The state of the PC that automatic profiles look at (Engine::QuerySystemConditions).
    struct SystemConditions
    {
        int monitors    = 1;
        bool onBattery  = false;
        int minuteOfDay = 12 * 60;
        bool busy       = false;
        std::wstring foregroundProcess; // "game.exe"
        // Every connected monitor's friendly name and device id ("DELL U3419W",
        // "MONITOR\\DELA0F1\\{…}"), from EnumDisplayDevices.
        std::vector<std::wstring> monitorNames;
        bool darkMode = false;
        bool tablet   = false;
    };

    // Why each profile would or wouldn't be used now ("Test now" in the profile editor).
    struct ProfileVerdict
    {
        std::string name;
        bool chosen    = false;           // picked by hand (the "profiles.active" setting)
        bool automatic = false;           // has conditions
        bool holds     = false;           // all its conditions hold now
        bool wins      = false;           // the one ChooseProfile picks
        std::vector<std::string> failing; // the conditions that don't hold: "monitors", "power", …
    };
    std::vector<ProfileVerdict> TestProfiles(const ProfilesDocument& document, const SystemConditions& conditions,
                                             std::string_view chosen = {});

    // Case-insensitive '*'/'?' wildcard match (rules, profiles).
    bool WildcardMatch(std::wstring_view pattern, std::wstring_view text);

    // Reads profiles.json; each profile's settings are checked against `registry` (bad ones
    // reported and dropped, so a profile can't break settings.json's rules).
    ProfilesDocument ParseProfiles(const Settings::Json& json, const Settings::SettingsRegistry& registry,
                                   std::vector<Settings::ValidationIssue>* issues = nullptr);
    Settings::Json ProfilesToJson(const ProfilesDocument& document);
    Settings::Json ProfilesJsonSchema();

    bool ConditionsHold(const Profile::When& when, const SystemConditions& conditions);

    // The profile to use: `chosen` by name if it exists (the "profiles.active" setting),
    // otherwise the first automatic profile whose conditions hold, otherwise none.
    const Profile* ChooseProfile(const ProfilesDocument& document, const SystemConditions& conditions,
                                 std::string_view chosen = {});

    // Minutes after midnight when some profile's time window starts or ends, for scheduling the
    // next check (sorted, no duplicates).
    std::vector<int> TimeBoundaries(const ProfilesDocument& document);
    bool UsesForegroundApp(const ProfilesDocument& document);
}
