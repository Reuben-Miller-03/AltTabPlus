#include "Profiles.h"

#include <Windows.h>

#include <algorithm>
#include <cstdio>

#include "AltTabPlus.Common/StringConvert.h"
#include "JsonReader.h"

namespace AltTabPlus::Customization
{
    using Settings::Json;

    namespace
    {
        // "22:30" → 1350.
        std::optional<int> ParseTime(const std::string& text)
        {
            const auto colon = text.find(':');
            if (colon == std::string::npos || colon == 0 || colon > 2 || text.size() != colon + 3)
                return std::nullopt;
            const auto digits = [](std::string_view part)
            {
                int value = 0;
                for (const char c : part)
                {
                    if (c < '0' || c > '9')
                        return -1;
                    value = value * 10 + (c - '0');
                }
                return value;
            };
            const int hours   = digits(std::string_view(text).substr(0, colon));
            const int minutes = digits(std::string_view(text).substr(colon + 1));
            if (hours < 0 || hours > 23 || minutes < 0 || minutes > 59)
                return std::nullopt;
            return hours * 60 + minutes;
        }

        std::string FormatTime(int minute)
        {
            char text[8];
            std::snprintf(text, sizeof(text), "%02d:%02d", minute / 60, minute % 60);
            return text;
        }

        bool Wildcard(std::wstring_view pattern, std::wstring_view text)
        {
            if (pattern.empty())
                return text.empty();
            if (pattern.front() == L'*')
            {
                for (std::size_t i = 0; i <= text.size(); ++i)
                {
                    if (Wildcard(pattern.substr(1), text.substr(i)))
                        return true;
                }
                return false;
            }
            if (text.empty())
                return false;
            const bool same =
                pattern.front() == L'?' || CompareStringOrdinal(pattern.data(), 1, text.data(), 1, TRUE) == CSTR_EQUAL;
            return same && Wildcard(pattern.substr(1), text.substr(1));
        }

        void ReadWhen(JsonReader& read, const Json& json, const std::string& path, Profile::When& when)
        {
            read.CheckKnownKeys(json, path,
                                {"monitors", "power", "time", "busy", "app", "monitor", "theme", "posture"});
            if (const Json* monitors = read.Object(json, "monitors", path))
            {
                const std::string p = path + "/monitors";
                read.CheckKnownKeys(*monitors, p, {"min", "max"});
                int value = 0;
                if (read.Int(*monitors, "min", p, value, 1, 16))
                    when.minMonitors = value;
                if (read.Int(*monitors, "max", p, value, 1, 16))
                    when.maxMonitors = value;
            }
            bool onBattery = false;
            if (read.Enum(json, "power", path, onBattery, {{"battery", true}, {"ac", false}}))
                when.onBattery = onBattery;
            if (const Json* time = read.Object(json, "time", path))
            {
                const std::string p = path + "/time";
                read.CheckKnownKeys(*time, p, {"from", "to"});
                for (const char* key : {"from", "to"})
                {
                    read.Describe(p + "/" + key, Json{{"pattern", "^[0-2]?[0-9]:[0-5][0-9]$"}});
                    std::string text;
                    if (!read.String(*time, key, p, text))
                        continue;
                    const auto minute = ParseTime(text);
                    if (!minute)
                        read.Error(p + "/" + key, "use a 24-hour time like \"22:30\"");
                    else if (std::string_view(key) == "from")
                        when.fromMinute = minute;
                    else
                        when.toMinute = minute;
                }
                if (!read.RecordingSchema() && when.fromMinute.has_value() != when.toMinute.has_value())
                {
                    read.Error(p, "needs both \"from\" and \"to\"");
                    when.fromMinute.reset();
                    when.toMinute.reset();
                }
            }
            bool busy = false;
            if (read.Bool(json, "busy", path, busy))
                when.busy = busy;
            read.String(json, "app", path, when.app);
            read.String(json, "monitor", path, when.monitor);
            bool dark = false;
            if (read.Enum(json, "theme", path, dark, {{"dark", true}, {"light", false}}))
                when.darkMode = dark;
            bool tablet = false;
            if (read.Enum(json, "posture", path, tablet, {{"tablet", true}, {"laptop", false}}))
                when.tablet = tablet;
        }

