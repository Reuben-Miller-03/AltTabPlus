#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Json.h"

namespace AltTabPlus::Settings
{
    enum class SettingType
    {
        Bool,
        Int,
        Double,
        String,
        Enum,       // one of SettingDefinition::enumValues
        StringList, // array of strings
    };

    // How the settings window shows a setting; Auto goes by its type (a switch, a number box, a
    // drop-down, a text box).
    enum class SettingControl
    {
        Auto,
        Percent,    // Double with a range: a slider that reads "125%"
        Duration,   // Int: a drop-down of `presets` ("Short", "Normal"), and Custom in seconds
        Look,       // a theme or layout name: picture tiles
        Apps,       // a list of exe names: the apps with their icons, and Add app
        Positions,  // windows.positions: a small monitor to draw on
        Fullscreen, // part of the "When a game is full screen" choice (FullscreenChoice)
    };

    // A named amount for a Duration setting.
    struct SettingPreset
    {
        int value = 0;
        std::string label;
    };

    // One setting, declared once. Defaults, validation, the JSON
    // Schema, the settings UI and reset-to-default are all derived from this.
    struct SettingDefinition
    {
        std::string key; // dotted path in settings.json, e.g. "switcher.showDelayMs"
        SettingType type = SettingType::Bool;
        Json defaultValue;
        std::optional<double> minimum; // Int/Double
        std::optional<double> maximum;
        std::vector<std::string> enumValues; // Enum
        // Enum: what the settings window shows for each value, in the same order ("Follow Windows"
        // for "auto"). Empty: the values are shown prettified.
        std::vector<std::string> enumLabels;
        std::string displayName;
        std::string description;
        std::string category; // settings page: "Switching", "Appearance", …
        // A page inside the category's page ("Advanced" in "System"), declared with AddSubpage
        // first; "" = on the category's own page.
        std::string subpage;
        std::string section; // a heading inside the page ("Matching"); "" = none
        // The card's icon: a Segoe Fluent Icons glyph name ("Stopwatch"), see SettingIconGlyph.
        // A setting with a parent shows none.
        std::string icon;
        // A tick box in this group's card (AddGroup), instead of a card of its own: Bool, with no
        // icon and no parent.
        std::string group;
        // Shown inside this other setting's card, which then opens like a drop-down to reveal it
        // (Windows Settings' expander cards). The parent is declared earlier on the same page and
        // has no parent itself; a setting with a parent is never advanced. A Bool parent that is
        // off greys out its settings, unless `worksAlone`; an Enum parent greys out a setting
        // whose `parentValues` don't include its value.
        std::string parent;
        std::vector<std::string> parentValues;
        bool worksAlone = false;
        // A second line under the description, shown while the setting isn't at its default:
        // something to do or know once it's on.
        std::string note;
        SettingControl control = SettingControl::Auto;
        std::vector<SettingPreset> presets; // Duration, smallest first
        int unitsPerSecond   = 1000;        // Duration: what the value counts (1000 = ms, 1 = s)
        bool preview         = false;       // new and little tried: a "Preview" label
        bool advanced        = false;
        bool requiresRestart = false;
    };

    struct ValidationIssue
    {
        enum class Severity
        {
            Error,   // the value is ignored (default used instead)
            Warning, // kept or harmless (e.g. an unknown key from a newer version)
        };
        Severity severity = Severity::Error;
        std::string path; // JSON pointer, e.g. "/switcher/showDelayMs"
        std::string message;
    };

    // A page inside a settings page, reached from a card on its page (Windows Settings'
    // "System > Display"). It may hold registry settings (SettingDefinition::subpage), a section
    // the settings window builds itself, or both. One level only.
    struct SubpageDefinition
    {
        std::string category; // the page it's inside
        std::string name;     // its title, unique within the page
        std::string description;
        std::string icon; // a SettingIconGlyph name
        // The key of the setting its card comes after; "" = after the page's settings.
        std::string after;
    };

    // A card whose settings are tick boxes inside it ("What's searched"), shown where the first
    // of them is declared.
    struct SettingGroup
    {
        std::string category; // the page it's on
        std::string name;     // its title, unique
        std::string description;
        std::string icon; // a SettingIconGlyph name
    };

    class SettingsRegistry
    {
    public:
        // Returns false (and adds nothing) if the key is taken or the default is invalid.
        bool Add(SettingDefinition definition);
        // Returns false (and adds nothing) for a repeated name on its page or an unknown icon.
        bool AddSubpage(SubpageDefinition subpage);

        // Returns false (and adds nothing) for a repeated name or an unknown icon.
        bool AddGroup(SettingGroup group);
        // A setting that no longer exists: settings files may still have it. It isn't reported as
        // unknown, and is left out the next time the file is saved.
        void Retire(std::string key) { m_retired.push_back(std::move(key)); }

        const SettingDefinition* Find(std::string_view key) const;
        const SettingGroup* FindGroup(std::string_view name) const;
        const std::vector<SettingGroup>& Groups() const noexcept { return m_groups; }
        bool IsRetired(std::string_view key) const;
        const std::vector<SettingDefinition>& All() const noexcept { return m_definitions; }
        const SubpageDefinition* FindSubpage(std::string_view category, std::string_view name) const;
        // In declaration order, which is the order of their cards.
        const std::vector<SubpageDefinition>& Subpages() const noexcept { return m_subpages; }

        // Every setting at its default, as a nested document.
        Json Defaults() const;

        // Checks a whole settings document (a nested object). Missing settings are fine.
        std::vector<ValidationIssue> Validate(const Json& document) const;

        // Checks one value against its definition. Returns an error message, or nothing.
        std::optional<std::string> CheckValue(const SettingDefinition& definition, const Json& value) const;

        // JSON Schema (2020-12) describing the settings file, for editor validation/completion.
        Json JsonSchema(std::string_view title) const;

    private:
        std::vector<SettingDefinition> m_definitions;
        std::vector<SubpageDefinition> m_subpages;
        std::vector<SettingGroup> m_groups;
        std::vector<std::string> m_retired;
    };

    // Typed access to setting values: defaults overlaid with the valid values from a document.
    class SettingsValues
    {
    public:
        // Invalid values in `document` fall back to their defaults and are reported in `issues`.
        SettingsValues(const SettingsRegistry& registry, const Json& document,
                       std::vector<ValidationIssue>* issues = nullptr);

        bool GetBool(std::string_view key) const;
        std::int64_t GetInt(std::string_view key) const;
        double GetDouble(std::string_view key) const;
        std::string GetString(std::string_view key) const; // String and Enum
        std::vector<std::string> GetStringList(std::string_view key) const;
        const Json& Get(std::string_view key) const;

        // Validates and sets one value. Returns an error message on failure.
        std::optional<std::string> Set(std::string_view key, Json value);
        void Reset(std::string_view key);
        bool IsDefault(std::string_view key) const;

        // Only the values that differ from their defaults (what settings.json should contain),
        // plus any unknown keys from the original document so newer versions' settings survive.
        Json ChangedValues() const;

    private:
        const SettingsRegistry* m_registry;
        Json m_values;  // every setting, defaults filled in
        Json m_unknown; // keys we don't know, kept verbatim
    };

    // The Segoe Fluent Icons code point for a glyph name used by SettingDefinition::icon
    // ("Stopwatch" -> U+E916), or 0 for a name not in the set.
    wchar_t SettingIconGlyph(std::string_view name);

    // The app's own settings.
    void RegisterCoreSettings(SettingsRegistry& registry);
}
