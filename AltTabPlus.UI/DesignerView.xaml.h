#pragma once

#include "DesignerView.g.h"
#include "InspectorGroup.g.h"
#include "InspectorItem.g.h"
#include "InspectorTemplateSelector.g.h"
#include "LayerRow.g.h"
#include "PartRow.g.h"
#include "PaletteItem.g.h"

#include <chrono>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "AltTabPlus.Customization/DesignerInspector.h"
#include "AltTabPlus.Customization/DocumentEditor.h"
#include "AltTabPlus.Customization/TemplateDesigner.h"
#include "AltTabPlus.Customization/Theme.h"
#include "AltTabPlus.Engine/SampleData.h"
#include "Loc.h"

namespace AltTabPlus::Engine
{
    class EngineCore;
}

namespace winrt::AltTabPlus_UI::implementation
{
    using ObjectVector = Windows::Foundation::Collections::IVector<Windows::Foundation::IInspectable>;

    // See DesignerView.idl. The view models are made in C++ by DesignerView.
    struct LayerRow : LayerRowT<LayerRow>
    {
        LayerRow(int index, std::wstring glyph, std::wstring title, std::wstring detail, double indent, bool hidden)
            : m_index(index), m_glyph(std::move(glyph)), m_title(std::move(title)), m_detail(std::move(detail)),
              m_indent(indent), m_hidden(hidden)
        {
        }
        int32_t Index() const noexcept { return m_index; }
        hstring Glyph() const { return hstring(m_glyph); }
        hstring Title() const { return hstring(m_title); }
        hstring Detail() const { return hstring(m_detail); }
        Microsoft::UI::Xaml::Thickness Indent() const noexcept { return {m_indent, 0, 0, 0}; }
        bool IsHidden() const noexcept { return m_hidden; }

    private:
        int m_index;
        std::wstring m_glyph, m_title, m_detail;
        double m_indent;
        bool m_hidden;
    };

    struct PartRow : PartRowT<PartRow>
    {
        PartRow(int index, std::wstring glyph, std::wstring title, std::wstring detail, bool shown)
            : m_index(index), m_glyph(std::move(glyph)), m_title(std::move(title)), m_detail(std::move(detail)),
              m_shown(shown)
        {
        }
        int32_t Index() const noexcept { return m_index; }
        hstring Glyph() const { return hstring(m_glyph); }
        hstring Title() const { return hstring(m_title); }
        hstring Detail() const { return hstring(m_detail); }
        bool IsShown() const noexcept { return m_shown; }

    private:
        int m_index;
        std::wstring m_glyph, m_title, m_detail;
        bool m_shown;
    };

    struct PaletteItem : PaletteItemT<PaletteItem>
    {
        PaletteItem(int index, std::wstring glyph, std::wstring title, std::wstring tip)
            : m_index(index), m_glyph(std::move(glyph)), m_title(std::move(title)), m_tip(std::move(tip))
        {
        }
        int32_t Index() const noexcept { return m_index; }
        hstring Glyph() const { return hstring(m_glyph); }
        hstring Title() const { return hstring(m_title); }
        hstring Tip() const { return hstring(m_tip); }

    private:
        int m_index;
        std::wstring m_glyph, m_title, m_tip;
    };

    struct InspectorItem : InspectorItemT<InspectorItem>
    {
        struct Values
        {
            std::string key; // as InspectorProperty::key
            std::wstring editor;
            std::wstring title;
            std::wstring help;
            bool isSet = false;
            std::wstring resetName;
            std::wstring text;
            bool canInsertField = false;
            std::wstring glyphText;
            double number  = std::numeric_limits<double>::quiet_NaN();
            double minimum = -std::numeric_limits<double>::infinity();
            double maximum = std::numeric_limits<double>::infinity();
            double step    = 1;
            ObjectVector choices{nullptr};
            std::vector<std::string> values; // a choice's values in the file, in the order shown
            int selectedIndex = -1;
            bool isOn         = false;
            bool hasAmount    = false;
            double left = 0, top = 0, right = 0, bottom = 0;
            Windows::UI::Color swatch{};
            bool hasSwatch = false;
            std::wstring color;
            std::wstring background;
            ObjectVector tokens{nullptr};
            bool simple     = true;
            bool isCombined = false;
            bool showTest   = false;
            bool hasValue   = false;
            int fieldIndex  = 0;
            ObjectVector fields{nullptr};
        };
        explicit InspectorItem(Values fields) : m_fields(std::move(fields)) {}
        const Values& Data() const noexcept { return m_fields; }

