#pragma once

#include "DocumentEditorPage.g.h"
#include "EditorField.g.h"
#include "EditorFieldTemplateSelector.g.h"
#include "EditorSection.g.h"
#include "PartChoice.g.h"

#include <memory>
#include <string>
#include <vector>

#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Customization/DocumentEditor.h"
#include "AltTabPlus.Settings/Json.h"
#include "Loc.h"
#include "SettingCard.xaml.h"
#include "SettingsHost.h"
#include "SettingsUi.h"

namespace winrt::AltTabPlus_UI::implementation
{
    using FieldVector = Windows::Foundation::Collections::IVector<Windows::Foundation::IInspectable>;

    // See DocumentEditorPage.idl. The view models are made in C++ by DocumentEditorPage.
    struct PartChoice : PartChoiceT<PartChoice>
    {
        PartChoice(std::wstring pointer, std::wstring name, std::wstring title, bool checked)
            : m_pointer(std::move(pointer)), m_name(std::move(name)), m_title(std::move(title)), m_checked(checked)
        {
        }

        hstring Pointer() const { return hstring(m_pointer); }
        hstring Name() const { return hstring(m_name); }
        hstring Title() const { return hstring(m_title); }
        bool IsChecked() const noexcept { return m_checked; }

    private:
        std::wstring m_pointer;
        std::wstring m_name;
        std::wstring m_title;
        bool m_checked = false;
    };

    struct EditorField : EditorFieldT<EditorField>
    {
        struct Fields
        {
            std::string pointer;
            std::wstring kind;
            std::wstring title;
            std::wstring note;
            bool canReset = false;
            std::wstring resetName;
            std::vector<std::string> values; // a choice's values in the file
            FieldVector choices{nullptr};    // and as shown
            int selectedIndex = -1;
            double minimum    = 0;
            double maximum    = 1;
            double step       = 1;
            bool whole        = false; // a slider that saves whole numbers
            double value      = 0;
            std::wstring text;
            bool isOn = false;
            Windows::UI::Color color{};
            FieldVector parts{nullptr};
        };
        explicit EditorField(Fields fields) : m_fields(std::move(fields)) {}

        const Fields& Data() const noexcept { return m_fields; }

        hstring Pointer() const;
        hstring Kind() const { return hstring(m_fields.kind); }
        hstring Title() const { return hstring(m_fields.title); }
        hstring Note() const { return hstring(m_fields.note); }
        bool CanReset() const noexcept { return m_fields.canReset; }
        hstring ResetName() const { return hstring(m_fields.resetName); }
        FieldVector Choices() const { return m_fields.choices; }
        int32_t SelectedIndex() const noexcept { return m_fields.selectedIndex; }
        double Minimum() const noexcept { return m_fields.minimum; }
        double Maximum() const noexcept { return m_fields.maximum; }
        double Step() const noexcept { return m_fields.step; }
        double Value() const noexcept { return m_fields.value; }
        hstring Text() const { return hstring(m_fields.text); }
        bool IsOn() const noexcept { return m_fields.isOn; }
        Windows::UI::Color Color() const noexcept { return m_fields.color; }
        FieldVector Parts() const { return m_fields.parts; }

    private:
        Fields m_fields;
    };

    struct EditorSection : EditorSectionT<EditorSection>
    {
        EditorSection(std::wstring title, std::wstring note, FieldVector fields)
            : m_title(std::move(title)), m_note(std::move(note)), m_fields(std::move(fields))
        {
        }

        hstring Title() const { return hstring(m_title); }
        hstring Note() const { return hstring(m_note); }
        bool HasNote() const noexcept { return !m_note.empty(); }
        FieldVector Fields() const { return m_fields; }

    private:
        std::wstring m_title;
        std::wstring m_note;
        FieldVector m_fields;
    };

    struct EditorFieldTemplateSelector : EditorFieldTemplateSelectorT<EditorFieldTemplateSelector>
    {
        EditorFieldTemplateSelector() = default;

