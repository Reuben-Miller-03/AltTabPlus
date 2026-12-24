#pragma once

#include <string>
#include <vector>

#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Input/Keymap.h"
#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"

namespace AltTabPlus::Customization
{
    using Settings::Json;
    using Settings::ValidationIssue;

    // A keymap file:
    //   {"version": 1, "name": "vim", "displayName": "Vim", "basedOn": "windows",
    //    "bindings": [{"keys": "H", "command": "nav.left"}, …],
    //    "remove": ["Ctrl+W"]}
    struct KeymapDocument
    {
        std::string name;
        std::string displayName;
        std::string basedOn;
        Input::Keymap keymap;                // this file's own bindings
        std::vector<Input::KeyChord> remove; // base bindings to drop
    };

    // Reads a keymap file. Unparseable keys are reported at /bindings/N/keys and skipped.
    KeymapDocument ParseKeymapDocument(const Json& json, std::vector<ValidationIssue>* issues = nullptr);
    Json KeymapDocumentToJson(const KeymapDocument& document);
    // JSON Schema of keymap files, generated from ParseKeymapDocument; commands are limited to
    // the registry's ids.
    Json KeymapJsonSchema(const Input::CommandRegistry& registry);

    // `derived` on top of `base`: base bindings whose keys `derived` rebinds or removes are
    // dropped, then derived's bindings are added. The result has derived's name.
    Input::Keymap MergeKeymaps(const Input::Keymap& base, const KeymapDocument& derived);

    // Problems with a finished keymap (unknown commands, clashes, Windows-reserved keys),
    // as issues with /bindings/N paths into the keymap's binding list.
    std::vector<ValidationIssue> CheckKeymap(const Input::Keymap& keymap, const Input::CommandRegistry& registry);
}
