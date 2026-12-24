#pragma once

#include "SettingCard.g.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // See SettingCard.idl. The look is in SettingCard.xaml and SettingsResources.xaml; this keeps
    // empty texts collapsed, names the action's controls, raises ResetClick, and turns the card
    // into an expander (or a card inside one) when Items or IsNested are set. UI thread.
    struct SettingCard : SettingCardT<SettingCard>
    {
        SettingCard();

        hstring Header() const;
        void Header(hstring const& value);
        hstring Description() const;
        void Description(hstring const& value);
        hstring Note() const;
        hstring Badge() const;
        void Badge(hstring const& value);
        void Note(hstring const& value);
        Windows::Foundation::IInspectable Action() const;
        void Action(Windows::Foundation::IInspectable const& value);
        bool IsResetVisible() const;
        void IsResetVisible(bool value);
        hstring Glyph() const;
        void Glyph(hstring const& value);
        Windows::Foundation::IInspectable Items() const;
        void Items(Windows::Foundation::IInspectable const& value);
        bool IsExpanded() const;
        void IsExpanded(bool value);
        bool IsNested() const;
        void IsNested(bool value);

        void Flash();
        event_token ResetClick(
            Windows::Foundation::TypedEventHandler<AltTabPlus_UI::SettingCard, Windows::Foundation::IInspectable> const&
                handler);
        void ResetClick(event_token const& token) noexcept;

        // XAML event handler (SettingCard.xaml).
        void OnResetClick(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

        static Microsoft::UI::Xaml::DependencyProperty HeaderProperty();
        static Microsoft::UI::Xaml::DependencyProperty DescriptionProperty();
        static Microsoft::UI::Xaml::DependencyProperty NoteProperty();
        static Microsoft::UI::Xaml::DependencyProperty BadgeProperty();
        static Microsoft::UI::Xaml::DependencyProperty ActionProperty();
        static Microsoft::UI::Xaml::DependencyProperty IsResetVisibleProperty();
        static Microsoft::UI::Xaml::DependencyProperty GlyphProperty();
        static Microsoft::UI::Xaml::DependencyProperty ItemsProperty();
        static Microsoft::UI::Xaml::DependencyProperty IsExpandedProperty();
        static Microsoft::UI::Xaml::DependencyProperty IsNestedProperty();

    private:
        // Registered on first use: the XAML framework isn't running during static initialisation.
        static void EnsureProperties();
        static void OnChanged(Microsoft::UI::Xaml::DependencyObject const& sender,
                              Microsoft::UI::Xaml::DependencyPropertyChangedEventArgs const&);
        void Update();
        // Moves the card into the expander's header (once) and keeps it in step with IsExpanded.
        void BecomeExpander();
        // The "SettingTemplates" selector of the nearest element around the card that has one.
        Microsoft::UI::Xaml::Controls::DataTemplateSelector FindTemplates() const;

        bool m_loaded = false;
        Microsoft::UI::Xaml::Controls::Expander m_expander{nullptr};
        event<Windows::Foundation::TypedEventHandler<AltTabPlus_UI::SettingCard, Windows::Foundation::IInspectable>>
            m_resetClick;
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct SettingCard : SettingCardT<SettingCard, implementation::SettingCard>
    {
    };
}