        hstring Key() const;
        hstring Editor() const { return hstring(m_fields.editor); }
        hstring Title() const { return hstring(m_fields.title); }
        hstring Help() const { return hstring(m_fields.help); }
        bool IsSet() const noexcept { return m_fields.isSet; }
        hstring ResetName() const { return hstring(m_fields.resetName); }
        hstring Text() const { return hstring(m_fields.text); }
        bool CanInsertField() const noexcept { return m_fields.canInsertField; }
        hstring GlyphText() const { return hstring(m_fields.glyphText); }
        double Number() const noexcept { return m_fields.number; }
        double Minimum() const noexcept { return m_fields.minimum; }
        double Maximum() const noexcept { return m_fields.maximum; }
        double Step() const noexcept { return m_fields.step; }
        ObjectVector Choices() const { return m_fields.choices; }
        int32_t SelectedIndex() const noexcept { return m_fields.selectedIndex; }
        bool IsOn() const noexcept { return m_fields.isOn; }
        bool HasAmount() const noexcept { return m_fields.hasAmount; }
        double Left() const noexcept { return m_fields.left; }
        double Top() const noexcept { return m_fields.top; }
        double Right() const noexcept { return m_fields.right; }
        double Bottom() const noexcept { return m_fields.bottom; }
        Windows::UI::Color Swatch() const noexcept { return m_fields.swatch; }
        bool HasSwatch() const noexcept { return m_fields.hasSwatch; }
        hstring Color() const { return hstring(m_fields.color); }
        hstring Background() const { return hstring(m_fields.background); }
        ObjectVector Tokens() const { return m_fields.tokens; }
        bool Simple() const noexcept { return m_fields.simple; }
        bool IsCombined() const noexcept { return m_fields.isCombined; }
        bool ShowTest() const noexcept { return m_fields.showTest; }
        bool HasValue() const noexcept { return m_fields.hasValue; }
        int32_t FieldIndex() const noexcept { return m_fields.fieldIndex; }
        ObjectVector Fields() const { return m_fields.fields; }

    private:
        Values m_fields;
    };

    struct InspectorGroup : InspectorGroupT<InspectorGroup>
    {
        InspectorGroup(std::wstring title, bool expanded, ObjectVector items, int group)
            : m_title(std::move(title)), m_expanded(expanded), m_items(std::move(items)), m_group(group)
        {
        }
        hstring Title() const { return hstring(m_title); }
        bool IsExpanded() const noexcept { return m_expanded; }
        ObjectVector Items() const { return m_items; }
        int Group() const noexcept { return m_group; } // Customization::PropertyGroup

    private:
        std::wstring m_title;
        bool m_expanded;
        ObjectVector m_items;
        int m_group;
    };

    struct InspectorTemplateSelector : InspectorTemplateSelectorT<InspectorTemplateSelector>
    {
        InspectorTemplateSelector() = default;

#define ATP_TEMPLATE_PROPERTY(Name, member)                                                                            \
    Microsoft::UI::Xaml::DataTemplate Name() const                                                                     \
    {                                                                                                                  \
        return member;                                                                                                 \
    }                                                                                                                  \
    void Name(Microsoft::UI::Xaml::DataTemplate const& value)                                                          \
    {                                                                                                                  \
        member = value;                                                                                                \
    }
        ATP_TEMPLATE_PROPERTY(Text, m_text)
        ATP_TEMPLATE_PROPERTY(Number, m_number)
        ATP_TEMPLATE_PROPERTY(Choice, m_choice)
        ATP_TEMPLATE_PROPERTY(Toggle, m_toggle)
        ATP_TEMPLATE_PROPERTY(Size, m_size)
        ATP_TEMPLATE_PROPERTY(Edges, m_edges)
        ATP_TEMPLATE_PROPERTY(Colour, m_colour)
        ATP_TEMPLATE_PROPERTY(Glyph, m_glyph)
        ATP_TEMPLATE_PROPERTY(File, m_file)
        ATP_TEMPLATE_PROPERTY(Style, m_style)
        ATP_TEMPLATE_PROPERTY(Condition, m_condition)
#undef ATP_TEMPLATE_PROPERTY

