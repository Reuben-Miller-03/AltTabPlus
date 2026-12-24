#include "Rules.h"

#include "Color.h"
#include "JsonReader.h"

namespace AltTabPlus::Customization
{
    using Settings::Json;

    namespace
    {
        void ReadRule(JsonReader& read, const Json& json, const std::string& path, AppRule& rule)
        {
            read.CheckKnownKeys(json, path,
                                {"name", "enabled", "match", "hide", "alwaysShow", "passAltTab", "pin", "group",
                                 "displayName", "icon", "accent", "position"});
            read.String(json, "name", path, rule.name);
            read.Bool(json, "enabled", path, rule.enabled);
            if (const Json* match = read.Object(json, "match", path))
            {
                const std::string p = path + "/match";
                read.CheckKnownKeys(*match, p, {"process", "path", "aumid", "class", "title"});
                read.String(*match, "process", p, rule.match.process);
                read.String(*match, "path", p, rule.match.path);
                read.String(*match, "aumid", p, rule.match.aumid);
                read.String(*match, "class", p, rule.match.windowClass);
                read.String(*match, "title", p, rule.match.title);
            }
            read.Bool(json, "hide", path, rule.hide);
            read.Bool(json, "alwaysShow", path, rule.alwaysShow);
            read.Bool(json, "passAltTab", path, rule.passAltTab);
            read.Bool(json, "pin", path, rule.pin);
            read.String(json, "group", path, rule.group);
            read.String(json, "displayName", path, rule.displayName);
            read.String(json, "icon", path, rule.icon);
            read.Describe(path + "/accent", Json{{"pattern", "^#([0-9a-fA-F]{6})$"}});
            std::string accent;
            if (read.String(json, "accent", path, accent))
            {
                if (ParseHexColor(accent))
                    rule.accent = accent;
                else
                    read.Error(path + "/accent", "use a colour like \"#FF8800\"");
            }
            read.Int(json, "position", path, rule.position, 0, 99);
            if (!read.RecordingSchema() && rule.match.Empty())
            {
                read.Error(path + "/match", "says nothing about which windows it's for, so it's switched off");
                rule.enabled = false;
            }
        }

        RulesDocument ParseWith(const Json& json, JsonReader& read)
        {
            RulesDocument document;
            if (!json.is_object())
            {
                read.Error("", "rules.json must be a JSON object");
                return document;
            }
            read.CheckKnownKeys(json, "", {"$schema", "version", "rules"});
            if (read.RecordingSchema())
            {
                Json ruleSchema = Json::object();
                JsonReader inner(nullptr, &ruleSchema);
                AppRule ignored;
                ReadRule(inner, Json::object(), "", ignored);
                ruleSchema["required"] = Json::array({"match"});
                read.Describe("/rules", Json{{"type", "array"}, {"items", ruleSchema}});
                return document;
            }
            const auto rules = json.find("rules");
            if (rules == json.end())
                return document;
            if (!rules->is_array())
            {
                read.Error("/rules", "must be a list of rules");
                return document;
            }
            for (std::size_t i = 0; i < rules->size(); ++i)
            {
                const std::string path = "/rules/" + std::to_string(i);
                if (!(*rules)[i].is_object())
                {
                    read.Error(path, "must be an object");
                    continue;
                }
                AppRule rule;
                ReadRule(read, (*rules)[i], path, rule);
                document.rules.push_back(std::move(rule));
            }
            return document;
        }
    }

    RulesDocument ParseRules(const Json& json, std::vector<Settings::ValidationIssue>* issues)
    {
        JsonReader read(issues);
        return ParseWith(json, read);
    }

    Json RulesJsonSchema()
    {
        Json schema = Json::object();
        JsonReader read(nullptr, &schema);
        ParseWith(Json::object(), read);
        return schema;
    }

    Json RulesToJson(const RulesDocument& document)
    {
        Json json;
        json["$schema"] = "./rules.schema.json";
        json["version"] = 1;
        json["rules"]   = Json::array();
        for (const auto& rule : document.rules)
        {
            Json item;
            if (!rule.name.empty())
                item["name"] = rule.name;
            if (!rule.enabled)
                item["enabled"] = false;
            Json match     = Json::object();
            const auto put = [&](const char* key, const std::string& value)
            {
                if (!value.empty())
                    match[key] = value;
            };
            put("process", rule.match.process);
            put("path", rule.match.path);
            put("aumid", rule.match.aumid);
            put("class", rule.match.windowClass);
            put("title", rule.match.title);
            item["match"]   = std::move(match);
            const auto flag = [&](const char* key, bool value)
            {
                if (value)
                    item[key] = true;
            };
            flag("hide", rule.hide);
            flag("alwaysShow", rule.alwaysShow);
            flag("passAltTab", rule.passAltTab);
            flag("pin", rule.pin);
            const auto text = [&](const char* key, const std::string& value)
            {
                if (!value.empty())
                    item[key] = value;
            };
            text("group", rule.group);
            text("displayName", rule.displayName);
            text("icon", rule.icon);
            text("accent", rule.accent);
            if (rule.position > 0)
                item["position"] = rule.position;
            json["rules"].push_back(std::move(item));
        }
        return json;
    }
}
