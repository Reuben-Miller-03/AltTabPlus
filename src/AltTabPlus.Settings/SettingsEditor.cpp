#include "SettingsEditor.h"

#include <algorithm>
#include <cctype>

namespace AltTabPlus::Settings
{
    namespace
    {
        // The page order.
        const std::vector<std::string_view> kPageOrder = {
            "Switching", "Appearance", "Keyboard & mouse", "Search & tabs", "Apps & games", "Profiles", "System"};

        std::string Lower(std::string_view text)
        {
            std::string lower(text);
            std::transform(lower.begin(), lower.end(), lower.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return lower;
        }
    }

    std::vector<SettingsPage> BuildPages(const SettingsRegistry& registry)
    {
        std::vector<std::string> order(kPageOrder.begin(), kPageOrder.end());
        for (const auto& definition : registry.All())
        {
            if (std::find(order.begin(), order.end(), definition.category) == order.end())
                order.push_back(definition.category);
        }
        // Puts a page's own settings into `page` (those of one sub-page when `subpage` isn't "").
        const auto fill = [&](SettingsPage& page, const std::string& category, const std::string& subpage)
        {
            for (const auto& definition : registry.All())
            {
                if (definition.category != category || definition.subpage != subpage)
                    continue;
                if (!definition.parent.empty())
                    page.nested.push_back(&definition);
                else
                    (definition.advanced ? page.advanced : page.settings).push_back(&definition);
            }
        };
        std::vector<SettingsPage> pages;
        for (const auto& title : order)
        {
            SettingsPage page;
            page.title = title;
            fill(page, title, "");
            for (const auto& declared : registry.Subpages())
            {
                if (declared.category != title)
                    continue;
                SettingsPage subpage;
                subpage.title       = declared.name;
                subpage.description = declared.description;
                subpage.icon        = declared.icon;
                subpage.after       = declared.after;
                fill(subpage, title, declared.name);
                page.subpages.push_back(std::move(subpage));
            }
            if (!page.settings.empty() || !page.advanced.empty() || !page.subpages.empty())
                pages.push_back(std::move(page));
        }
        return pages;
    }

    std::pair<std::size_t, std::optional<std::size_t>> FindPageOf(const std::vector<SettingsPage>& pages,
                                                                  const SettingDefinition& definition)
    {
        for (std::size_t i = 0; i < pages.size(); ++i)
        {
            if (pages[i].title != definition.category)
                continue;
            for (std::size_t j = 0; j < pages[i].subpages.size(); ++j)
            {
                if (pages[i].subpages[j].title == definition.subpage)
                    return {i, j};
            }
            return {i, std::nullopt};
        }
        return {pages.size(), std::nullopt};
    }

    std::vector<const SettingDefinition*> SettingsPage::ChildrenOf(std::string_view key) const
    {
        std::vector<const SettingDefinition*> children;
        for (const auto* definition : nested)
        {
            if (definition->parent == key)
                children.push_back(definition);
        }
        return children;
    }

    bool IsAvailable(const SettingsRegistry& registry, const SettingDefinition& definition,
                     const SettingsValues& values)
    {
        const auto* parent = registry.Find(definition.parent);
        if (!parent || definition.worksAlone)
            return true;
        if (parent->type == SettingType::Bool)
            return values.GetBool(parent->key);
        return definition.parentValues.empty() ||
               std::find(definition.parentValues.begin(), definition.parentValues.end(),
                         values.GetString(parent->key)) != definition.parentValues.end();
    }

    FullscreenChoice FullscreenChoiceOf(const SettingsValues& values)
    {
        if (values.GetBool("switcher.gameMode"))
            return FullscreenChoice::LastWindow;
        return values.GetBool("input.passThroughFullscreen") ? FullscreenChoice::Windows : FullscreenChoice::Switcher;
    }

    std::vector<std::pair<std::string, Json>> FullscreenSettings(FullscreenChoice choice)
    {
        // Pass-through keeps its default with the last window, where it isn't looked at.
        return {{"switcher.gameMode", choice == FullscreenChoice::LastWindow},
                {"input.passThroughFullscreen", choice != FullscreenChoice::Switcher}};
    }

