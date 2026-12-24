#include "SettingsRegistry.h"

#include <algorithm>
#include <cmath>

#include "AltTabPlus.Common/Assert.h"

namespace AltTabPlus::Settings
{
    namespace
    {
        std::vector<std::string> SplitKey(std::string_view key)
        {
            std::vector<std::string> parts;
            std::size_t start = 0;
            for (std::size_t i = 0; i <= key.size(); ++i)
            {
                if (i == key.size() || key[i] == '.')
                {
                    parts.emplace_back(key.substr(start, i - start));
                    start = i + 1;
                }
            }
            return parts;
        }

        const Json* FindAt(const Json& document, std::string_view key)
        {
            const Json* node = &document;
            for (const auto& part : SplitKey(key))
            {
                if (!node->is_object())
                {
                    return nullptr;
                }
                auto found = node->find(part);
                if (found == node->end())
                {
                    return nullptr;
                }
                node = &*found;
            }
            return node;
        }

        void SetAt(Json& document, std::string_view key, Json value)
        {
            Json* node = &document;
            for (const auto& part : SplitKey(key))
            {
                if (!node->is_object())
                {
                    *node = Json::object();
                }
                node = &(*node)[part];
            }
            *node = std::move(value);
        }

        bool IsReservedKey(std::string_view key)
        {
            return key == "version" || key == "$schema";
        }

        // Calls `leaf(dottedKey, value)` for every non-object value (arrays count as leaves).
        template <class F> void ForEachLeaf(const Json& node, const std::string& prefix, F&& leaf)
        {
            for (auto it = node.begin(); it != node.end(); ++it)
            {
                const std::string key = prefix.empty() ? it.key() : prefix + "." + it.key();
                if (it->is_object())
                {
                    ForEachLeaf(*it, key, leaf);
                }
                else
                {
                    leaf(key, *it);
                }
            }
        }

        const char* TypeName(SettingType type)
        {
            switch (type)
            {
            case SettingType::Bool:       return "true or false";
            case SettingType::Int:        return "a whole number";
            case SettingType::Double:     return "a number";
            case SettingType::String:     return "text";
            case SettingType::Enum:       return "one of the listed values";
            case SettingType::StringList: return "a list of text values";
            }
            return "a value";
        }

        std::string FormatNumber(double value)
        {
            if (std::floor(value) == value && std::abs(value) < 1e15)
            {
                return std::to_string(static_cast<long long>(value));
            }
            return std::to_string(value);
        }
    }

    // ---- SettingsRegistry ---------------------------------------------------------------------

    bool SettingsRegistry::Add(SettingDefinition definition)
    {
        if (definition.key.empty() || Find(definition.key))
        {
            ATP_ASSERT_MSG(false, "setting \"{}\" is empty or registered twice", definition.key);
            return false;
        }
        if (auto problem = CheckValue(definition, definition.defaultValue))
        {
            ATP_ASSERT_MSG(false, "default for setting \"{}\" is invalid: {}", definition.key, *problem);
            return false;
        }
        if (!definition.enumLabels.empty() && definition.enumLabels.size() != definition.enumValues.size())
        {
            ATP_ASSERT_MSG(false, "setting \"{}\" needs one label per value", definition.key);
            return false;
        }
        if (!definition.icon.empty() && SettingIconGlyph(definition.icon) == 0)
        {
            ATP_ASSERT_MSG(false, "setting \"{}\" has an unknown icon \"{}\"", definition.key, definition.icon);
            return false;
        }
        if (!definition.subpage.empty() && !FindSubpage(definition.category, definition.subpage))
        {
            ATP_ASSERT_MSG(false, "setting \"{}\" is on an undeclared page \"{} > {}\"", definition.key,
                           definition.category, definition.subpage);
            return false;
        }
        if (!definition.parent.empty())
        {
            const auto* parent = Find(definition.parent);
            if (!parent || !parent->parent.empty() || parent->category != definition.category ||
                parent->subpage != definition.subpage || parent->advanced || definition.advanced)
            {
                ATP_ASSERT_MSG(false,
                               "setting \"{}\" needs an earlier, top-level, everyday parent on its page (\"{}\")",
                               definition.key, definition.parent);
                return false;
            }
            for (const auto& value : definition.parentValues)
            {
                if (std::find(parent->enumValues.begin(), parent->enumValues.end(), value) == parent->enumValues.end())
                {
                    ATP_ASSERT_MSG(false, "setting \"{}\": \"{}\" has no value \"{}\"", definition.key,
                                   definition.parent, value);
                    return false;
                }
            }
        }
        if (!definition.group.empty())
        {
            const auto* group = FindGroup(definition.group);
            if (!group || group->category != definition.category || !definition.subpage.empty() ||
                !definition.parent.empty() || definition.advanced || definition.type != SettingType::Bool)
            {
                ATP_ASSERT_MSG(false, "setting \"{}\" needs to be an everyday switch in a group of its page (\"{}\")",
                               definition.key, definition.group);
                return false;
            }
        }
        const bool fits = definition.control == SettingControl::Percent
                              ? definition.type == SettingType::Double && definition.minimum && definition.maximum
                          : definition.control == SettingControl::Duration
                              ? definition.type == SettingType::Int && !definition.presets.empty()
                              : true;
        if (!fits)
        {
            ATP_ASSERT_MSG(false, "setting \"{}\" can't be shown with the control it asks for", definition.key);
            return false;
        }
        m_definitions.push_back(std::move(definition));
        return true;
    }

