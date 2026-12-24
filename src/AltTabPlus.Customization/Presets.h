#pragma once

#include <string>
#include <vector>

#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"

namespace AltTabPlus::Customization
{
    // What a preset's switcher lists.
    enum class PresetScope
    {
        WindowsAndTabs, // like the normal switcher: windows, plus tabs as the tabs setting says
        Windows,        // windows only
        Tabs,           // every tab of the apps whose tabs are read
        Apps,           // apps to start (the palette's apps)
        Palette,        // the whole command palette
    };

    // A switcher of its own, opened by "switcher.open:<name>": its own
    // layout, theme, what it lists and how. Empty strings mean "as the settings say".
    struct SwitcherPreset
    {
        std::string name;        // used in the command id; letters, digits, '-', '_', '.'
        std::string displayName; // shown on the Shortcuts page
        std::string layout;
        std::string theme;
        PresetScope scope   = PresetScope::WindowsAndTabs;
        bool currentMonitor = false; // only the switcher's monitor
        bool currentDesktop = false; // only the desktop that's showing
        bool currentApp     = false; // only the app in front (like Alt+`)
        std::string ruleGroup;       // only windows a per-app rule puts in this group
        std::string sort;            // "", "recent", "app", "monitor", "desktop", "title"
        bool operator==(const SwitcherPreset&) const = default;
    };

    struct PresetsDocument
    {
        std::vector<SwitcherPreset> presets;
        const SwitcherPreset* Find(std::string_view name) const;
    };

    // presets.json in the settings folder. Bad entries are reported and skipped; duplicate names
    // after the first are skipped.
    PresetsDocument ParsePresets(const Settings::Json& json, std::vector<Settings::ValidationIssue>* issues = nullptr);
    Settings::Json PresetsToJson(const PresetsDocument& document);
    Settings::Json PresetsJsonSchema();
    bool IsValidPresetName(std::string_view name);
}
