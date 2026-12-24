#include "pch.h"

#include "SettingsFiles.h"

#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Settings/Json.h"

namespace AltTabPlus::UI
{
    std::filesystem::path RulesPath()
    {
        return Engine::AppDataFolder() / L"rules.json";
    }

    Customization::RulesDocument LoadRulesFile()
    {
        const auto text = Settings::ReadTextFile(RulesPath());
        if (!text)
            return {};
        auto parsed = Settings::ParseJson(*text);
        return parsed ? Customization::ParseRules(*parsed.value) : Customization::RulesDocument{};
    }

    bool SaveRulesFile(const Customization::RulesDocument& document, std::string* error)
    {
        return Settings::WriteTextFileAtomic(RulesPath(), Settings::DumpJson(Customization::RulesToJson(document)),
                                             error);
    }

    std::filesystem::path ProfilesPath()
    {
        return Engine::AppDataFolder() / L"profiles.json";
    }

    Customization::ProfilesDocument LoadProfilesFile(const Settings::SettingsRegistry& registry)
    {
        const auto text = Settings::ReadTextFile(ProfilesPath());
        if (!text)
            return {};
        auto parsed = Settings::ParseJson(*text);
        return parsed ? Customization::ParseProfiles(*parsed.value, registry) : Customization::ProfilesDocument{};
    }

    bool SaveProfilesFile(const Customization::ProfilesDocument& document, std::string* error)
    {
        return Settings::WriteTextFileAtomic(ProfilesPath(),
                                             Settings::DumpJson(Customization::ProfilesToJson(document)), error);
    }

    Customization::PresetsDocument LoadPresetsFile()
    {
        const auto text = Settings::ReadTextFile(Engine::AppDataFolder() / L"presets.json");
        if (!text)
            return {};
        auto parsed = Settings::ParseJson(*text);
        return parsed ? Customization::ParsePresets(*parsed.value) : Customization::PresetsDocument{};
    }

    bool SavePresetsFile(const Customization::PresetsDocument& document, std::string* error)
    {
        return Settings::WriteTextFileAtomic(Engine::AppDataFolder() / L"presets.json",
                                             Settings::DumpJson(Customization::PresetsToJson(document)), error);
    }

    Customization::WorkspacesDocument LoadWorkspacesFile()
    {
        const auto text = Settings::ReadTextFile(Engine::AppDataFolder() / L"workspaces.json");
        if (!text)
            return {};
        auto parsed = Settings::ParseJson(*text);
        return parsed ? Customization::ParseWorkspaces(*parsed.value) : Customization::WorkspacesDocument{};
    }

    bool SaveWorkspacesFile(const Customization::WorkspacesDocument& document, std::string* error)
    {
        return Settings::WriteTextFileAtomic(Engine::AppDataFolder() / L"workspaces.json",
                                             Settings::DumpJson(Customization::WorkspacesToJson(document)), error);
    }
}
