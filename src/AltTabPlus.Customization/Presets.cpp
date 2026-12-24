#include "Presets.h"

#include <algorithm>
#include <set>
#include <utility>

#include "JsonReader.h"

namespace AltTabPlus::Customization
{
    using Settings::Json;

    namespace
    {
        constexpr std::pair<std::string_view, PresetScope> kScopes[] = {
            {"windowsAndTabs", PresetScope::WindowsAndTabs},
            {"windows", PresetScope::Windows},
            {"tabs", PresetScope::Tabs},
            {"apps", PresetScope::Apps},
            {"palette", PresetScope::Palette},
        };
        constexpr std::string_view kSorts[] = {"", "recent", "app", "monitor", "desktop", "title"};

        void ReadPreset(JsonReader& read, const Json& json, const std::string& path, SwitcherPreset& preset)
        {
            read.CheckKnownKeys(json, path, {"name", "displayName", "layout", "theme", "scope", "filter", "sort"});
            read.Describe(path + "/name", Json{{"pattern", "^[A-Za-z0-9_.-]{1,40}$"}});
            read.String(json, "name", path, preset.name);
            read.String(json, "displayName", path, preset.displayName);
            read.String(json, "layout", path, preset.layout);
            read.String(json, "theme", path, preset.theme);
            read.Enum(json, "scope", path, preset.scope,
                      {{"windowsAndTabs", PresetScope::WindowsAndTabs},
                       {"windows", PresetScope::Windows},
                       {"tabs", PresetScope::Tabs},
                       {"apps", PresetScope::Apps},
                       {"palette", PresetScope::Palette}});
            if (const Json* filter = read.Object(json, "filter", path))
            {
                const std::string p = path + "/filter";
                read.CheckKnownKeys(*filter, p, {"currentMonitor", "currentDesktop", "currentApp", "ruleGroup"});
                read.Bool(*filter, "currentMonitor", p, preset.currentMonitor);
                read.Bool(*filter, "currentDesktop", p, preset.currentDesktop);
                read.Bool(*filter, "currentApp", p, preset.currentApp);
                read.String(*filter, "ruleGroup", p, preset.ruleGroup);
            }
            read.Describe(path + "/sort",
                          Json{{"enum", Json::array({"recent", "app", "monitor", "desktop", "title"})}});
            std::string sort;
            if (read.String(json, "sort", path, sort))
            {
                if (std::find(std::begin(kSorts), std::end(kSorts), sort) != std::end(kSorts))
                    preset.sort = sort;
                else
                    read.Error(path + "/sort", "use recent, app, monitor, desktop or title");
            }
        }

        PresetsDocument ParseWith(const Json& json, JsonReader& read)
        {
            PresetsDocument document;
            if (!json.is_object())
            {
                read.Error("", "presets.json must be a JSON object");
                return document;
            }
            read.CheckKnownKeys(json, "", {"$schema", "version", "presets"});
            if (read.RecordingSchema())
            {
                Json presetSchema = Json::object();
                JsonReader inner(nullptr, &presetSchema);
                SwitcherPreset ignored;
                ReadPreset(inner, Json::object(), "", ignored);
                presetSchema["required"] = Json::array({"name"});
                read.Describe("/presets", Json{{"type", "array"}, {"items", presetSchema}});
                return document;
            }
            const auto presets = json.find("presets");
            if (presets == json.end())
                return document;
            if (!presets->is_array())
            {
                read.Error("/presets", "must be a list of presets");
                return document;
            }
            std::set<std::string> names;
            for (std::size_t i = 0; i < presets->size(); ++i)
            {
                const std::string path = "/presets/" + std::to_string(i);
                if (!(*presets)[i].is_object())
                {
                    read.Error(path, "must be an object");
                    continue;
                }
                SwitcherPreset preset;
                ReadPreset(read, (*presets)[i], path, preset);
                if (!IsValidPresetName(preset.name))
                {
                    read.Error(path + "/name", "needs a name of letters, digits, '-', '_' or '.', so it's skipped");
                    continue;
                }
                if (!names.insert(preset.name).second)
                {
                    read.Error(path + "/name", "\"" + preset.name + "\" is used twice; this one is skipped");
                    continue;
                }
                document.presets.push_back(std::move(preset));
            }
            return document;
        }
    }

    const SwitcherPreset* PresetsDocument::Find(std::string_view name) const
    {
        const auto found =
            std::find_if(presets.begin(), presets.end(), [name](const SwitcherPreset& p) { return p.name == name; });
        return found == presets.end() ? nullptr : &*found;
    }

    bool IsValidPresetName(std::string_view name)
    {
        return !name.empty() && name.size() <= 40 &&
               std::all_of(name.begin(), name.end(),
                           [](char c)
                           {
                               return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                                      c == '-' || c == '_' || c == '.';
                           });
    }

    PresetsDocument ParsePresets(const Json& json, std::vector<Settings::ValidationIssue>* issues)
    {
        JsonReader read(issues);
        return ParseWith(json, read);
    }

    Json PresetsJsonSchema()
    {
        Json schema = Json::object();
        JsonReader read(nullptr, &schema);
        ParseWith(Json::object(), read);
        return schema;
    }

    Json PresetsToJson(const PresetsDocument& document)
    {
        Json json;
        json["$schema"] = "./presets.schema.json";
        json["version"] = 1;
        json["presets"] = Json::array();
        for (const auto& preset : document.presets)
        {
            Json item;
            item["name"]   = preset.name;
            const auto put = [&](Json& target, const char* key, const std::string& value)
            {
                if (!value.empty())
                    target[key] = value;
            };
            put(item, "displayName", preset.displayName);
            put(item, "layout", preset.layout);
            put(item, "theme", preset.theme);
            for (const auto& [name, scope] : kScopes)
            {
                if (scope == preset.scope && scope != PresetScope::WindowsAndTabs)
                    item["scope"] = std::string(name);
            }
            Json filter = Json::object();
            if (preset.currentMonitor)
                filter["currentMonitor"] = true;
            if (preset.currentDesktop)
                filter["currentDesktop"] = true;
            if (preset.currentApp)
                filter["currentApp"] = true;
            put(filter, "ruleGroup", preset.ruleGroup);
            if (!filter.empty())
                item["filter"] = filter;
            put(item, "sort", preset.sort);
            json["presets"].push_back(item);
        }
        return json;
    }
}
