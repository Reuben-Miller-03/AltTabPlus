#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "Json.h"
#include "SettingsRegistry.h"

namespace AltTabPlus::Settings
{
    // Upgrades a document from `fromVersion` to `fromVersion + 1`.
    struct Migration
    {
        int fromVersion = 1;
        std::string description;
        std::function<void(Json& document)> apply;
    };

    struct MigrationResult
    {
        Json document;
        int fromVersion = 1;
        int toVersion   = 1;
        std::vector<std::string> applied; // descriptions, in order
        bool newerVersion = false;        // written by a newer app: leave it alone
        std::optional<std::string> error; // a step was missing or threw
    };

    // Runs the migrations needed to bring `document` to `currentVersion`, one version at a
    // time. A missing "version" counts as 1. On success "version" is set to currentVersion.
    MigrationResult Migrate(Json document, int currentVersion, const std::vector<Migration>& migrations);

    // One JSON file on disk (settings.json, a theme, …) with versioning, validation and safe
    // failure handling:
    //  - a file that can't be parsed or migrated is copied to "<name>.invalid.json" and the
    //    last good document (or an empty one, meaning "all defaults") is used instead;
    //  - a file written by a newer app version is loaded read-only and never overwritten;
    //  - after a migration the original is kept as "<name>.v<N>.json" and the upgraded file
    //    is written back.
    // Single-threaded.
    class ConfigFile
    {
    public:
        struct Options
        {
            std::filesystem::path path;
            int currentVersion = 1;
            std::vector<Migration> migrations;
            // Validation of the parsed, migrated document (problems are reported, not fatal).
            std::function<std::vector<ValidationIssue>(const Json&)> validate;
        };

        struct LoadResult
        {
            enum class Source
            {
                File,     // the file as read (after any migration)
                LastGood, // the file was broken; the previous good document is in use
                Empty,    // no file (or broken with nothing to fall back to): use defaults
            };
            Json document = Json::object();
            Source source = Source::Empty;
            std::vector<ValidationIssue> issues;
            std::optional<std::string> error; // why the file couldn't be used
            std::vector<std::string> migrations;
            std::filesystem::path backupPath; // where a broken or pre-migration copy went
            bool readOnly = false;            // newer version: saving is refused
        };

        explicit ConfigFile(Options options);

        LoadResult Load();

        // Writes `document` (stamped with the current version) atomically. Refused while the
        // file is read-only.
        bool Save(Json document, std::string* error = nullptr);

        // True if the file on disk differs from what we last loaded or saved, i.e. someone else
        // changed it. Used to ignore our own writes when the file watcher fires.
        bool ChangedOnDisk() const;

        const std::filesystem::path& Path() const noexcept { return m_options.path; }
        bool IsReadOnly() const noexcept { return m_readOnly; }

    private:
        std::filesystem::path BackupPath(const std::string& suffix) const;

        Options m_options;
        std::optional<Json> m_lastGood;
        std::optional<std::string> m_lastText; // file contents as we last saw or wrote them
        bool m_readOnly = false;
    };
}