        Microsoft::UI::Xaml::DataTemplate SelectTemplateCore(Windows::Foundation::IInspectable const& item);
        Microsoft::UI::Xaml::DataTemplate SelectTemplateCore(Windows::Foundation::IInspectable const& item,
                                                             Microsoft::UI::Xaml::DependencyObject const& container);

    private:
        Microsoft::UI::Xaml::DataTemplate m_text{nullptr}, m_number{nullptr}, m_choice{nullptr}, m_toggle{nullptr},
            m_size{nullptr}, m_edges{nullptr}, m_colour{nullptr}, m_glyph{nullptr}, m_file{nullptr}, m_style{nullptr},
            m_condition{nullptr};
    };

    struct DesignerController; // the designer's state and drawing (DesignerView.xaml.cpp)

    // See DesignerView.idl and DesignerView.xaml.
    struct DesignerView : DesignerViewT<DesignerView>
    {
        using Path   = ::AltTabPlus::Customization::TemplateDesigner::Path;
        using DropAt = ::AltTabPlus::Customization::TemplateDesigner::DropAt;

        DesignerView() = default;

        // Loads `layoutName` and fills the view. `onSaved` gets the name it was saved as (a built-in
        // saves "<name>-custom"); `onTitle` the window title ("Design “grid” •" while unsaved).
        // `hwnd` is the window, for file pickers.
        void Open(::AltTabPlus::Engine::EngineCore* engine, std::string layoutName,
                  std::function<void(const std::string&)> onSaved, std::function<void(const std::wstring&)> onTitle,
                  HWND hwnd);
        void ShowPanel();
        bool Modified() const;
        // Asks to save unsaved changes; true when the window may close.
        Windows::Foundation::IAsyncOperation<bool> ConfirmCloseAsync();

