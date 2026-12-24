#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"

namespace AltTabPlus::Customization
{
    struct SchemaFile
    {
        std::string fileName; // "theme.schema.json"
        Settings::Json schema;
    };

    // The JSON Schemas (2020-12) of every user-editable file: settings, themes, layouts and
    // keymaps. They're generated from the settings registry and the loaders themselves, so they
    // always match what the app accepts. Editors such as VS Code use them (through a file's
    // "$schema") for completion and validation.
    std::vector<SchemaFile> AllSchemas(const Settings::SettingsRegistry& settings,
                                       const Input::CommandRegistry& commands);

    // Writes AllSchemas into `folder` (the settings folder; theme, layout and keymap files in
    // its subfolders link to them as "../theme.schema.json" etc.).
    bool WriteSchemas(const std::filesystem::path& folder, const Settings::SettingsRegistry& settings,
                      const Input::CommandRegistry& commands, std::string* error = nullptr);

    // The "$schema" value a file of this kind in the user folder uses ("../theme.schema.json").
    std::string SchemaLink(std::string_view kind);
}
