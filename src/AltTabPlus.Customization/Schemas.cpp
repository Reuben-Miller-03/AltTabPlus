#include "Schemas.h"

#include "KeymapFile.h"
#include "Layout.h"
#include "Package.h"
#include "Profiles.h"
#include "Presets.h"
#include "Workspaces.h"
#include "Rules.h"
#include "Theme.h"

namespace AltTabPlus::Customization
{
    using Settings::Json;

    namespace
    {
        // Adds the parts every file shares: the draft, a title, "$schema" and "version".
        Json Publish(Json schema, std::string_view title)
        {
            Json published;
            published["$schema"] = "https://json-schema.org/draft/2020-12/schema";
            published["title"]   = title;
            for (auto it = schema.begin(); it != schema.end(); ++it)
                published[it.key()] = it.value();
            published["type"]                  = "object";
            published["properties"]["$schema"] = Json{{"type", "string"}};
            published["properties"]["version"] = Json{{"type", "integer"}, {"description", "File format version"}};
            published["properties"]["name"] = Json{{"type", "string"}, {"description", "Unique name (the file name)"}};
            published["properties"]["displayName"] = Json{{"type", "string"}, {"description", "Name shown in the app"}};
            published["properties"]["basedOn"] =
                Json{{"type", "string"}, {"description", "Name of the built-in or user file this one changes"}};
            return published;
        }
    }

    namespace
    {
        // For files without a name/basedOn (rules.json).
        Json PublishPlain(Json schema, std::string_view title)
        {
            Json published;
            published["$schema"] = "https://json-schema.org/draft/2020-12/schema";
            published["title"]   = title;
            for (auto it = schema.begin(); it != schema.end(); ++it)
                published[it.key()] = it.value();
            published["properties"]["$schema"] = Json{{"type", "string"}};
            published["properties"]["version"] = Json{{"type", "integer"}, {"description", "File format version"}};
            return published;
        }

        // A package manifest: "version" is the package's own SemVer, not a file format number.
        Json PublishManifest()
        {
            Json published = PublishPlain(PackageJsonSchema(), "AltTabPlus package manifest");
            published["properties"]["version"] =
                Json{{"type", "string"}, {"description", "Package version (SemVer, e.g. \"1.2.0\")"}};
            return published;
        }
    }

    std::vector<SchemaFile> AllSchemas(const Settings::SettingsRegistry& settings,
                                       const Input::CommandRegistry& commands)
    {
        return {
            {"settings.schema.json", settings.JsonSchema("AltTabPlus settings")},
            {"theme.schema.json", Publish(ThemeJsonSchema(), "AltTabPlus theme")},
            {"layout.schema.json", Publish(LayoutJsonSchema(), "AltTabPlus layout")},
            {"keymap.schema.json", Publish(KeymapJsonSchema(commands), "AltTabPlus keymap")},
            {"rules.schema.json", PublishPlain(RulesJsonSchema(), "AltTabPlus per-app rules")},
            {"profiles.schema.json", PublishPlain(ProfilesJsonSchema(), "AltTabPlus profiles")},
            {"presets.schema.json", PublishPlain(PresetsJsonSchema(), "AltTabPlus switcher presets")},
            {"workspaces.schema.json", PublishPlain(WorkspacesJsonSchema(), "AltTabPlus workspaces")},
            {"package.schema.json", PublishManifest()},
        };
    }

    bool WriteSchemas(const std::filesystem::path& folder, const Settings::SettingsRegistry& settings,
                      const Input::CommandRegistry& commands, std::string* error)
    {
        std::error_code ignored;
        std::filesystem::create_directories(folder, ignored);
        for (const auto& file : AllSchemas(settings, commands))
        {
            const std::string text = Settings::DumpJson(file.schema);
            // Leave unchanged files alone, so editors watching them don't reload for nothing.
            if (const auto existing = Settings::ReadTextFile(folder / file.fileName); existing && *existing == text)
                continue;
            if (!Settings::WriteTextFileAtomic(folder / file.fileName, text, error))
                return false;
        }
        return true;
    }

    std::string SchemaLink(std::string_view kind)
    {
        return "../" + std::string(kind) + ".schema.json";
    }
}