        Microsoft::UI::Xaml::DataTemplate Colour() const { return m_colour; }
        void Colour(Microsoft::UI::Xaml::DataTemplate const& value) { m_colour = value; }
        Microsoft::UI::Xaml::DataTemplate Choice() const { return m_choice; }
        void Choice(Microsoft::UI::Xaml::DataTemplate const& value) { m_choice = value; }
        Microsoft::UI::Xaml::DataTemplate Slider() const { return m_slider; }
        void Slider(Microsoft::UI::Xaml::DataTemplate const& value) { m_slider = value; }
        Microsoft::UI::Xaml::DataTemplate Toggle() const { return m_toggle; }
        void Toggle(Microsoft::UI::Xaml::DataTemplate const& value) { m_toggle = value; }
        Microsoft::UI::Xaml::DataTemplate File() const { return m_file; }
        void File(Microsoft::UI::Xaml::DataTemplate const& value) { m_file = value; }
        Microsoft::UI::Xaml::DataTemplate Parts() const { return m_parts; }
        void Parts(Microsoft::UI::Xaml::DataTemplate const& value) { m_parts = value; }
        Microsoft::UI::Xaml::DataTemplate Text() const { return m_text; }
        void Text(Microsoft::UI::Xaml::DataTemplate const& value) { m_text = value; }

        Microsoft::UI::Xaml::DataTemplate SelectTemplateCore(Windows::Foundation::IInspectable const& item);
        Microsoft::UI::Xaml::DataTemplate SelectTemplateCore(Windows::Foundation::IInspectable const& item,
                                                             Microsoft::UI::Xaml::DependencyObject const& container);

    private:
        Microsoft::UI::Xaml::DataTemplate m_colour{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_choice{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_slider{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_toggle{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_file{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_parts{nullptr};
        Microsoft::UI::Xaml::DataTemplate m_text{nullptr};
    };

    // See DocumentEditorPage.idl and DocumentEditorPage.xaml.
    struct DocumentEditorPage : DocumentEditorPageT<DocumentEditorPage>
    {
        DocumentEditorPage() = default;

        // `kind` is Theme (the current theme) or Layout (the current layout).
        // `show` puts a preview of the look where the window wants it, after every change.
        using ShowPreview = std::function<void(Microsoft::UI::Xaml::FrameworkElement)>;
        void Attach(::AltTabPlus::UI::SettingsHost& host, ::AltTabPlus::Customization::CatalogKind kind,
                    ShowPreview show);

        void OnReset(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnColourApply(Windows::Foundation::IInspectable const& sender,
                           Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnColourPick(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnChoiceChanged(Windows::Foundation::IInspectable const& sender,
                             Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnSliderChanged(Windows::Foundation::IInspectable const& sender,
                             Microsoft::UI::Xaml::Controls::Primitives::RangeBaseValueChangedEventArgs const& args);
        void OnToggled(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnPartChanged(Windows::Foundation::IInspectable const& sender,
                           Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnTextChanged(Windows::Foundation::IInspectable const& sender,
                           Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnChooseFile(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnSaveAsPackage(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnArrange(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnUnloaded(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        bool IsTheme() const noexcept { return m_kind == ::AltTabPlus::Customization::CatalogKind::Theme; }
        void Fill();
        void ShowPreviews();
        std::vector<winrt::AltTabPlus_UI::EditorSection> ThemeSections();
        std::vector<winrt::AltTabPlus_UI::EditorSection> LayoutSections();
        // Sets `pointer` if that changes it. `redraw` builds the page again after saving (for
        // changes that alter other rows); otherwise the save waits for a short pause and only
        // the previews follow, so a slider or text box keeps the focus.
        void Change(const std::string& pointer, ::AltTabPlus::Settings::Json value, bool redraw);
        // Saves now. Switches the setting to a new "-custom" copy if one was made.
        void Save(bool redraw);

        ShowPreview m_show;
        std::shared_ptr<::AltTabPlus::UI::GradualList> m_list; // the sections, still being filled
        ::AltTabPlus::UI::SettingsHost* m_host          = nullptr;
        ::AltTabPlus::Customization::CatalogKind m_kind = ::AltTabPlus::Customization::CatalogKind::Theme;
        std::unique_ptr<::AltTabPlus::Customization::DocumentEditor> m_editor;
        Microsoft::UI::Dispatching::DispatcherQueueTimer m_timer{nullptr};
        bool m_pending = false; // a change waiting for the timer
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct EditorFieldTemplateSelector
        : EditorFieldTemplateSelectorT<EditorFieldTemplateSelector, implementation::EditorFieldTemplateSelector>
    {
    };
    struct DocumentEditorPage : DocumentEditorPageT<DocumentEditorPage, implementation::DocumentEditorPage>
    {
    };
}