    bool SettingsRegistry::AddSubpage(SubpageDefinition subpage)
    {
        if (subpage.category.empty() || subpage.name.empty() || FindSubpage(subpage.category, subpage.name) ||
            SettingIconGlyph(subpage.icon) == 0)
        {
            ATP_ASSERT_MSG(false, "page \"{} > {}\" is unnamed, declared twice or has an unknown icon",
                           subpage.category, subpage.name);
            return false;
        }
        m_subpages.push_back(std::move(subpage));
        return true;
    }

    bool SettingsRegistry::AddGroup(SettingGroup group)
    {
        if (group.category.empty() || group.name.empty() || FindGroup(group.name) || SettingIconGlyph(group.icon) == 0)
        {
            ATP_ASSERT_MSG(false, "group \"{}\" is unnamed, declared twice or has an unknown icon", group.name);
            return false;
        }
        m_groups.push_back(std::move(group));
        return true;
    }

    const SettingGroup* SettingsRegistry::FindGroup(std::string_view name) const
    {
        for (const auto& group : m_groups)
        {
            if (group.name == name)
                return &group;
        }
        return nullptr;
    }

    bool SettingsRegistry::IsRetired(std::string_view key) const
    {
        return std::find(m_retired.begin(), m_retired.end(), key) != m_retired.end();
    }

    const SubpageDefinition* SettingsRegistry::FindSubpage(std::string_view category, std::string_view name) const
    {
        for (const auto& subpage : m_subpages)
        {
            if (subpage.category == category && subpage.name == name)
                return &subpage;
        }
        return nullptr;
    }

    const SettingDefinition* SettingsRegistry::Find(std::string_view key) const
    {
        for (const auto& definition : m_definitions)
        {
            if (definition.key == key)
            {
                return &definition;
            }
        }
        return nullptr;
    }

    Json SettingsRegistry::Defaults() const
    {
        Json defaults = Json::object();
        for (const auto& definition : m_definitions)
        {
            SetAt(defaults, definition.key, definition.defaultValue);
        }
        return defaults;
    }

    std::optional<std::string> SettingsRegistry::CheckValue(const SettingDefinition& definition,
                                                            const Json& value) const
    {
        const auto mismatch = [&] { return std::string("must be ") + TypeName(definition.type); };
        switch (definition.type)
        {
        case SettingType::Bool:
            if (!value.is_boolean())
                return mismatch();
            break;
        case SettingType::Int:
            if (!value.is_number_integer())
                return mismatch();
            break;
        case SettingType::Double:
            if (!value.is_number())
                return mismatch();
            break;
        case SettingType::String:
            if (!value.is_string())
                return mismatch();
            break;
        case SettingType::Enum:
        {
            if (!value.is_string())
                return mismatch();
            const auto text = value.get<std::string>();
            for (const auto& allowed : definition.enumValues)
            {
                if (allowed == text)
                    return std::nullopt;
            }
            std::string list;
            for (const auto& allowed : definition.enumValues)
            {
                list += (list.empty() ? "" : ", ") + ("\"" + allowed + "\"");
            }
            return "\"" + text + "\" isn't allowed; use one of " + list;
        }
        case SettingType::StringList:
            if (!value.is_array())
                return mismatch();
            for (const auto& item : value)
            {
                if (!item.is_string())
                    return mismatch();
            }
            break;
        }
        if (value.is_number())
        {
            const double number = value.get<double>();
            if (definition.minimum && number < *definition.minimum)
                return "must be at least " + FormatNumber(*definition.minimum);
            if (definition.maximum && number > *definition.maximum)
                return "must be at most " + FormatNumber(*definition.maximum);
        }
        return std::nullopt;
    }

