#pragma once

#include "SettingItem.g.h"
#include "SettingTemplateSelector.g.h"

#include <functional>
#include <string>
#include <vector>

#include "AltTabPlus.Settings/Json.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See SettingItem.idl. Made by the settings window (SettingsWindow::MakeItem), never from
    // XAML. Converts between the JSON value and the property its card binds to.
    struct SettingItem : SettingItemT<SettingItem>
    {
        struct Options
        {
            std::string key;
            std::wstring kind; // see SettingItem.idl
            std::wstring header;
            std::wstring description;
            std::wstring note;
            std::wstring glyph;                // a Segoe Fluent Icons character, or empty
            std::wstring trailing = L"\uE76C"; // page: the glyph at the card's end
            bool local            = false;     // not in settings.json (Start with Windows): `changed` stores it
            bool child            = false;     // shown inside another setting's card
            bool integer          = false;     // number: round to whole numbers
            double minimum        = -1.7976931348623157e308;
            double maximum        = 1.7976931348623157e308;
            std::vector<std::string> values;  // choice: what's saved
            std::vector<std::wstring> labels; // choice: what's shown
            bool first   = false;             // a section heading at the top of the page
            bool missing = false;             // it needs hardware this PC doesn't have
            std::vector<int> amounts;         // duration: what each label but the last (Custom) stands for
            int unitsPerSecond = 1000;        // duration
            std::wstring changedNote;         // shown after `note` while it isn't at its default
            std::wstring status;
            std::wstring badge;
            std::wstring button; // action: its text
            // A card over several settings (the full-screen choice): how to read its value.
            std::vector<std::string> keys;
            std::function<::AltTabPlus::Settings::Json()> read;
            std::function<void(const std::string& key, ::AltTabPlus::Settings::Json value)> changed;
            std::function<void(const std::string& key)> reset;
            std::function<void()> open; // page: show it; action: do it
        };

        explicit SettingItem(Options options);

        // Shows `value` without reporting it as a change (loading, or putting back a refused value).
        void Load(const ::AltTabPlus::Settings::Json& value);
        void SetModified(bool modified);
        const std::string& KeyUtf8() const noexcept { return m_options.key; }
        bool IsSection() const noexcept { return m_options.kind == L"section"; }
        // Stands for a setting (not a heading or a link to a page).
        bool HasValue() const noexcept { return !m_options.local && !m_options.read && !m_options.key.empty(); }
        // The value as it's stored now, for a card over several settings.
        const std::function<::AltTabPlus::Settings::Json()>& Reader() const noexcept { return m_options.read; }
        // SettingsSectionHeaderStyle's, without the room above for a page's first heading.
        Microsoft::UI::Xaml::Thickness HeadingMargin() const noexcept
        {
            return {1, m_options.first ? 0.0 : 28.0, 0, 4};
        }
        bool Missing() const noexcept { return m_options.missing; }
        const std::vector<std::string>& Keys() const noexcept { return m_options.keys; }
        // Whether the card is for the setting `key`.
        bool IsFor(std::string_view key) const;

        hstring Key() const;
        hstring Kind() const { return hstring(m_options.kind); }
        hstring Header() const { return hstring(m_options.header); }
        hstring Description() const { return hstring(m_options.description); }
        hstring Note() const;
        hstring Glyph() const { return hstring(m_options.glyph); }

        Windows::Foundation::Collections::IObservableVector<Windows::Foundation::IInspectable> Children() const
        {
            return m_children;
        }
        // The settings shown inside this card (SettingsWindow adds them after making the item).
        void AddChild(SettingItem& child);
        bool IsChild() const noexcept { return m_options.child; }
        bool IsExpanded() const noexcept { return m_expanded; }
        void IsExpanded(bool value);
        bool IsAvailable() const noexcept { return m_available; }
        void SetAvailable(bool available);

        bool IsOn() const noexcept { return m_isOn; }
        void IsOn(bool value);
        hstring StateText() const;
        double Number() const noexcept { return m_number; }
        void Number(double value);
        int32_t SelectedIndex() const noexcept { return m_selectedIndex; }
        void SelectedIndex(int32_t value);
        hstring Text() const { return m_text; }
        void Text(hstring const& value);

        double Minimum() const noexcept { return m_options.minimum; }
        double Maximum() const noexcept { return m_options.maximum; }
        Windows::Foundation::Collections::IObservableVector<Windows::Foundation::IInspectable> Choices() const
        {
            return m_choices;
        }

        hstring NumberText() const;
        bool IsCustom() const noexcept
        {
            return !m_options.amounts.empty() && m_selectedIndex == static_cast<int32_t>(m_options.amounts.size());
        }
        double Seconds() const noexcept { return m_number / m_options.unitsPerSecond; }
        void Seconds(double value);
        Windows::Foundation::IReference<bool> IsTicked() const { return m_isOn; }
        void IsTicked(Windows::Foundation::IReference<bool> const& value) { IsOn(value && value.Value()); }
        hstring Status() const { return m_status; }
        void SetStatus(std::wstring_view status);
        hstring Badge() const { return hstring(m_options.badge); }
        hstring ButtonText() const { return hstring(m_options.button); }
        bool CanPress() const noexcept { return m_canPress; }
        void SetCanPress(bool value);
        void SetDescription(std::wstring description);

        bool IsModified() const noexcept { return m_modified; }
        void Reset();
        hstring Trailing() const { return hstring(m_options.trailing); }
        void Open() const
        {
            if (m_options.open)
                m_options.open();
        }

        event_token PropertyChanged(Microsoft::UI::Xaml::Data::PropertyChangedEventHandler const& handler);
        void PropertyChanged(event_token const& token) noexcept;

    private:
        void Raise(const wchar_t* property);
        void LoadDuration(int amount);
        void Report(::AltTabPlus::Settings::Json value);

        Options m_options;
        bool m_isOn             = false;
        double m_number         = 0;
        int32_t m_selectedIndex = -1;
        hstring m_text;
        hstring m_status;
        bool m_canPress  = true;
        bool m_modified  = false;
        bool m_loading   = false;
        bool m_expanded  = false;
        bool m_available = true;
        Windows::Foundation::Collections::IObservableVector<Windows::Foundation::IInspectable> m_children{nullptr};
        Windows::Foundation::Collections::IObservableVector<Windows::Foundation::IInspectable> m_choices;
        event<Microsoft::UI::Xaml::Data::PropertyChangedEventHandler> m_propertyChanged;
    };

    // See SettingItem.idl.
    struct SettingTemplateSelector : SettingTemplateSelectorT<SettingTemplateSelector>
    {
        SettingTemplateSelector() = default;

        Microsoft::UI::Xaml::DataTemplate Toggle() const { return m_toggle; }
        void Toggle(Microsoft::UI::Xaml::DataTemplate const& value) { m_toggle = value; }
        Microsoft::UI::Xaml::DataTemplate Number() const { return m_number; }
        void Number(Microsoft::UI::Xaml::DataTemplate const& value) { m_number = value; }
        Microsoft::UI::Xaml::DataTemplate Choice() const { return m_choice; }
        void Choice(Microsoft::UI::Xaml::DataTemplate const& value) { m_choice = value; }
        Microsoft::UI::Xaml::DataTemplate Text() const { return m_text; }
        void Text(Microsoft::UI::Xaml::DataTemplate const& value) { m_text = value; }
        Microsoft::UI::Xaml::DataTemplate List() const { return m_list; }
        void List(Microsoft::UI::Xaml::DataTemplate const& value) { m_list = value; }
        Microsoft::UI::Xaml::DataTemplate Percent() const { return m_percent; }
        void Percent(Microsoft::UI::Xaml::DataTemplate const& value) { m_percent = value; }
        Microsoft::UI::Xaml::DataTemplate Duration() const { return m_duration; }
        void Duration(Microsoft::UI::Xaml::DataTemplate const& value) { m_duration = value; }
        Microsoft::UI::Xaml::DataTemplate Tick() const { return m_tick; }
        void Tick(Microsoft::UI::Xaml::DataTemplate const& value) { m_tick = value; }
        Microsoft::UI::Xaml::DataTemplate Group() const { return m_group; }
        void Group(Microsoft::UI::Xaml::DataTemplate const& value) { m_group = value; }
        Microsoft::UI::Xaml::DataTemplate Action() const { return m_action; }
        void Action(Microsoft::UI::Xaml::DataTemplate const& value) { m_action = value; }
        Microsoft::UI::Xaml::DataTemplate Section() const { return m_section; }
        void Section(Microsoft::UI::Xaml::DataTemplate const& value) { m_section = value; }
        Microsoft::UI::Xaml::DataTemplate Page() const { return m_page; }
        void Page(Microsoft::UI::Xaml::DataTemplate const& value) { m_page = value; }

        Microsoft::UI::Xaml::DataTemplate SelectTemplateCore(Windows::Foundation::IInspectable const& item);
        Microsoft::UI::Xaml::DataTemplate SelectTemplateCore(Windows::Foundation::IInspectable const& item,
                                                             Microsoft::UI::Xaml::DependencyObject const& container);

    private:
        Microsoft::UI::Xaml::DataTemplate m_toggle{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_number{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_choice{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_text{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_list{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_percent{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_duration{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_tick{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_group{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_action{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_section{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_page{nullptr};
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct SettingTemplateSelector
        : SettingTemplateSelectorT<SettingTemplateSelector, implementation::SettingTemplateSelector>
    {
    };
}
