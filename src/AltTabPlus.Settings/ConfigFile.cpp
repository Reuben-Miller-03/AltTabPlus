#include "ConfigFile.h"

#include <exception>

#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"

namespace AltTabPlus::Settings
{
    MigrationResult Migrate(Json document, int currentVersion, const std::vector<Migration>& migrations)
    {
        MigrationResult result;
        int version = 1;
        if (document.is_object() && document.contains("version"))
        {
            if (!document["version"].is_number_integer() || document["version"].get<int>() < 1)
            {
                result.error    = "\"version\" must be a whole number of 1 or more";
                result.document = std::move(document);
                return result;
            }
            version = document["version"].get<int>();
        }
        result.fromVersion = version;
        result.toVersion   = version;

        if (version > currentVersion)
        {
            result.newerVersion = true;
            result.document     = std::move(document);
            return result;
        }
        while (version < currentVersion)
        {
            const Migration* step = nullptr;
            for (const auto& migration : migrations)
            {
                if (migration.fromVersion == version)
                {
                    step = &migration;
                }
            }
            if (!step || !step->apply)
            {
                result.error    = "No upgrade from version " + std::to_string(version);
                result.document = std::move(document);
                return result;
            }
            try
            {
                step->apply(document);
            }
            catch (const std::exception& e)
            {
                result.error    = "Upgrade from version " + std::to_string(version) + " failed: " + e.what();
                result.document = std::move(document);
                return result;
            }
            result.applied.push_back(step->description);
            ++version;
        }
        if (document.is_object())
        {
            document["version"] = currentVersion;
        }
        result.toVersion = currentVersion;
        result.document  = std::move(document);
        return result;
    }

    ConfigFile::ConfigFile(Options options) : m_options(std::move(options)) {}

    std::filesystem::path ConfigFile::BackupPath(const std::string& suffix) const
    {
        std::filesystem::path backup = m_options.path;
        backup.replace_extension(Common::ToUtf16(suffix) + m_options.path.extension().wstring());
        return backup;
    }

    ConfigFile::LoadResult ConfigFile::Load()
    {
        LoadResult result;
        m_readOnly          = false;
        const auto fallBack = [&](std::string error)
        {
            const std::string name = Common::ToUtf8(m_options.path.filename().wstring());
            ATP_LOG_WARN("{} can't be used: {}", name, error);
            result.error = std::move(error);
            // Keep the broken file for the user to fix, then carry on with what we had.
            std::error_code ec;
            result.backupPath = BackupPath(".invalid");
            std::filesystem::copy_file(m_options.path, result.backupPath,
                                       std::filesystem::copy_options::overwrite_existing, ec);
            if (m_lastGood)
            {
                result.document = *m_lastGood;
                result.source   = LoadResult::Source::LastGood;
            }
            else
            {
                result.document = Json::object();
                result.source   = LoadResult::Source::Empty;
            }
        };

        const auto text = ReadTextFile(m_options.path);
        m_lastText      = text;
        if (!text)
        {
            return result; // no file: defaults
        }

        auto parsed = ParseJson(*text);
        if (!parsed)
        {
            fallBack(parsed.error);
            return result;
        }
        if (!parsed.value->is_object())
        {
            fallBack("The file must contain a JSON object");
            return result;
        }

        auto migrated = Migrate(std::move(*parsed.value), m_options.currentVersion, m_options.migrations);
        if (migrated.error)
        {
            fallBack(*migrated.error);
            return result;
        }

        result.document   = std::move(migrated.document);
        result.source     = LoadResult::Source::File;
        result.migrations = migrated.applied;
        if (migrated.newerVersion)
        {
            m_readOnly      = true;
            result.readOnly = true;
            ATP_LOG_WARN("{} is from a newer version of AltTab+; it won't be changed",
                         Common::ToUtf8(m_options.path.filename().wstring()));
        }
        if (m_options.validate)
        {
            result.issues = m_options.validate(result.document);
        }
        m_lastGood = result.document;

        if (!migrated.applied.empty())
        {
            // Keep the original, then write the upgraded file.
            std::error_code ec;
            result.backupPath = BackupPath(".v" + std::to_string(migrated.fromVersion));
            std::filesystem::copy_file(m_options.path, result.backupPath,
                                       std::filesystem::copy_options::overwrite_existing, ec);
            std::string error;
            if (!Save(result.document, &error))
            {
                ATP_LOG_WARN("Couldn't save upgraded {}: {}", Common::ToUtf8(m_options.path.filename().wstring()),
                             error);
            }
        }
        return result;
    }

    bool ConfigFile::Save(Json document, std::string* error)
    {
        if (m_readOnly)
        {
            if (error)
            {
                *error = "The file is from a newer version of AltTab+ and won't be overwritten";
            }
            return false;
        }
        if (!document.is_object())
        {
            if (error)
            {
                *error = "Only JSON objects can be saved";
            }
            return false;
        }
        // Version first, so it's the first thing people see when they open the file.
        Json ordered       = Json::object();
        ordered["version"] = m_options.currentVersion;
        for (auto it = document.begin(); it != document.end(); ++it)
        {
            if (it.key() != "version")
            {
                ordered[it.key()] = it.value();
            }
        }
        const std::string text = DumpJson(ordered);
        if (!WriteTextFileAtomic(m_options.path, text, error))
        {
            return false;
        }
        m_lastText = text;
        m_lastGood = std::move(ordered);
        return true;
    }

    bool ConfigFile::ChangedOnDisk() const
    {
        return ReadTextFile(m_options.path) != m_lastText;
    }
}
