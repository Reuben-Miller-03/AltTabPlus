#pragma once

#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"

namespace AltTabPlus::Customization
{
    // Reads optional fields from user-written JSON (themes, layouts, keymaps) into structs that
    // already hold defaults. A missing field keeps its default silently; a wrong type or
    // out-of-range value keeps the default and reports an error at its JSON-pointer path;
    // unknown keys are warnings (they may be from a newer version).
    //
    // Schema mode: constructed with a `schema` output, the reader also records a JSON Schema
    // (2020-12) of every field it is asked to read, and Object() hands back an empty object for
    // missing children so the loader walks every section. Running a loader over `{}` this way
    // produces the schema of its file format, so the published schemas can't drift from what
    // the loader accepts. Fields a loader parses by hand are added with Describe().
    class JsonReader
    {
    public:
        using Json = Settings::Json;

        explicit JsonReader(std::vector<Settings::ValidationIssue>* issues, Json* schema = nullptr)
            : m_issues(issues), m_schema(schema)
        {
        }

        bool RecordingSchema() const noexcept { return m_schema != nullptr; }
        // Schema mode only: merges `fragment` into the schema of the field at JSON-pointer `path`.
        void Describe(const std::string& path, const Json& fragment);

        void Error(const std::string& path, std::string message);
        void Warning(const std::string& path, std::string message);

        void CheckKnownKeys(const Json& object, const std::string& path, std::initializer_list<std::string_view> known);

        // The child object at `key`, or nullptr (reporting an error if it exists but isn't an object).
        const Json* Object(const Json& object, std::string_view key, const std::string& path);

        bool Number(const Json& object, std::string_view key, const std::string& path, double& out, double minimum,
                    double maximum);
        bool Int(const Json& object, std::string_view key, const std::string& path, int& out, int minimum, int maximum);
        bool Bool(const Json& object, std::string_view key, const std::string& path, bool& out);
        bool String(const Json& object, std::string_view key, const std::string& path, std::string& out);
        bool StringMap(const Json& object, std::string_view key, const std::string& path,
                       std::map<std::string, std::string>& out);

        template <class E>
        bool Enum(const Json& object, std::string_view key, const std::string& path, E& out,
                  std::initializer_list<std::pair<std::string_view, E>> values)
        {
            if (m_schema)
            {
                Json names = Json::array();
                for (const auto& [name, value] : values)
                    names.push_back(std::string(name));
                Describe(Child(path, key), Json{{"type", "string"}, {"enum", names}});
            }
            std::string text;
            if (!String(object, key, path, text))
            {
                return false;
            }
            for (const auto& [name, value] : values)
            {
                if (name == text)
                {
                    out = value;
                    return true;
                }
            }
            std::string allowed;
            for (const auto& [name, value] : values)
            {
                allowed += (allowed.empty() ? "\"" : ", \"") + std::string(name) + "\"";
            }
            Error(Child(path, key), "\"" + text + "\" isn't allowed; use one of " + allowed);
            return false;
        }

        static std::string Child(const std::string& path, std::string_view key)
        {
            return path + "/" + std::string(key);
        }

    private:
        Json& SchemaNode(const std::string& path);
        void Record(const std::string& path, const Json& fragment)
        {
            if (m_schema)
                Describe(path, fragment);
        }

        std::vector<Settings::ValidationIssue>* m_issues;
        Json* m_schema = nullptr;
    };
}
