#include "Backup.h"

#include <chrono>
#include <format>

#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Customization/Catalog.h"
#include "UserFiles.h"

namespace AltTabPlus::Engine
{
    using Customization::Catalog;
    using Customization::CatalogKind;
    using Settings::Json;

    namespace
    {
        constexpr int kBackupVersion   = 1;
        constexpr CatalogKind kKinds[] = {CatalogKind::Theme, CatalogKind::Layout, CatalogKind::Keymap};

        void SetError(std::string* error, std::string message)
        {
            if (error)
                *error = std::move(message);
        }

        std::optional<Json> ReadJsonFile(const std::filesystem::path& path)
        {
            const auto text = Settings::ReadTextFile(path);
            if (!text)
                return std::nullopt;
            auto parsed = Settings::ParseJson(*text);
            if (!parsed || !parsed.value->is_object())
                return std::nullopt;
            return std::move(parsed.value);
        }

        // Editors find a file's schema through a link to the copy beside it, if there is one.
        std::wstring SchemaFile(std::wstring_view file)
        {
            return std::wstring(file.substr(0, file.rfind(L'.'))) + L".schema.json";
        }

        std::string Timestamp(const char* format)
        {
            const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
            return std::vformat(format, std::make_format_args(now));
        }
    }

    Json CreateBackup(const std::filesystem::path& folder)
    {
        Json backup;
        backup["format"]  = kBackupFormat;
        backup["version"] = kBackupVersion;
        backup["created"] = Timestamp("{:%FT%TZ}");
        for (const auto& file : kUserFiles)
        {
            if (auto json = ReadJsonFile(folder / file.name))
            {
                json->erase("$schema"); // a local link
                backup[std::string(file.backupKey)] = std::move(*json);
            }
        }

        const Catalog catalog(folder);
        for (const CatalogKind kind : kKinds)
        {
            Json files = Json::object();
            for (const auto& name : catalog.Names(kind))
            {
                if (!catalog.IsUserFile(kind, name))
                    continue;
                if (auto file = ReadJsonFile(catalog.UserFile(kind, name)))
                    files[name] = std::move(*file);
                else
                    ATP_LOG_WARN("Backup: skipped {}/{}.json, which isn't valid JSON", Catalog::FolderName(kind), name);
            }
            backup[std::string(Catalog::FolderName(kind))] = std::move(files);
        }
        Json components = Json::object();
        std::error_code ignored;
        for (const auto& entry : std::filesystem::directory_iterator(folder / L"components", ignored))
        {
            const auto name = Common::ToUtf8(entry.path().stem().wstring());
            if (entry.path().extension() != L".json" || !Catalog::IsValidName(name))
                continue;
            if (auto file = ReadJsonFile(entry.path()))
                components[name] = std::move(*file);
            else
                ATP_LOG_WARN("Backup: skipped components/{}.json, which isn't valid JSON", name);
        }
        backup["components"] = std::move(components);
        return backup;
    }

    bool WriteBackup(const std::filesystem::path& folder, const std::filesystem::path& destination, std::string* error)
    {
        std::error_code ignored;
        std::filesystem::create_directories(destination.parent_path(), ignored);
        return Settings::WriteTextFileAtomic(destination, Settings::DumpJson(CreateBackup(folder)), error);
    }

    RestoreResult RestoreBackup(const std::filesystem::path& folder, const Json& backup)
    {
        RestoreResult result;
        if (!backup.is_object() || backup.value("format", std::string()) != kBackupFormat)
        {
            result.error = "This isn't an AltTabPlus backup";
            return result;
        }
        if (!backup.contains("version") || !backup["version"].is_number_integer() ||
            backup["version"].get<int>() > kBackupVersion)
        {
            result.error = "This backup is from a newer version of AltTabPlus; update the app first";
            return result;
        }

        // Keep what's there now, so the restore can be undone.
        result.safetyCopy =
            folder / L"backups" / Common::ToUtf16(Timestamp("before-restore-{:%Y%m%d-%H%M%S}.alttabplus"));
        if (!WriteBackup(folder, result.safetyCopy, &result.error))
        {
            result.error =
                "Couldn't save a copy of the current settings first, so nothing was restored: " + result.error;
            return result;
        }

        const auto write = [&](const std::filesystem::path& path, Json json)
        {
            std::error_code ignored;
            std::filesystem::create_directories(path.parent_path(), ignored);
            std::string error;
            if (Settings::WriteTextFileAtomic(path, Settings::DumpJson(json), &error))
                ++result.files;
            else
                ATP_LOG_WARN("Restore: couldn't write {}: {}", Common::ToUtf8(path.wstring()), error);
        };

        const Catalog catalog(folder);
        for (const CatalogKind kind : kKinds)
        {
            const auto files = backup.find(std::string(Catalog::FolderName(kind)));
            if (files == backup.end() || !files->is_object())
                continue;
            for (auto it = files->begin(); it != files->end(); ++it)
            {
                if (!Catalog::IsValidName(it.key()) || Catalog::IsBuiltIn(kind, it.key()) || !it->is_object())
                {
                    ATP_LOG_WARN("Restore: skipped {} \"{}\"", Catalog::KindName(kind), it.key());
                    continue;
                }
                write(catalog.UserFile(kind, it.key()), it.value());
            }
        }
        if (const auto components = backup.find("components"); components != backup.end() && components->is_object())
        {
            for (auto it = components->begin(); it != components->end(); ++it)
            {
                if (Catalog::IsValidName(it.key()) && it->is_object())
                    write(folder / L"components" / (Common::ToUtf16(it.key()) + L".json"), it.value());
                else
                    ATP_LOG_WARN("Restore: skipped component \"{}\"", it.key());
            }
        }
        // Settings come last in the list: the app reloads when settings.json changes, and by then
        // the themes and layouts it names are in place.
        for (const auto& file : kUserFiles)
        {
            const auto json = backup.find(std::string(file.backupKey));
            if (json == backup.end() || !json->is_object())
                continue;
            Json restored     = *json;
            const auto schema = SchemaFile(file.name);
            if (std::filesystem::exists(folder / schema))
                restored["$schema"] = "./" + Common::ToUtf8(schema);
            write(folder / file.name, std::move(restored));
        }
        result.ok = true;
        return result;
    }

    RestoreResult RestoreBackupFile(const std::filesystem::path& folder, const std::filesystem::path& source)
    {
        const auto text = Settings::ReadTextFile(source);
        if (!text)
            return {false, "Couldn't read the backup file"};
        auto parsed = Settings::ParseJson(*text);
        if (!parsed)
            return {false, "This backup file is damaged: " + parsed.error};
        return RestoreBackup(folder, *parsed.value);
    }
}