        void ReadMonitorOverrides(JsonReader& read, const Json& entry, const std::string& path, Profile& profile)
        {
            const auto found = entry.find("monitorOverrides");
            if (found == entry.end())
                return;
            if (!found->is_array())
            {
                read.Error(path + "/monitorOverrides", "must be a list");
                return;
            }
            for (std::size_t i = 0; i < found->size(); ++i)
            {
                const std::string p = path + "/monitorOverrides/" + std::to_string(i);
                const Json& item    = (*found)[i];
                if (!item.is_object())
                {
                    read.Error(p, "must be an object");
                    continue;
                }
                read.CheckKnownKeys(item, p, {"match", "settings"});
                Profile::MonitorOverride override;
                if (const Json* match = read.Object(item, "match", p))
                {
                    read.CheckKnownKeys(*match, p + "/match", {"monitor"});
                    read.String(*match, "monitor", p + "/match", override.monitor);
                }
                if (const Json* settings = read.Object(item, "settings", p))
                {
                    for (const auto& [section, values] : settings->items())
                    {
                        if (!values.is_object())
                        {
                            read.Warning(p + "/settings/" + section, "must be an object (ignored)");
                            continue;
                        }
                        for (const auto& [key, value] : values.items())
                        {
                            if (section == "appearance" && key == "layout" && value.is_string())
                                override.layout = value.get<std::string>();
                            else
                                read.Warning(p + "/settings/" + section + "/" + key,
                                             "only appearance.layout can differ per monitor for now (ignored)");
                        }
                    }
                }
                if (override.monitor.empty() || override.layout.empty())
                {
                    read.Error(p, "needs a monitor to match and a layout");
                    continue;
                }
                profile.monitorOverrides.push_back(std::move(override));
            }
        }

        ProfilesDocument ParseWith(const Json& json, JsonReader& read, const Settings::SettingsRegistry* registry)
        {
            ProfilesDocument document;
            if (!json.is_object())
            {
                read.Error("", "profiles.json must be a JSON object");
                return document;
            }
            read.CheckKnownKeys(json, "", {"$schema", "version", "profiles"});
            if (read.RecordingSchema())
            {
                Json item = Json::object();
                JsonReader inner(nullptr, &item);
                inner.CheckKnownKeys(Json::object(), "", {"name", "settings", "when", "monitorOverrides", "workspace"});
                Profile ignored;
                inner.String(Json::object(), "name", "", ignored.name);
                inner.String(Json::object(), "workspace", "", ignored.workspace);
                inner.Describe("/settings", Json{{"type", "object"},
                                                 {"description", "Settings to change, laid out like settings.json"}});
                Profile::When when;
                inner.Object(Json::object(), "when", "");
                ReadWhen(inner, Json::object(), "/when", when);
                inner.Describe("/monitorOverrides",
                               Json{{"type", "array"},
                                    {"description", "A different layout on particular monitors: "
                                                    "[{\"match\": {\"monitor\": \"*U3419W*\"}, \"settings\": "
                                                    "{\"appearance\": {\"layout\": \"row\"}}}]"}});
                item["required"] = Json::array({"name"});
                read.Describe("/profiles", Json{{"type", "array"}, {"items", item}});
                return document;
            }
            const auto profiles = json.find("profiles");
            if (profiles == json.end())
                return document;
            if (!profiles->is_array())
            {
                read.Error("/profiles", "must be a list of profiles");
                return document;
            }
            for (std::size_t i = 0; i < profiles->size(); ++i)
            {
                const std::string path = "/profiles/" + std::to_string(i);
                const Json& entry      = (*profiles)[i];
                if (!entry.is_object())
                {
                    read.Error(path, "must be an object");
                    continue;
                }
                read.CheckKnownKeys(entry, path, {"name", "settings", "when", "monitorOverrides", "workspace"});
                Profile profile;
                if (!read.String(entry, "name", path, profile.name) || profile.name.empty())
                {
                    read.Error(path + "/name", "every profile needs a name");
                    continue;
                }
                read.String(entry, "workspace", path, profile.workspace);
                if (const Json* settings = read.Object(entry, "settings", path))
                {
                    // Keep only what the settings registry accepts.
                    std::vector<Settings::ValidationIssue> problems =
                        registry ? registry->Validate(*settings) : std::vector<Settings::ValidationIssue>{};
                    Json kept = *settings;
                    for (const auto& problem : problems)
                    {
                        read.Warning(path + "/settings" + problem.path, problem.message + " (ignored)");
                        if (problem.severity == Settings::ValidationIssue::Severity::Error && !problem.path.empty())
                        {
                            try
                            {
                                const Json::json_pointer pointer(problem.path);
                                kept[pointer.parent_pointer()].erase(pointer.back());
                            }
                            catch (...)
                            {
                            }
                        }
                    }
                    kept.erase("$schema");
                    kept.erase("version");
                    profile.settings = std::move(kept);
                }
                if (const Json* when = read.Object(entry, "when", path))
                {
                    Profile::When parsed;
                    ReadWhen(read, *when, path + "/when", parsed);
                    if (!parsed.Empty())
                        profile.when = parsed;
                }
                ReadMonitorOverrides(read, entry, path, profile);
                document.profiles.push_back(std::move(profile));
            }
            return document;
        }
    }

