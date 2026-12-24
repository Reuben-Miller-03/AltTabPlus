#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ConfigFile.h"
#include "SettingsRegistry.h"

namespace AltTabPlus::Settings
{
    // One page of the settings window: a category's settings in
    // declaration order, the everyday ones in `settings` and the advanced ones (shown under
    // "More options" at the end of the page) in `advanced`.
    struct SettingsPage
    {
        std::string title;
        std::string description;                        // a sub-page's, for its card
        std::string icon;                               // a sub-page's (a SettingIconGlyph name)
        std::vector<const SettingDefinition*> settings; // top-level everyday settings
        std::vector<const SettingDefinition*> advanced; // under "More options"
        // Settings shown inside another setting's card (SettingDefinition::parent), in
        // declaration order; not in `settings` or `advanced`.
        std::vector<const SettingDefinition*> nested;
        // The pages inside this one (SubpageDefinition), in declaration order; their settings
        // aren't in this page's lists. Only a top-level page has them.
        std::vector<SettingsPage> subpages;
        std::string after; // a sub-page's: the key of the setting its card comes after, or ""

        // The settings shown inside `key`'s card.
        std::vector<const SettingDefinition*> ChildrenOf(std::string_view key) const;
    };

    // The pages in the order the settings window shows them: the fixed page order first, then any
    // other category in declaration order. Pages with neither settings nor sub-pages are dropped;
    // declared sub-pages are kept even without registry settings (the window fills them).
    std::vector<SettingsPage> BuildPages(const SettingsRegistry& registry);

    // Where `definition` is shown: its page's index in `pages` (pages.size() if none) and, for a
    // setting on a sub-page, that sub-page's index.
    std::pair<std::size_t, std::optional<std::size_t>> FindPageOf(const std::vector<SettingsPage>& pages,
                                                                  const SettingDefinition& definition);

    // The label shown for one of an enum setting's values: its enumLabels entry, or the value
    // prettified ("bottomLeft" -> "Bottom left").
    std::string EnumLabel(const SettingDefinition& definition, std::size_t index);

    // Whether changing `definition` does anything now: false while the switch it belongs to is off,
    // or its parent is on a choice it isn't for.
    bool IsAvailable(const SettingsRegistry& registry, const SettingDefinition& definition,
                     const SettingsValues& values);

    // What Alt+Tab does while a game is full screen. One choice in the settings window, two
    // switches in settings.json (input.passThroughFullscreen and switcher.gameMode, which wins).
    enum class FullscreenChoice
    {
        Windows,    // Windows' own Alt+Tab
        LastWindow, // straight to the last window, without showing the switcher
        Switcher,   // the switcher, as everywhere else
    };
    FullscreenChoice FullscreenChoiceOf(const SettingsValues& values);
    // The settings that make it so.
    std::vector<std::pair<std::string, Json>> FullscreenSettings(FullscreenChoice choice);

    // Settings whose name, description, key, page, section or choices contain every word of `query`
    // (case-insensitive), advanced ones included: search always finds everything.
    std::vector<const SettingDefinition*> SearchSettings(const SettingsRegistry& registry, std::string_view query);

    // What the settings window edits: the values in settings.json. Every change is validated and
    // saved straight away (the running app picks it up through its file watcher), and can be
    // undone one step at a time or all at once ("Revert to saved" goes back to the file as it
    // was when the window opened). UI thread only.
    class SettingsEditor
    {
    public:
        SettingsEditor(const SettingsRegistry& registry, ConfigFile& file);

        const SettingsValues& Values() const noexcept { return m_values; }
        const std::vector<ValidationIssue>& LoadIssues() const noexcept { return m_loadIssues; }

        // Returns an error message when the value is invalid (nothing changes then).
        std::optional<std::string> Set(std::string_view key, Json value);
        // Several settings as one change (one undo step). Nothing changes if one of them is invalid.
        std::optional<std::string> SetMany(const std::vector<std::pair<std::string, Json>>& values);
        void Reset(std::string_view key);
        void ResetPage(const SettingsPage& page); // its "More options" too
        void ResetAll();

        bool CanUndo() const noexcept { return !m_undo.empty(); }
        void Undo();
        bool Modified() const; // differs from when the editor opened
        void RevertToSaved();

        // The last save's error, if it failed (e.g. the file is from a newer version).
        const std::optional<std::string>& SaveError() const noexcept { return m_saveError; }

    private:
        void Apply(Json document, bool recordUndo);

        const SettingsRegistry& m_registry;
        ConfigFile& m_file;
        SettingsValues m_values;
        Json m_opened; // the changed values when the editor opened
        std::vector<Json> m_undo;
        std::vector<ValidationIssue> m_loadIssues;
        std::optional<std::string> m_saveError;
    };
}
