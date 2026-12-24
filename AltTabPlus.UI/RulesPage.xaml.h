#pragma once

#include "RuleEntry.g.h"
#include "RulesPage.g.h"

#include <string>

#include "AltTabPlus.Customization/Rules.h"
#include "Loc.h"
#include "RuleDialog.xaml.h"
#include "SettingCard.xaml.h"
#include "SettingsHost.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See RulesPage.idl. Made in C++ by RulesPage, never from XAML.
    struct RuleEntry : RuleEntryT<RuleEntry>
    {
        struct Fields
        {
            int index = 0;
            std::wstring title;
            std::wstring detail;
            bool isOn        = true;
            bool canMoveUp   = false;
            bool canMoveDown = false;
        };

        explicit RuleEntry(Fields fields) : m_fields(std::move(fields)) {}

        int32_t Index() const noexcept { return m_fields.index; }
        hstring Title() const { return hstring(m_fields.title); }
        hstring Detail() const { return hstring(m_fields.detail); }
        bool IsOn() const noexcept { return m_fields.isOn; }
        bool CanMoveUp() const noexcept { return m_fields.canMoveUp; }
        bool CanMoveDown() const noexcept { return m_fields.canMoveDown; }
        hstring ToggleName() const;
        hstring StateText() const;
        hstring EditName() const;
        hstring UpName() const;
        hstring DownName() const;
        hstring DeleteName() const;

    private:
        Fields m_fields;
    };

    // See RulesPage.idl and RulesPage.xaml.
    struct RulesPage : RulesPageT<RulesPage>
    {
        RulesPage() = default;

        void Attach(::AltTabPlus::UI::SettingsHost& host);
        // Reads rules.json again and fills the list.
        void Refresh();

        void OnToggled(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnEdit(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnMoveUp(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnMoveDown(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnDelete(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAdd(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        // Index -1 is a new rule.
        fire_and_forget EditRule(int index);
        void Move(Windows::Foundation::IInspectable const& sender, int by);
        // Writes rules.json; `refresh` rebuilds the list afterwards.
        void Save(const ::AltTabPlus::Customization::RulesDocument& document, bool refresh);

        ::AltTabPlus::UI::SettingsHost* m_host = nullptr;
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct RulesPage : RulesPageT<RulesPage, implementation::RulesPage>
    {
    };
}