    ProfilesDocument ParseProfiles(const Json& json, const Settings::SettingsRegistry& registry,
                                   std::vector<Settings::ValidationIssue>* issues)
    {
        JsonReader read(issues);
        return ParseWith(json, read, &registry);
    }

    Json ProfilesJsonSchema()
    {
        Json schema = Json::object();
        JsonReader read(nullptr, &schema);
        ParseWith(Json::object(), read, nullptr);
        return schema;
    }

    Json ProfilesToJson(const ProfilesDocument& document)
    {
        Json json;
        json["$schema"]  = "./profiles.schema.json";
        json["version"]  = 1;
        json["profiles"] = Json::array();
        for (const auto& profile : document.profiles)
        {
            Json item;
            item["name"]     = profile.name;
            item["settings"] = profile.settings;
            if (!profile.workspace.empty())
                item["workspace"] = profile.workspace;
            if (profile.when)
            {
                const auto& when = *profile.when;
                Json w           = Json::object();
                if (when.minMonitors || when.maxMonitors)
                {
                    Json monitors = Json::object();
                    if (when.minMonitors)
                        monitors["min"] = *when.minMonitors;
                    if (when.maxMonitors)
                        monitors["max"] = *when.maxMonitors;
                    w["monitors"] = monitors;
                }
                if (when.onBattery)
                    w["power"] = *when.onBattery ? "battery" : "ac";
                if (when.fromMinute && when.toMinute)
                    w["time"] = Json{{"from", FormatTime(*when.fromMinute)}, {"to", FormatTime(*when.toMinute)}};
                if (when.busy)
                    w["busy"] = *when.busy;
                if (!when.app.empty())
                    w["app"] = when.app;
                if (!when.monitor.empty())
                    w["monitor"] = when.monitor;
                if (when.darkMode)
                    w["theme"] = *when.darkMode ? "dark" : "light";
                if (when.tablet)
                    w["posture"] = *when.tablet ? "tablet" : "laptop";
                item["when"] = w;
            }
            if (!profile.monitorOverrides.empty())
            {
                Json overrides = Json::array();
                for (const auto& override : profile.monitorOverrides)
                {
                    overrides.push_back({{"match", {{"monitor", override.monitor}}},
                                         {"settings", {{"appearance", {{"layout", override.layout}}}}}});
                }
                item["monitorOverrides"] = overrides;
            }
            json["profiles"].push_back(std::move(item));
        }
        return json;
    }