    std::vector<ValidationIssue> SettingsRegistry::Validate(const Json& document) const
    {
        std::vector<ValidationIssue> issues;
        if (!document.is_object())
        {
            issues.push_back({ValidationIssue::Severity::Error, "", "The settings file must contain a JSON object"});
            return issues;
        }
        for (const auto& definition : m_definitions)
        {
            if (const Json* value = FindAt(document, definition.key))
            {
                if (auto problem = CheckValue(definition, *value))
                {
                    issues.push_back({ValidationIssue::Severity::Error, KeyToPointer(definition.key),
                                      definition.key + " " + *problem});
                }
            }
        }
        ForEachLeaf(document, "",
                    [&](const std::string& key, const Json&)
                    {
                        if (!IsReservedKey(key) && !Find(key) && !IsRetired(key))
                        {
                            issues.push_back({ValidationIssue::Severity::Warning, KeyToPointer(key),
                                              "Unknown setting " + key + " (ignored)"});
                        }
                    });
        return issues;
    }

    Json SettingsRegistry::JsonSchema(std::string_view title) const
    {
        Json schema;
        schema["$schema"]               = "https://json-schema.org/draft/2020-12/schema";
        schema["title"]                 = title;
        schema["type"]                  = "object";
        schema["properties"]            = Json::object();
        schema["properties"]["version"] = {{"type", "integer"}, {"description", "File format version"}};
        schema["properties"]["$schema"] = {{"type", "string"}};

        for (const auto& definition : m_definitions)
        {
            // Walk/create nested "properties" objects for each part of the dotted key.
            Json* node       = &schema;
            const auto parts = SplitKey(definition.key);
            for (std::size_t i = 0; i + 1 < parts.size(); ++i)
            {
                Json& child = (*node)["properties"][parts[i]];
                if (child.is_null())
                {
                    child = {{"type", "object"}, {"properties", Json::object()}};
                }
                node = &child;
            }
            Json property;
            switch (definition.type)
            {
            case SettingType::Bool:   property["type"] = "boolean"; break;
            case SettingType::Int:    property["type"] = "integer"; break;
            case SettingType::Double: property["type"] = "number"; break;
            case SettingType::String: property["type"] = "string"; break;
            case SettingType::Enum:
                property["type"] = "string";
                property["enum"] = definition.enumValues;
                break;
            case SettingType::StringList:
                property["type"]  = "array";
                property["items"] = {{"type", "string"}};
                break;
            }
            if (definition.minimum)
                property["minimum"] = *definition.minimum;
            if (definition.maximum)
                property["maximum"] = *definition.maximum;
            property["default"] = definition.defaultValue;
            if (!definition.displayName.empty())
                property["title"] = definition.displayName;
            if (!definition.description.empty())
                property["description"] = definition.description;
            (*node)["properties"][parts.back()] = std::move(property);
        }
        return schema;
    }

    // ---- SettingsValues -----------------------------------------------------------------------

    SettingsValues::SettingsValues(const SettingsRegistry& registry, const Json& document,
                                   std::vector<ValidationIssue>* issues)
        : m_registry(&registry), m_values(registry.Defaults()), m_unknown(Json::object())
    {
        if (issues)
        {
            *issues = registry.Validate(document);
        }
        if (!document.is_object())
        {
            return;
        }
        for (const auto& definition : registry.All())
        {
            if (const Json* value = FindAt(document, definition.key); value && !registry.CheckValue(definition, *value))
            {
                SetAt(m_values, definition.key, *value);
            }
        }
        ForEachLeaf(document, "",
                    [&](const std::string& key, const Json& value)
                    {
                        if (!IsReservedKey(key) && !registry.Find(key) && !registry.IsRetired(key))
                        {
                            SetAt(m_unknown, key, value);
                        }
                    });
        // Keep the editor's schema link, so saving doesn't drop it.
        if (const auto schema = document.find("$schema"); schema != document.end() && schema->is_string())
        {
            m_unknown["$schema"] = *schema;
        }
    }

    const Json& SettingsValues::Get(std::string_view key) const
    {
        static const Json null;
        const Json* value = FindAt(m_values, key);
        ATP_ASSERT_MSG(value != nullptr, "unknown setting {}", key);
        return value ? *value : null;
    }

    bool SettingsValues::GetBool(std::string_view key) const
    {
        const Json& value = Get(key);
        return value.is_boolean() && value.get<bool>();
    }

    std::int64_t SettingsValues::GetInt(std::string_view key) const
    {
        const Json& value = Get(key);
        return value.is_number() ? value.get<std::int64_t>() : 0;
    }

    double SettingsValues::GetDouble(std::string_view key) const
    {
        const Json& value = Get(key);
        return value.is_number() ? value.get<double>() : 0.0;
    }

