#pragma once

#include <filesystem>
#include <string>

#include "AltTabPlus.Customization/Presets.h"
#include "AltTabPlus.Customization/Profiles.h"
#include "AltTabPlus.Customization/Rules.h"
#include "AltTabPlus.Customization/Workspaces.h"

namespace AltTabPlus::UI
{
    // The settings folder's rule, profile, preset and workspace files as the settings sections
    // read and write them. A missing or broken file reads as empty. UI thread.
    std::filesystem::path RulesPath();
    Customization::RulesDocument LoadRulesFile();
    // False with `error` set when the file couldn't be written.
    bool SaveRulesFile(const Customization::RulesDocument& document, std::string* error);

    std::filesystem::path ProfilesPath();
    // Settings in each profile are checked against `registry`.
    Customization::ProfilesDocument LoadProfilesFile(const Settings::SettingsRegistry& registry);
    bool SaveProfilesFile(const Customization::ProfilesDocument& document, std::string* error);

    // presets.json (switcher presets) and workspaces.json; the app reloads both by itself.
    Customization::PresetsDocument LoadPresetsFile();
    bool SavePresetsFile(const Customization::PresetsDocument& document, std::string* error);
    Customization::WorkspacesDocument LoadWorkspacesFile();
    bool SaveWorkspacesFile(const Customization::WorkspacesDocument& document, std::string* error);
}