        // ---- XAML handlers
        void OnUndo(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnRedo(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnDuplicate(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnDelete(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAlign(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnDistribute(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnImport(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnExport(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnSaveComponent(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnSaveAsPackage(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnResetElement(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnResetAll(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnTryIt(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnSave(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

        void OnLeftTab(Microsoft::UI::Xaml::Controls::SelectorBar const&,
                       Microsoft::UI::Xaml::Controls::SelectorBarSelectionChangedEventArgs const&);
        void OnMoveUp(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnMoveDown(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnMoveOut(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnMoveIn(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnPartToggled(Windows::Foundation::IInspectable const& sender,
                           Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnPartSelected(Windows::Foundation::IInspectable const&,
                            Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnLayerSelected(Windows::Foundation::IInspectable const&,
                             Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnLayerKeyDown(Windows::Foundation::IInspectable const&,
                            Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args);
        void OnLayerDragStarting(Windows::Foundation::IInspectable const&,
                                 Microsoft::UI::Xaml::Controls::DragItemsStartingEventArgs const& args);
        void OnPaletteDragStarting(Windows::Foundation::IInspectable const&,
                                   Microsoft::UI::Xaml::Controls::DragItemsStartingEventArgs const& args);
        void OnDragCompleted(Windows::Foundation::IInspectable const&,
                             Microsoft::UI::Xaml::Controls::DragItemsCompletedEventArgs const&);
        void OnLayerDragOver(Windows::Foundation::IInspectable const& sender,
                             Microsoft::UI::Xaml::DragEventArgs const& args);
        void OnLayerDrop(Windows::Foundation::IInspectable const& sender,
                         Microsoft::UI::Xaml::DragEventArgs const& args);
        void OnPaletteClick(Windows::Foundation::IInspectable const&,
                            Microsoft::UI::Xaml::Controls::ItemClickEventArgs const& args);

        void OnModeChanged(Microsoft::UI::Xaml::Controls::SelectorBar const&,
                           Microsoft::UI::Xaml::Controls::SelectorBarSelectionChangedEventArgs const&);
        void OnCrumbClicked(Microsoft::UI::Xaml::Controls::BreadcrumbBar const&,
                            Microsoft::UI::Xaml::Controls::BreadcrumbBarItemClickedEventArgs const& args);
        void OnSampleChanged(Windows::Foundation::IInspectable const&,
                             Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnStateChanged(Windows::Foundation::IInspectable const&,
                            Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnThemeModeChanged(Windows::Foundation::IInspectable const&,
                                Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnScaleChanged(Windows::Foundation::IInspectable const&,
                            Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnOutlinesToggled(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

        void OnCanvasAreaSizeChanged(Windows::Foundation::IInspectable const&,
                                     Microsoft::UI::Xaml::SizeChangedEventArgs const&);
        void OnCanvasPointerPressed(Windows::Foundation::IInspectable const&,
                                    Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args);
        void OnCanvasPointerMoved(Windows::Foundation::IInspectable const&,
                                  Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args);
        void OnCanvasPointerReleased(Windows::Foundation::IInspectable const&,
                                     Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const& args);
        void OnCanvasPointerExited(Windows::Foundation::IInspectable const&,
                                   Microsoft::UI::Xaml::Input::PointerRoutedEventArgs const&);
        void OnCanvasRightTapped(Windows::Foundation::IInspectable const&,
                                 Microsoft::UI::Xaml::Input::RightTappedRoutedEventArgs const& args);
        void OnCanvasKeyDown(Windows::Foundation::IInspectable const&,
                             Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args);
        void OnCanvasDragOver(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::DragEventArgs const& args);
        void OnCanvasDrop(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::DragEventArgs const& args);
        void OnZoomIn(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnZoomOut(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnZoomFit(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

        void OnGroupExpanding(Microsoft::UI::Xaml::Controls::Expander const& sender,
                              Microsoft::UI::Xaml::Controls::ExpanderExpandingEventArgs const&);
        void OnGroupCollapsed(Microsoft::UI::Xaml::Controls::Expander const& sender,
                              Microsoft::UI::Xaml::Controls::ExpanderCollapsedEventArgs const&);
        void OnPropertyDefault(Windows::Foundation::IInspectable const& sender,
                               Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnTextKeyDown(Windows::Foundation::IInspectable const& sender,
                           Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args);
        void OnTextCommit(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnFieldMenuOpening(Windows::Foundation::IInspectable const& sender,
                                Windows::Foundation::IInspectable const&);
        void OnNumberChanged(Microsoft::UI::Xaml::Controls::NumberBox const& sender,
                             Microsoft::UI::Xaml::Controls::NumberBoxValueChangedEventArgs const& args);
        void OnChoiceChanged(Windows::Foundation::IInspectable const& sender,
                             Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnToggled(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnSizeKindChanged(Windows::Foundation::IInspectable const& sender,
                               Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnSizeAmountChanged(Microsoft::UI::Xaml::Controls::NumberBox const& sender,
                                 Microsoft::UI::Xaml::Controls::NumberBoxValueChangedEventArgs const& args);
        void OnEdgeChanged(Microsoft::UI::Xaml::Controls::NumberBox const& sender,
                           Microsoft::UI::Xaml::Controls::NumberBoxValueChangedEventArgs const& args);
        void OnColourChosen(Windows::Foundation::IInspectable const& sender,
                            Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnColourTyped(Microsoft::UI::Xaml::Controls::ComboBox const& sender,
                           Microsoft::UI::Xaml::Controls::ComboBoxTextSubmittedEventArgs const& args);
        void OnColourPicked(Windows::Foundation::IInspectable const& sender,
                            Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnChooseFile(Windows::Foundation::IInspectable const& sender, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnStyleChosen(Windows::Foundation::IInspectable const& sender,
                           Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnStyleTyped(Microsoft::UI::Xaml::Controls::ComboBox const& sender,
                          Microsoft::UI::Xaml::Controls::ComboBoxTextSubmittedEventArgs const& args);
        void OnStyleOpacity(Microsoft::UI::Xaml::Controls::NumberBox const& sender,
                            Microsoft::UI::Xaml::Controls::NumberBoxValueChangedEventArgs const& args);
        void OnConditionChanged(Windows::Foundation::IInspectable const& sender,
                                Microsoft::UI::Xaml::Controls::SelectionChangedEventArgs const&);
        void OnConditionValue(Windows::Foundation::IInspectable const& sender,
                              Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnAccessibleNameCommit(Windows::Foundation::IInspectable const&,
                                    Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnApplyJson(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);

    private:
        friend struct DesignerController;
        std::shared_ptr<DesignerController> m_controller;
        DesignerController& Ctl() { return *m_controller; }
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct InspectorTemplateSelector
        : InspectorTemplateSelectorT<InspectorTemplateSelector, implementation::InspectorTemplateSelector>
    {
    };
    struct DesignerView : DesignerViewT<DesignerView, implementation::DesignerView>
    {
    };
}