    std::string SettingsValues::GetString(std::string_view key) const
    {
        const Json& value = Get(key);
        return value.is_string() ? value.get<std::string>() : std::string();
    }

    std::vector<std::string> SettingsValues::GetStringList(std::string_view key) const
    {
        const Json& value = Get(key);
        return value.is_array() ? value.get<std::vector<std::string>>() : std::vector<std::string>{};
    }

    std::optional<std::string> SettingsValues::Set(std::string_view key, Json value)
    {
        const SettingDefinition* definition = m_registry->Find(key);
        if (!definition)
        {
            return "Unknown setting " + std::string(key);
        }
        if (auto problem = m_registry->CheckValue(*definition, value))
        {
            return std::string(key) + " " + *problem;
        }
        SetAt(m_values, key, std::move(value));
        return std::nullopt;
    }

    void SettingsValues::Reset(std::string_view key)
    {
        if (const SettingDefinition* definition = m_registry->Find(key))
        {
            SetAt(m_values, key, definition->defaultValue);
        }
    }

    bool SettingsValues::IsDefault(std::string_view key) const
    {
        const SettingDefinition* definition = m_registry->Find(key);
        return definition && Get(key) == definition->defaultValue;
    }

    Json SettingsValues::ChangedValues() const
    {
        Json changed = m_unknown;
        for (const auto& definition : m_registry->All())
        {
            const Json& value = Get(definition.key);
            if (value != definition.defaultValue)
            {
                SetAt(changed, definition.key, value);
            }
        }
        return changed;
    }

    wchar_t SettingIconGlyph(std::string_view name)
    {
        // Names and code points from the Segoe Fluent Icons table on Microsoft Learn. Only the
        // glyphs the settings use; add more from the same table.
        struct Glyph
        {
            std::string_view name;
            wchar_t point;
        };
        static constexpr Glyph kGlyphs[] = {
            {"Admin", L'\uE7EF'},          {"AllApps", L'\uE71D'},
            {"AppIconDefault", L'\uECAA'}, {"Blocked", L'\uE733'},
            {"Brightness", L'\uE706'},     {"Code", L'\uE943'},
            {"Color", L'\uE790'},          {"CommandPrompt", L'\uE756'},
            {"Contact", L'\uE77B'},        {"Diagnostic", L'\uE9D9'},
            {"Document", L'\uE8A5'},       {"Folder", L'\uE8B7'},
            {"Font", L'\uE8D2'},           {"Characters", L'\uE8C1'},
            {"FontSize", L'\uE8E9'},       {"FullScreen", L'\uE740'},
            {"Globe", L'\uE774'},          {"History", L'\uE81C'},
            {"Home", L'\uE80F'},           {"KeyboardClassic", L'\uE765'},
            {"Lightbulb", L'\uEA80'},      {"Link", L'\uE71B'},
            {"LocaleLanguage", L'\uF2B7'}, {"Mouse", L'\uE962'},
            {"Page", L'\uE7C3'},           {"Photo", L'\uE91B'},
            {"Power", L'\uE7E8'},          {"Info", L'\uE946'},
            {"Repair", L'\uE90F'},         {"Share", L'\uE72D'},
            {"Download", L'\uE896'},       {"Pin", L'\uE718'},
            {"Puzzle", L'\uEA86'},         {"QuickNote", L'\uE70B'},
            {"Recent", L'\uE823'},         {"Save", L'\uE74E'},
            {"Search", L'\uE721'},         {"Sort", L'\uE8CB'},
            {"SpeedHigh", L'\uEC4A'},      {"Volume", L'\uE767'},
            {"StockUp", L'\uEB11'},        {"Stopwatch", L'\uE916'},
            {"Sync", L'\uE895'},           {"Tag", L'\uE8EC'},
            {"TaskView", L'\uE7C4'},       {"TouchPointer", L'\uE7C9'},
            {"TVMonitor", L'\uE7F4'},      {"ViewAll", L'\uE8A9'},
            {"NewWindow", L'\uE78B'},      {"SwitchApps", L'\uE8F9'},
            {"Filter", L'\uE71C'},         {"Game", L'\uE7FC'},
            {"ZoomIn", L'\uE8A3'},         {"KeyboardShortcut", L'\uEDA7'},
            {"Bookmarks", L'\uE8A4'},      {"Tiles", L'\uECA5'},
            {"BulletedList", L'\uE8FD'},   {"Edit", L'\uE70F'},
        };
        for (const auto& glyph : kGlyphs)
        {
            if (glyph.name == name)
                return glyph.point;
        }
        return 0;
    }
}
