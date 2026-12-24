#include "KeymapFile.h"

#include <algorithm>

#include "JsonReader.h"

namespace AltTabPlus::Customization
{
    using Input::KeyChord;
    using Severity = ValidationIssue::Severity;

    namespace
    {
        KeymapDocument ParseKeymapWith(const Json& json, JsonReader& read);
    }

    KeymapDocument ParseKeymapDocument(const Json& json, std::vector<ValidationIssue>* issues)
    {
        JsonReader read(issues);
        return ParseKeymapWith(json, read);
    }

    Json KeymapJsonSchema(const Input::CommandRegistry& registry)
    {
        Json schema = Json::object();
        JsonReader read(nullptr, &schema);
        ParseKeymapWith(Json::object(), read);
        Json commands = Json::array();
        for (Input::CommandIndex i = 0; i < registry.Count(); ++i)
            commands.push_back(registry.Info(i).id);
        schema["properties"]["bindings"]["items"]["properties"]["command"] =
            Json{{"type", "string"},
                 {"anyOf",
                  {Json{{"enum", commands}},
                   Json{{"pattern", "^app\\.focus:.+"},
                        {"description", "Switch to an app: app.focus:<exe path or AppUserModelID>"}},
                   Json{{"pattern", "^profile\\.set:.+"},
                        {"description", "Use a profile: profile.set:<name> (or profile.set:auto)"}},
                   Json{{"pattern", "^window\\.moveToMonitor:[1-9][0-9]?$"},
                        {"description", "Move the selected window to a monitor: window.moveToMonitor:<number>"}},
                   Json{{"pattern", "^switcher\\.open:[A-Za-z0-9_.-]{1,40}$"},
                        {"description", "Open a switcher preset from presets.json: switcher.open:<name>"}},
                   Json{{"pattern", "^workspace\\.restore:[A-Za-z0-9_.-]{1,40}$"},
                        {"description", "Restore a workspace from workspaces.json: workspace.restore:<name>"}},
                   Json{{"pattern", "^desktop\\.goto:[1-9][0-9]?$"},
                        {"description", "Go to a virtual desktop: desktop.goto:<number>"}}}}};
        return schema;
    }

    namespace
    {
        KeymapDocument ParseKeymapWith(const Json& json, JsonReader& read)
        {
            KeymapDocument document;
            if (!json.is_object())
            {
                read.Error("", "A keymap must be a JSON object");
                return document;
            }
            read.CheckKnownKeys(json, "",
                                {"$schema", "version", "name", "displayName", "basedOn", "bindings", "remove"});
            read.String(json, "name", "", document.name);
            read.String(json, "displayName", "", document.displayName);
            read.String(json, "basedOn", "", document.basedOn);
            document.keymap.name = document.name;

            const Json keysSchema = {
                {"type", "string"},
                {"description", "Keys joined with +, e.g. \"Alt+Tab\", \"LeftAlt+Shift+Tab\", \"CapsLock+Tab\""}};
            read.Describe("/bindings",
                          Json{{"type", "array"},
                               {"items", Json{{"type", "object"},
                                              {"required", {"keys", "command"}},
                                              {"additionalProperties", false},
                                              {"properties",
                                               Json{{"keys", keysSchema}, {"command", Json{{"type", "string"}}}}}}}});
            read.Describe("/remove", Json{{"type", "array"}, {"items", keysSchema}});
            if (auto found = json.find("bindings"); found != json.end())
            {
                if (!found->is_array())
                {
                    read.Error("/bindings", "must be a list of {\"keys\": …, \"command\": …}");
                }
                else
                {
                    for (std::size_t i = 0; i < found->size(); ++i)
                    {
                        const std::string path = "/bindings/" + std::to_string(i);
                        const Json& entry      = (*found)[i];
                        if (!entry.is_object())
                        {
                            read.Error(path, "must be an object with \"keys\" and \"command\"");
                            continue;
                        }
                        read.CheckKnownKeys(entry, path, {"keys", "command"});
                        std::string keys, command;
                        if (!read.String(entry, "keys", path, keys))
                        {
                            read.Error(path + "/keys", "is missing");
                            continue;
                        }
                        if (!read.String(entry, "command", path, command) || command.empty())
                        {
                            read.Error(path + "/command", "is missing");
                            continue;
                        }
                        auto chord = Input::ParseChord(keys);
                        if (!chord)
                        {
                            read.Error(path + "/keys", chord.error);
                            continue;
                        }
                        document.keymap.bindings.push_back({*chord.chord, command});
                    }
                }
            }

            if (auto found = json.find("remove"); found != json.end())
            {
                if (!found->is_array())
                {
                    read.Error("/remove", "must be a list of keys, e.g. [\"Ctrl+W\"]");
                }
                else
                {
                    for (std::size_t i = 0; i < found->size(); ++i)
                    {
                        const std::string path = "/remove/" + std::to_string(i);
                        if (!(*found)[i].is_string())
                        {
                            read.Error(path, "must be keys as text, e.g. \"Ctrl+W\"");
                            continue;
                        }
                        auto chord = Input::ParseChord((*found)[i].get<std::string>());
                        if (!chord)
                        {
                            read.Error(path, chord.error);
                            continue;
                        }
                        document.remove.push_back(*chord.chord);
                    }
                }
            }
            return document;
        }
    }

    Json KeymapDocumentToJson(const KeymapDocument& document)
    {
        Json json;
        json["version"]     = 1;
        json["name"]        = document.name;
        json["displayName"] = document.displayName;
        if (!document.basedOn.empty())
        {
            json["basedOn"] = document.basedOn;
        }
        json["bindings"] = Json::array();
        for (const auto& binding : document.keymap.bindings)
        {
            json["bindings"].push_back({{"keys", Input::FormatChord(binding.chord)}, {"command", binding.command}});
        }
        if (!document.remove.empty())
        {
            json["remove"] = Json::array();
            for (const auto& chord : document.remove)
            {
                json["remove"].push_back(Input::FormatChord(chord));
            }
        }
        return json;
    }

    Input::Keymap MergeKeymaps(const Input::Keymap& base, const KeymapDocument& derived)
    {
        const auto replaced = [&](const KeyChord& chord)
        {
            const auto same = [&](const KeyChord& other) { return other == chord; };
            return std::any_of(derived.remove.begin(), derived.remove.end(), same) ||
                   std::any_of(derived.keymap.bindings.begin(), derived.keymap.bindings.end(),
                               [&](const Input::Binding& b) { return same(b.chord); });
        };
        Input::Keymap merged;
        merged.name = derived.name;
        for (const auto& binding : base.bindings)
        {
            if (!replaced(binding.chord))
            {
                merged.bindings.push_back(binding);
            }
        }
        merged.bindings.insert(merged.bindings.end(), derived.keymap.bindings.begin(), derived.keymap.bindings.end());
        return merged;
    }

    std::vector<ValidationIssue> CheckKeymap(const Input::Keymap& keymap, const Input::CommandRegistry& registry)
    {
        std::vector<ValidationIssue> issues;
        for (const auto& problem : Input::ValidateKeymap(keymap, registry))
        {
            issues.push_back({problem.IsError() ? Severity::Error : Severity::Warning,
                              "/bindings/" + std::to_string(problem.binding), problem.message});
        }
        return issues;
    }
}
