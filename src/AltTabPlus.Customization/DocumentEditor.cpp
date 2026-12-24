#include "DocumentEditor.h"

#include <algorithm>

#include "BuiltIns.h"
#include "Library.h"

namespace AltTabPlus::Customization
{
    namespace
    {
        // Allowed values anywhere in a schema; field names only where the form shows them (an
        // element of a card template has its own names in the designer).
        void CollectNames(const Settings::Json& schema, bool fields, std::set<std::string>& names)
        {
            if (schema.is_array())
            {
                for (const auto& item : schema)
                    CollectNames(item, fields, names);
                return;
            }
            if (!schema.is_object())
                return;
            for (const auto& [key, value] : schema.items())
            {
                if (key == "enum" && value.is_array())
                {
                    // A template's data fields ("desktop.name") are shown as they're written.
                    if (std::any_of(value.begin(), value.end(),
                                    [](const Settings::Json& allowed)
                                    {
                                        return allowed.is_string() &&
                                               allowed.get<std::string>().find('.') != std::string::npos;
                                    }))
                        continue;
                    for (const auto& allowed : value)
                    {
                        if (allowed.is_string() && !allowed.get_ref<const std::string&>().empty())
                            names.insert(allowed.get<std::string>());
                    }
                }
                else if (key == "properties" && value.is_object())
                {
                    for (const auto& [name, field] : value.items())
                    {
                        const bool isTemplate = name == "template" || name == "panel" || name == "components";
                        if (fields && !isTemplate && !field.contains("properties"))
                            names.insert(name);
                        CollectNames(field, fields && !isTemplate, names);
                    }
                }
                else
                {
                    CollectNames(value, fields && key != "$defs", names);
                }
            }
        }
    }

    std::string PlainName(std::string_view value)
    {
        std::string text;
        for (std::size_t i = 0; i < value.size(); ++i)
        {
            const char c = value[i];
            if (i > 0 && c >= 'A' && c <= 'Z')
            {
                text.push_back(' ');
                text.push_back(static_cast<char>(c - 'A' + 'a'));
            }
            else
            {
                text.push_back(i == 0 && c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c);
            }
        }
        return text;
    }

    std::set<std::string> EditorNames()
    {
        std::set<std::string> names;
        for (const auto token : AllColorTokens())
            names.emplace(token);
        CollectNames(LayoutJsonSchema(), true, names);
        CollectNames(ThemeJsonSchema(), false, names);
        for (const char* unseen : {"$schema", "version", "name", "displayName", "basedOn", "commandId"})
            names.erase(unseen);
        return names;
    }

    using Settings::Json;

    namespace
    {
        // Fields that describe the file rather than the look.
        void StripFileFields(Json& json)
        {
            for (const char* key : {"$schema", "version", "name", "displayName", "basedOn"})
                json.erase(key);
        }

        // Removes the field at `pointer` and any objects left empty above it.
        void Erase(Json& json, const Json::json_pointer& pointer)
        {
            if (pointer.empty() || !json.contains(pointer))
                return;
            json[pointer.parent_pointer()].erase(pointer.back());
            auto parent = pointer.parent_pointer();
            while (!parent.empty() && json[parent].is_object() && json[parent].empty())
            {
                const auto above = parent.parent_pointer();
                json[above].erase(parent.back());
                parent = above;
            }
        }
    }

    DocumentEditor::DocumentEditor(const Catalog& catalog, CatalogKind kind, std::string name)
        : m_catalog(catalog), m_kind(kind), m_name(std::move(name))
    {
        if (!m_catalog.Exists(m_kind, m_name))
            m_name = std::string(m_kind == CatalogKind::Theme ? kDefaultTheme : kDefaultLayout);
        m_builtIn       = m_catalog.IsReadOnly(m_kind, m_name);
        const auto file = m_catalog.FileJson(m_kind, m_name);
        m_displayName   = file ? file->value("displayName", m_name) : m_name;
        if (m_builtIn)
        {
            m_basedOn = m_name;
            if (auto resolved = m_catalog.ResolvedJson(m_kind, m_name))
                m_base = std::move(*resolved);
        }
        else
        {
            m_basedOn = file ? file->value("basedOn", std::string()) : std::string();
            if (!m_basedOn.empty())
            {
                if (auto resolved = m_catalog.ResolvedJson(m_kind, m_basedOn))
                    m_base = std::move(*resolved);
            }
            if (file)
                m_own = *file;
        }
        StripFileFields(m_base);
        StripFileFields(m_own);
        m_saved = m_own;
    }

    Json DocumentEditor::Effective() const
    {
        return Settings::MergeJson(m_base, m_own);
    }

    Json DocumentEditor::Value(const std::string& pointer) const
    {
        const Json effective = Effective();
        const Json::json_pointer path(pointer);
        if (effective.contains(path))
            return effective[path];
        // Not written anywhere: the default the theme loads with.
        const Json full = Full(effective);
        return full.contains(path) ? full[path] : Json();
    }

    bool DocumentEditor::IsOwn(const std::string& pointer) const
    {
        return m_own.contains(Json::json_pointer(pointer));
    }

    std::optional<std::string> DocumentEditor::Set(const std::string& pointer, Json value)
    {
        Json own                         = m_own;
        own[Json::json_pointer(pointer)] = std::move(value);
        for (const auto& issue : Parse(Settings::MergeJson(m_base, own)))
        {
            if (issue.severity == ValidationIssue::Severity::Error)
                return issue.path + " " + issue.message;
        }
        m_own = std::move(own);
        return std::nullopt;
    }

    void DocumentEditor::Reset(const std::string& pointer)
    {
        Erase(m_own, Json::json_pointer(pointer));
    }

    std::vector<ValidationIssue> DocumentEditor::Check(bool dark, const SystemColors& system) const
    {
        std::vector<ValidationIssue> issues;
        if (m_kind != CatalogKind::Theme)
            return Parse(Effective());
        const ThemeDocument document = ParseTheme(Effective(), &issues);
        const ResolvedTheme resolved = ResolveTheme(document, dark, system);
        issues.insert(issues.end(), resolved.issues.begin(), resolved.issues.end());
        return issues;
    }

    std::vector<ValidationIssue> DocumentEditor::Parse(const Json& json) const
    {
        std::vector<ValidationIssue> issues;
        if (m_kind == CatalogKind::Theme)
            ParseTheme(json, &issues);
        else
            ParseLayout(json, &issues);
        return issues;
    }

    Json DocumentEditor::Full(const Json& json) const
    {
        return m_kind == CatalogKind::Theme ? ThemeToJson(ParseTheme(json)) : LayoutToJson(ParseLayout(json));
    }

    std::optional<std::string> DocumentEditor::Save(std::string* error)
    {
        std::string name        = m_name;
        std::string displayName = m_displayName;
        if (m_builtIn)
        {
            name        = UniqueName(m_catalog, m_kind, m_name + "-custom");
            displayName = m_displayName + " (custom)";
        }
        Json document           = Json::object();
        document["displayName"] = displayName;
        if (!m_basedOn.empty())
            document["basedOn"] = m_basedOn;
        for (auto it = m_own.begin(); it != m_own.end(); ++it)
            document[it.key()] = it.value();
        if (!SaveUserFile(m_catalog, m_kind, name, std::move(document), error))
            return std::nullopt;
        m_name        = name;
        m_displayName = displayName;
        m_builtIn     = false;
        m_saved       = m_own;
        return name;
    }
}
