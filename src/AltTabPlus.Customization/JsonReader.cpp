#include "JsonReader.h"

#include <algorithm>

namespace AltTabPlus::Customization
{
    using Severity = Settings::ValidationIssue::Severity;

    Settings::Json& JsonReader::SchemaNode(const std::string& path)
    {
        Json* node        = m_schema;
        std::size_t start = 1; // paths start with '/'
        while (start <= path.size() && !path.empty())
        {
            const std::size_t end = std::min(path.find('/', start), path.size());
            (*node)["type"]       = "object";
            node                  = &(*node)["properties"][path.substr(start, end - start)];
            start                 = end + 1;
        }
        if (node->is_null())
            *node = Json::object();
        return *node;
    }

    void JsonReader::Describe(const std::string& path, const Json& fragment)
    {
        if (m_schema)
            SchemaNode(path).merge_patch(fragment);
    }

    void JsonReader::Error(const std::string& path, std::string message)
    {
        if (m_issues)
        {
            m_issues->push_back({Severity::Error, path, std::move(message)});
        }
    }

    void JsonReader::Warning(const std::string& path, std::string message)
    {
        if (m_issues)
        {
            m_issues->push_back({Severity::Warning, path, std::move(message)});
        }
    }

    void JsonReader::CheckKnownKeys(const Json& object, const std::string& path,
                                    std::initializer_list<std::string_view> known)
    {
        if (m_schema)
        {
            Json& node                   = SchemaNode(path);
            node["type"]                 = "object";
            node["additionalProperties"] = false;
            for (const auto key : known)
            {
                Json& property = node["properties"][std::string(key)];
                if (property.is_null())
                    property = Json::object();
            }
        }
        if (!object.is_object())
        {
            return;
        }
        for (auto it = object.begin(); it != object.end(); ++it)
        {
            if (std::find(known.begin(), known.end(), it.key()) == known.end())
            {
                Warning(Child(path, it.key()), "Unknown field \"" + it.key() + "\" (ignored)");
            }
        }
    }

    const Settings::Json* JsonReader::Object(const Json& object, std::string_view key, const std::string& path)
    {
        auto found = object.find(std::string(key));
        if (found == object.end())
        {
            if (m_schema)
            {
                static const Json kEmpty = Json::object();
                Describe(Child(path, key), Json{{"type", "object"}});
                return &kEmpty; // walk the section anyway, to record its fields
            }
            return nullptr;
        }
        if (!found->is_object())
        {
            Error(Child(path, key), "must be an object");
            return nullptr;
        }
        return &*found;
    }

    bool JsonReader::Number(const Json& object, std::string_view key, const std::string& path, double& out,
                            double minimum, double maximum)
    {
        Record(Child(path, key), Json{{"type", "number"}, {"minimum", minimum}, {"maximum", maximum}});
        auto found = object.find(std::string(key));
        if (found == object.end())
        {
            return false;
        }
        if (!found->is_number())
        {
            Error(Child(path, key), "must be a number");
            return false;
        }
        const double value = found->get<double>();
        if (value < minimum || value > maximum)
        {
            Error(Child(path, key), "must be between " + std::to_string(minimum) + " and " + std::to_string(maximum));
            return false;
        }
        out = value;
        return true;
    }

    bool JsonReader::Int(const Json& object, std::string_view key, const std::string& path, int& out, int minimum,
                         int maximum)
    {
        Record(Child(path, key), Json{{"type", "integer"}, {"minimum", minimum}, {"maximum", maximum}});
        auto found = object.find(std::string(key));
        if (found == object.end())
        {
            return false;
        }
        if (!found->is_number_integer())
        {
            Error(Child(path, key), "must be a whole number");
            return false;
        }
        const auto value = found->get<long long>();
        if (value < minimum || value > maximum)
        {
            Error(Child(path, key), "must be between " + std::to_string(minimum) + " and " + std::to_string(maximum));
            return false;
        }
        out = static_cast<int>(value);
        return true;
    }

    bool JsonReader::Bool(const Json& object, std::string_view key, const std::string& path, bool& out)
    {
        Record(Child(path, key), Json{{"type", "boolean"}});
        auto found = object.find(std::string(key));
        if (found == object.end())
        {
            return false;
        }
        if (!found->is_boolean())
        {
            Error(Child(path, key), "must be true or false");
            return false;
        }
        out = found->get<bool>();
        return true;
    }

    bool JsonReader::String(const Json& object, std::string_view key, const std::string& path, std::string& out)
    {
        Record(Child(path, key), Json{{"type", "string"}});
        auto found = object.find(std::string(key));
        if (found == object.end())
        {
            return false;
        }
        if (!found->is_string())
        {
            Error(Child(path, key), "must be text");
            return false;
        }
        out = found->get<std::string>();
        return true;
    }

    bool JsonReader::StringMap(const Json& object, std::string_view key, const std::string& path,
                               std::map<std::string, std::string>& out)
    {
        Record(Child(path, key), Json{{"type", "object"}, {"additionalProperties", Json{{"type", "string"}}}});
        const Json* map = Object(object, key, path);
        if (!map)
        {
            return false;
        }
        for (auto it = map->begin(); it != map->end(); ++it)
        {
            if (!it->is_string())
            {
                Error(Child(Child(path, key), it.key()), "must be text");
                continue;
            }
            out[it.key()] = it->get<std::string>();
        }
        return true;
    }
}