    std::string EnumLabel(const SettingDefinition& definition, std::size_t index)
    {
        if (index < definition.enumLabels.size())
            return definition.enumLabels[index];
        if (index >= definition.enumValues.size())
            return {};
        // "bottomLeft" -> "Bottom left"
        std::string label;
        for (const char c : definition.enumValues[index])
        {
            if (std::isupper(static_cast<unsigned char>(c)) && !label.empty())
            {
                label.push_back(' ');
                label.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            }
            else
            {
                label.push_back(c);
            }
        }
        if (!label.empty())
            label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
        return label;
    }

    std::vector<const SettingDefinition*> SearchSettings(const SettingsRegistry& registry, std::string_view query)
    {
        std::vector<std::string> words;
        std::string word;
        for (const char c : Lower(query))
        {
            if (std::isspace(static_cast<unsigned char>(c)))
            {
                if (!word.empty())
                    words.push_back(std::move(word));
                word.clear();
            }
            else
            {
                word.push_back(c);
            }
        }
        if (!word.empty())
            words.push_back(std::move(word));

        std::vector<const SettingDefinition*> found;
        if (words.empty())
            return found;
        for (const auto& definition : registry.All())
        {
            std::string haystack = Lower(definition.displayName + " " + definition.description + " " + definition.key +
                                         " " + definition.category + " " + definition.subpage + " " +
                                         definition.section + " " + definition.group + " " + definition.note);
            for (const auto& label : definition.enumLabels)
                haystack += " " + Lower(label);
            if (std::all_of(words.begin(), words.end(),
                            [&](const std::string& w) { return haystack.find(w) != std::string::npos; }))
                found.push_back(&definition);
        }
        return found;
    }

    SettingsEditor::SettingsEditor(const SettingsRegistry& registry, ConfigFile& file)
        : m_registry(registry), m_file(file), m_values(registry, Json::object())
    {
        auto loaded  = m_file.Load();
        m_loadIssues = std::move(loaded.issues);
        m_values     = SettingsValues(m_registry, loaded.document);
        m_opened     = m_values.ChangedValues();
    }

    void SettingsEditor::Apply(Json document, bool recordUndo)
    {
        if (recordUndo)
            m_undo.push_back(m_values.ChangedValues());
        m_values = SettingsValues(m_registry, document);
        std::string error;
        m_saveError = m_file.Save(m_values.ChangedValues(), &error) ? std::nullopt : std::optional<std::string>(error);
    }

    std::optional<std::string> SettingsEditor::Set(std::string_view key, Json value)
    {
        const SettingDefinition* definition = m_registry.Find(key);
        if (!definition)
            return "Unknown setting";
        if (auto problem = m_registry.CheckValue(*definition, value))
            return problem;
        if (m_values.Get(key) == value)
            return std::nullopt;
        SettingsValues next = m_values;
        next.Set(key, std::move(value));
        Apply(next.ChangedValues(), true);
        return std::nullopt;
    }

    std::optional<std::string> SettingsEditor::SetMany(const std::vector<std::pair<std::string, Json>>& values)
    {
        SettingsValues next = m_values;
        for (const auto& [key, value] : values)
        {
            if (auto problem = next.Set(key, value))
                return problem;
        }
        if (next.ChangedValues() != m_values.ChangedValues())
            Apply(next.ChangedValues(), true);
        return std::nullopt;
    }

    void SettingsEditor::Reset(std::string_view key)
    {
        if (m_values.IsDefault(key))
            return;
        SettingsValues next = m_values;
        next.Reset(key);
        Apply(next.ChangedValues(), true);
    }

    void SettingsEditor::ResetPage(const SettingsPage& page)
    {
        SettingsValues next = m_values;
        for (const auto* definition : page.settings)
            next.Reset(definition->key);
        for (const auto* definition : page.advanced)
            next.Reset(definition->key);
        for (const auto* definition : page.nested)
            next.Reset(definition->key);
        Apply(next.ChangedValues(), true);
    }

    void SettingsEditor::ResetAll()
    {
        SettingsValues next = m_values;
        for (const auto& definition : m_registry.All())
            next.Reset(definition.key);
        Apply(next.ChangedValues(), true);
    }

    void SettingsEditor::Undo()
    {
        if (m_undo.empty())
            return;
        Json previous = std::move(m_undo.back());
        m_undo.pop_back();
        Apply(std::move(previous), false);
    }

    bool SettingsEditor::Modified() const
    {
        return m_values.ChangedValues() != m_opened;
    }

    void SettingsEditor::RevertToSaved()
    {
        if (Modified())
            Apply(m_opened, true);
    }
}