    namespace
    {
        // The conditions of `when` that don't hold, by their profiles.json name.
        std::vector<std::string> Failing(const Profile::When& when, const SystemConditions& conditions)
        {
            std::vector<std::string> failing;
            if ((when.minMonitors && conditions.monitors < *when.minMonitors) ||
                (when.maxMonitors && conditions.monitors > *when.maxMonitors))
                failing.push_back("monitors");
            if (when.onBattery && conditions.onBattery != *when.onBattery)
                failing.push_back("power");
            if (when.fromMinute && when.toMinute)
            {
                const int now  = conditions.minuteOfDay;
                const int from = *when.fromMinute, to = *when.toMinute;
                const bool in = from <= to ? (now >= from && now < to) : (now >= from || now < to); // wraps midnight
                if (!in)
                    failing.push_back("time");
            }
            if (when.busy && conditions.busy != *when.busy)
                failing.push_back("busy");
            if (!when.app.empty() && !Wildcard(Common::ToUtf16(when.app), conditions.foregroundProcess))
                failing.push_back("app");
            if (!when.monitor.empty())
            {
                const auto pattern = Common::ToUtf16(when.monitor);
                if (std::none_of(conditions.monitorNames.begin(), conditions.monitorNames.end(),
                                 [&](const std::wstring& name) { return Wildcard(pattern, name); }))
                    failing.push_back("monitor");
            }
            if (when.darkMode && conditions.darkMode != *when.darkMode)
                failing.push_back("theme");
            if (when.tablet && conditions.tablet != *when.tablet)
                failing.push_back("posture");
            return failing;
        }
    }

    bool WildcardMatch(std::wstring_view pattern, std::wstring_view text)
    {
        return Wildcard(pattern, text);
    }

    bool ConditionsHold(const Profile::When& when, const SystemConditions& conditions)
    {
        return Failing(when, conditions).empty();
    }

    std::vector<ProfileVerdict> TestProfiles(const ProfilesDocument& document, const SystemConditions& conditions,
                                             std::string_view chosen)
    {
        const Profile* winner = ChooseProfile(document, conditions, chosen);
        std::vector<ProfileVerdict> verdicts;
        for (const auto& profile : document.profiles)
        {
            ProfileVerdict verdict;
            verdict.name      = profile.name;
            verdict.chosen    = !chosen.empty() && profile.name == chosen;
            verdict.automatic = profile.when.has_value();
            if (profile.when)
                verdict.failing = Failing(*profile.when, conditions);
            verdict.holds = verdict.automatic && verdict.failing.empty();
            verdict.wins  = winner == &profile;
            verdicts.push_back(std::move(verdict));
        }
        return verdicts;
    }

    const Profile* ChooseProfile(const ProfilesDocument& document, const SystemConditions& conditions,
                                 std::string_view chosen)
    {
        if (!chosen.empty())
        {
            for (const auto& profile : document.profiles)
            {
                if (profile.name == chosen)
                    return &profile;
            }
        }
        for (const auto& profile : document.profiles)
        {
            if (profile.when && ConditionsHold(*profile.when, conditions))
                return &profile;
        }
        return nullptr;
    }

    std::vector<int> TimeBoundaries(const ProfilesDocument& document)
    {
        std::vector<int> minutes;
        for (const auto& profile : document.profiles)
        {
            if (profile.when && profile.when->fromMinute && profile.when->toMinute)
            {
                minutes.push_back(*profile.when->fromMinute);
                minutes.push_back(*profile.when->toMinute);
            }
        }
        std::sort(minutes.begin(), minutes.end());
        minutes.erase(std::unique(minutes.begin(), minutes.end()), minutes.end());
        return minutes;
    }

    bool UsesForegroundApp(const ProfilesDocument& document)
    {
        return std::any_of(document.profiles.begin(), document.profiles.end(),
                           [](const Profile& p) { return p.when && !p.when->app.empty(); });
    }
}
