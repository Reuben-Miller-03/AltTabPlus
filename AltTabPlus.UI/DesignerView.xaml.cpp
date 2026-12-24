#include "pch.h"

#include "DesignerView.xaml.h"
#if __has_include("DesignerView.g.cpp")
#include "DesignerView.g.cpp"
#endif
#if __has_include("InspectorGroup.g.cpp")
#include "InspectorGroup.g.cpp"
#endif
#if __has_include("InspectorItem.g.cpp")
#include "InspectorItem.g.cpp"
#endif
#if __has_include("InspectorTemplateSelector.g.cpp")
#include "InspectorTemplateSelector.g.cpp"
#endif
#if __has_include("LayerRow.g.cpp")
#include "LayerRow.g.cpp"
#endif
#if __has_include("PartRow.g.cpp")
#include "PartRow.g.cpp"
#endif
#if __has_include("PaletteItem.g.cpp")
#include "PaletteItem.g.cpp"
#endif

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <map>

#include <winrt/Windows.ApplicationModel.DataTransfer.h>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Customization/Library.h"
#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Engine/Appearance.h"
#include "AltTabPlus.Engine/EngineCore.h"
#include "AltTabPlus.Engine/OverlayModel.h"
#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Search/FuzzyMatch.h"
#include "AltTabPlus.Settings/Json.h"
#include "FileDialogs.h"
#include "PackageDialogs.h"
#include "SettingsUi.h"
#include "SwitcherPreview.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::ToUtf8;
using ::AltTabPlus::Common::Tr;
using ::AltTabPlus::Common::Localization::Format;
using Windows::Foundation::IInspectable;
using Windows::Foundation::Point;
namespace XInput   = Microsoft::UI::Xaml::Input;
namespace Transfer = winrt::Windows::ApplicationModel::DataTransfer;
namespace C        = ::AltTabPlus::Customization;
namespace Engine   = ::AltTabPlus::Engine;
namespace UiLib    = ::AltTabPlus::UI;
namespace Tok      = C::ColorTokens;
using Json         = ::AltTabPlus::Settings::Json;

namespace winrt::AltTabPlus_UI::implementation
{
    namespace
    {
        using Path = DesignerView::Path;

        ObjectVector NewList()
        {
            return single_threaded_observable_vector<IInspectable>();
        }

        Media::SolidColorBrush Brush(const C::Color& color)
        {
            return Media::SolidColorBrush(Windows::UI::Color{color.a, color.r, color.g, color.b});
        }

        Media::Brush AppBrush(const wchar_t* key)
        {
            return Application::Current().Resources().Lookup(box_value(key)).as<Media::Brush>();
        }

        std::wstring TypeLabel(C::ElementType type)
        {
            switch (type)
            {
            case C::ElementType::Text:      return Tr("designer.type.text", L"Text");
            case C::ElementType::Icon:      return Tr("designer.type.icon", L"Icon");
            case C::ElementType::Thumbnail: return Tr("designer.type.thumbnail", L"Preview");
            case C::ElementType::Badges:    return Tr("designer.type.badges", L"Badges");
            case C::ElementType::Hint:      return Tr("designer.type.hint", L"Hint key");
            case C::ElementType::Shape:     return Tr("designer.type.shape", L"Shape");
            case C::ElementType::Stack:     return Tr("designer.type.stack", L"Stack");
            case C::ElementType::Button:    return Tr("designer.type.button", L"Button");
            case C::ElementType::Image:     return Tr("designer.type.image", L"Picture");
            case C::ElementType::Content:   return Tr("designer.type.content", L"Cards");
            case C::ElementType::Search:    return Tr("designer.type.search", L"Search box");
            case C::ElementType::Status:    return Tr("designer.type.status", L"Status chip");
            case C::ElementType::NoResults: return Tr("designer.type.noResults", L"No results");
            }
            return {};
        }

        // What each type is for, under its name in the Properties pane and in the Add pane's tips.
        std::wstring TypeNote(C::ElementType type)
        {
            switch (type)
            {
            case C::ElementType::Text:
                return Tr("designer.note.text", L"Text made from the window's fields, like its title.");
            case C::ElementType::Icon: return Tr("designer.note.icon", L"The app's icon.");
            case C::ElementType::Thumbnail:
                return Tr("designer.note.thumbnail", L"The live preview of the window (its icon when there's none).");
            case C::ElementType::Badges:
                return Tr("designer.note.badges", L"Small marks for pinned, minimised, admin and other windows.");
            case C::ElementType::Hint:
                return Tr("designer.note.hint", L"The key that picks this card when hint keys are on.");
            case C::ElementType::Shape:
                return Tr("designer.note.shape", L"A filled box: a background, a line or a frame for other elements.");
            case C::ElementType::Stack:
                return Tr("designer.note.stack", L"Holds other elements in a row, a column or on top of each other.");
            case C::ElementType::Button:
                return Tr("designer.note.button", L"Runs a command on the window when clicked, like closing it.");
            case C::ElementType::Image: return Tr("designer.note.image", L"A picture file, such as a logo.");
            case C::ElementType::Content:
                return Tr("designer.note.content", L"Where the cards go. There is always exactly one.");
            case C::ElementType::Search:
                return Tr("designer.note.search", L"The search box, when the layout shows one.");
            case C::ElementType::Status:
                return Tr("designer.note.status", L"The chip that says what's being listed (\"This monitor only\").");
            case C::ElementType::NoResults:
                return Tr("designer.note.noResults", L"The message shown when nothing matches the search.");
            }
            return {};
        }

        wchar_t TypeGlyph(C::ElementType type)
        {
            switch (type)
            {
            case C::ElementType::Text:      return L'';
            case C::ElementType::Icon:      return L'';
            case C::ElementType::Thumbnail: return L'';
            case C::ElementType::Badges:    return L'';
            case C::ElementType::Hint:      return L'';
            case C::ElementType::Shape:     return L'';
            case C::ElementType::Stack:     return L'';
            case C::ElementType::Button:    return L'';
            case C::ElementType::Image:     return L'';
            case C::ElementType::Content:   return L'';
            case C::ElementType::Search:    return L'';
            case C::ElementType::Status:    return L'';
            case C::ElementType::NoResults: return L'';
            }
            return L'';
        }

        // What a person calls a part of the card on the Quick tab: "Window title", "Close button".
        std::wstring PartName(const C::TemplateElement& e)
        {
            if (e.type == C::ElementType::Text)
            {
                const auto fields = C::FieldsIn(e.text);
                if (fields.size() == 1 && e.text == "{" + fields.front() + "}")
                {
                    const auto& field = fields.front();
                    if (field == "title")
                        return Tr("designer.part.title", L"Window title");
                    if (field == "appName")
                        return Tr("designer.part.appName", L"App name");
                    if (field == "desktop.name")
                        return Tr("designer.part.desktop", L"Desktop name");
                    if (field == "monitor.name")
                        return Tr("designer.part.monitor", L"Monitor name");
                }
                return Tr("designer.type.text", L"Text");
            }
            if (e.type == C::ElementType::Button)
            {
                if (e.command == "window.close")
                    return Tr("designer.part.close", L"Close button");
                if (e.command == "window.minimize")
                    return Tr("designer.part.minimize", L"Minimise button");
                if (e.command == "window.maximize")
                    return Tr("designer.part.maximize", L"Maximise button");
            }
            return TypeLabel(e.type);
        }

        std::wstring PartDetail(const C::TemplateElement& e)
        {
            if (e.type == C::ElementType::Text && !e.text.empty())
                return ToUtf16(e.text);
            return ToUtf16(e.id);
        }

        bool HoldsChildren(C::ElementType type)
        {
            return type == C::ElementType::Stack || type == C::ElementType::Shape || type == C::ElementType::Thumbnail;
        }

        std::wstring ElementName(const C::TemplateElement& e)
        {
            std::wstring name = TypeLabel(e.type);
            if (!e.id.empty())
                name += L" · " + ToUtf16(e.id);
            return name;
        }

        C::ElementStyle Merge(C::ElementStyle base, const C::ElementStyle& over)
        {
            if (!over.color.empty())
                base.color = over.color;
            if (!over.background.empty())
                base.background = over.background;
            if (over.opacity)
                base.opacity = over.opacity;
            if (over.cornerRadius)
                base.cornerRadius = over.cornerRadius;
            return base;
        }

        std::string HexColor(const Windows::UI::Color& color)
        {
            char text[16];
            if (color.A == 255)
                snprintf(text, sizeof(text), "#%02X%02X%02X", color.R, color.G, color.B);
            else
                snprintf(text, sizeof(text), "#%02X%02X%02X%02X", color.R, color.G, color.B, color.A);
            return text;
        }

        // High contrast black, for previewing a template in high contrast.
        C::SystemColors HighContrastSystem()
        {
            C::SystemColors system;
            system.highContrast       = true;
            system.highContrastColors = {
                {"window", {0, 0, 0, 255}},         {"windowText", {255, 255, 255, 255}},
                {"highlight", {26, 235, 255, 255}}, {"highlightText", {0, 0, 0, 255}},
                {"buttonFace", {0, 0, 0, 255}},     {"buttonText", {255, 255, 255, 255}},
                {"grayText", {63, 242, 63, 255}},   {"hotlight", {255, 255, 0, 255}},
            };
            return system;
        }

        // ---- Property names and help --------------------------------------------------------

        std::wstring PropertyTitle(const std::string& key)
        {
            static const std::map<std::string, std::pair<const char*, const wchar_t*>> titles = {
                {"text", {"designer.prop.text", L"Text"}},
                {"fallback", {"designer.prop.fallback", L"When the fields are empty, show"}},
                {"role", {"designer.prop.role", L"Text style"}},
                {"lines", {"designer.prop.lines", L"Lines"}},
                {"trim", {"designer.prop.trim", L"Shorten in the middle (for paths)"}},
                {"command", {"designer.prop.command", L"Command"}},
                {"glyph", {"designer.prop.glyph", L"Icon (Segoe Fluent Icons code)"}},
                {"tooltip", {"designer.prop.tooltip", L"Tooltip"}},
                {"size", {"designer.prop.size", L"Size (DIPs, 0 for the usual)"}},
                {"source", {"designer.prop.source", L"Picture"}},
                {"width", {"designer.prop.width", L"Width"}},
                {"height", {"designer.prop.height", L"Height"}},
                {"anchor", {"designer.prop.anchor", L"Position in its parent"}},
                {"align", {"designer.prop.align", L"Alignment in its row or column"}},
                {"margin", {"designer.prop.margin", L"Space around it"}},
                {"direction", {"designer.prop.direction", L"Arrange what's inside"}},
                {"spacing", {"designer.prop.spacing", L"Space between what's inside"}},
                {"padding", {"designer.prop.padding", L"Space inside its edges"}},
                {"style.color", {"designer.prop.color", L"Text colour"}},
                {"style.background", {"designer.prop.background", L"Background"}},
                {"style.opacity", {"designer.prop.opacity", L"Opacity (0 to 1)"}},
                {"style.cornerRadius", {"designer.prop.cornerRadius", L"Corner radius"}},
                {"states.hover", {"designer.prop.hover", L"When the pointer is over the card"}},
                {"states.selected", {"designer.prop.selected", L"When the card is selected"}},
                {"states.pressed", {"designer.prop.pressed", L"When the card is pressed"}},
                {"states.focused", {"designer.prop.focused", L"When the card has keyboard focus"}},
                {"visible", {"designer.prop.visible", L"Show it"}},
                {"id", {"designer.prop.id", L"Name (id)"}},
            };
            const auto found = titles.find(key);
            return found == titles.end() ? ToUtf16(key) : Tr(found->second.first, found->second.second);
        }

        std::wstring PropertyHelp(const std::string& key)
        {
            static const std::map<std::string, std::pair<const char*, const wchar_t*>> help = {
                {"text", {"designer.help.text", L"Fields in braces are filled in, e.g. {title} — {appName}."}},
                {"role", {"designer.help.role", L"Which of the theme's text styles it uses."}},
                {"width", {"designer.help.size", L"Automatic fits the content; fill shares out the space left."}},
                {"height", {"designer.help.size", L"Automatic fits the content; fill shares out the space left."}},
                {"anchor",
                 {"designer.help.anchor",
                  L"Its parent places elements on top of each other; this picks the corner or edge."}},
                {"command", {"designer.help.command", L"A command id such as window.close or window.minimize."}},
                {"glyph", {"designer.help.glyph", L"A code point from Segoe Fluent Icons, such as E8BB (close)."}},
                {"style.color",
                 {"designer.help.colour", L"A theme colour follows light, dark and high contrast; #RRGGBB is fixed."}},
                {"style.background",
                 {"designer.help.colour", L"A theme colour follows light, dark and high contrast; #RRGGBB is fixed."}},
                {"states.hover", {"designer.help.state", L"Empty boxes keep the normal look."}},
                {"states.selected", {"designer.help.state", L"Empty boxes keep the normal look."}},
                {"states.pressed", {"designer.help.state", L"Empty boxes keep the normal look."}},
                {"states.focused", {"designer.help.state", L"Empty boxes keep the normal look."}},
                {"visible",
                 {"designer.help.visible", L"Always, or only when a field passes a test (e.g. state is minimized)."}},
                {"id", {"designer.help.id", L"Unique in the template. Rules, tests and components find it by this."}},
            };
            const auto found = help.find(key);
            return found == help.end() ? std::wstring() : Tr(found->second.first, found->second.second);
        }

        // A choice's value as shown.
        std::wstring ChoiceLabel(const std::string& key, const std::string& value)
        {
            if (key == "role")
            {
                if (value == "title")
                    return Tr("designer.role.title", L"Title");
                if (value == "appName")
                    return Tr("designer.role.appName", L"Secondary (app name)");
                if (value == "search")
                    return Tr("designer.role.search", L"Search");
                return Tr("designer.role.hint", L"Hint key");
            }
            if (key == "align")
            {
                if (value == "start")
                    return Tr("designer.align.start", L"Start (left or top)");
                if (value == "center")
                    return Tr("designer.align.center", L"Centre");
                if (value == "end")
                    return Tr("designer.align.end", L"End (right or bottom)");
                return Tr("designer.align.stretch", L"Stretch to fill");
            }
            if (key == "direction")
            {
                if (value == "horizontal")
                    return Tr("designer.direction.horizontal", L"In a row");
                if (value == "vertical")
                    return Tr("designer.direction.vertical", L"In a column");
                return Tr("designer.direction.layers", L"On top of each other");
            }
            return UiLib::PrettyName(value); // anchors: "topLeft" → "Top left"
        }

        const std::vector<std::pair<const char*, std::wstring>>& ConditionTests()
        {
            static const std::vector<std::pair<const char*, std::wstring>> tests = {
                {"is", Tr("designer.test.is", L"is")},
                {"isNot", Tr("designer.test.isNot", L"is not")},
                {"notEmpty", Tr("designer.test.notEmpty", L"has a value")},
                {"empty", Tr("designer.test.empty", L"is empty")},
                {"greater", Tr("designer.test.greater", L"is more than")},
                {"less", Tr("designer.test.less", L"is less than")},
            };
            return tests;
        }

        template <typename T> T ItemOf(IInspectable const& sender)
        {
            return sender.as<FrameworkElement>().DataContext().try_as<T>();
        }

        const InspectorItem* InspectorOf(IInspectable const& sender)
        {
            const auto item = ItemOf<AltTabPlus_UI::InspectorItem>(sender);
            return item ? get_self<InspectorItem>(item) : nullptr;
        }
    }

    hstring InspectorItem::Key() const
    {
        return hstring(ToUtf16(m_fields.key));
    }

    DataTemplate InspectorTemplateSelector::SelectTemplateCore(IInspectable const& item)
    {
        const auto inspector = item.try_as<AltTabPlus_UI::InspectorItem>();
        if (!inspector)
            return nullptr;
        const std::wstring_view editor = inspector.Editor();
        if (editor == L"number")
            return m_number;
        if (editor == L"choice")
            return m_choice;
        if (editor == L"toggle")
            return m_toggle;
        if (editor == L"size")
            return m_size;
        if (editor == L"edges")
            return m_edges;
        if (editor == L"colour")
            return m_colour;
        if (editor == L"glyph")
            return m_glyph;
        if (editor == L"file")
            return m_file;
        if (editor == L"style")
            return m_style;
        if (editor == L"condition")
            return m_condition;
        return m_text;
    }

    DataTemplate InspectorTemplateSelector::SelectTemplateCore(IInspectable const& item, DependencyObject const&)
    {
        return SelectTemplateCore(item);
    }

    // ========================================================================================
    // The controller: the template being designed, what's shown, and the canvas.
    // ========================================================================================

    struct DesignerController
    {
        using DropAt = DesignerView::DropAt;
        DesignerView& view;
        explicit DesignerController(DesignerView& owner) : view(owner) {}

        Engine::EngineCore* engine = nullptr;
        std::string layoutName;
        std::function<void(const std::string&)> onSaved;
        std::function<void(const std::wstring&)> onTitle;
        HWND hwnd = nullptr;

        std::unique_ptr<C::DocumentEditor> document;
        C::LayoutDefinition layout;
        C::ThemeDocument themeDocument;
        std::unique_ptr<C::TemplateDesigner> card;
        std::unique_ptr<C::TemplateDesigner> panel;
        bool hadCardTemplate  = false;
        bool hadPanelTemplate = false;

        // What's shown.
        bool panelMode           = false;
        Path selection           = {};
        Engine::SampleSet sample = Engine::SampleSet::Typical;
        std::vector<Engine::SwitcherEntry> yourWindows; // "Your windows" (empty: `sample`)
        std::chrono::steady_clock::time_point yourWindowsAt;
        // 0 normal, 1 selected (keyboard: also focused), 2 hover, 3 pressed, 4 search, 5 selected with the mouse
        int cardState = 0;
        bool Selected() const { return cardState == 1 || cardState == 5; }
        int themeMode = 0; // 0 light, 1 dark, 2 high contrast
        double scale  = 1.0;
        C::ResolvedTheme theme;
        bool building = false;
        std::map<int, bool> groupOpen; // the Properties pane's groups, as last left

        // Zoom: fitted to the canvas area unless zoomed by hand.
        bool fit        = true;
        double userZoom = 1.0;
        double zoom     = 1.0; // what's drawn: canvas pixels per DIP

        // The canvas: what's drawn and where (DIPs), parents first.
        std::vector<C::CanvasItem> items;
        std::vector<C::PlacedElement> lastPlaced; // for Distribute
        std::vector<UIElement> overlay;           // outlines, tags and handles over the drawing
        std::optional<std::size_t> hover;         // item under the pointer
        bool showOutlines = false;

        struct Drag
        {
            bool pressed = false; // the button is down on the canvas
            bool moved   = false;
            enum class Kind
            {
                Move,
                ResizeRight,
                ResizeBottom,
                ResizeCorner,
            } kind                  = Kind::Move;
            bool startedOnSelection = false; // a click without moving goes to what's underneath
            Point start{};                   // DIPs
            C::Rect rect;
            double dx = 0, dy = 0;
            std::vector<C::SnapGuide> guides;
        } drag;

        // What's being dragged from the Add pane (a new element) or the Layers list (a path).
        struct Dragged
        {
            std::optional<C::TemplateElement> element;
            std::optional<Path> path;
        } dragged;
        std::vector<C::TemplateElement> paletteElements; // by PaletteItem::Index
        std::vector<Path> layerPaths;                    // by LayerRow::Index
        std::vector<Path> partPaths;                     // by PartRow::Index

        C::TemplateDesigner& Active() { return panelMode ? *panel : *card; }
        const C::TemplateElement* Selection() { return Active().At(selection); }
        const C::TemplateElement* ParentOf(const Path& path)
        {
            return path.empty() ? nullptr : Active().At(Path(path.begin(), path.end() - 1));
        }

        // ---- Loading and saving --------------------------------------------------------------

        void Load()
        {
            const C::Catalog catalog(Engine::AppDataFolder());
            document = std::make_unique<C::DocumentEditor>(catalog, C::CatalogKind::Layout, layoutName);
            // The layout as the app reads it, with its components inlined.
            const auto loaded = catalog.LoadLayout(layoutName);
            themeDocument     = catalog.LoadTheme(Engine::LoadAppConfig().engine.themeName);
            ApplyThemeMode();
            hadCardTemplate   = loaded.cardTemplate != nullptr;
            hadPanelTemplate  = loaded.panelTemplate != nullptr;
            const auto v1Card = C::TemplateFromV1(loaded, theme.typography);
            card = std::make_unique<C::TemplateDesigner>(loaded.cardTemplate ? *loaded.cardTemplate : v1Card, v1Card);
            const auto v1Panel = C::PanelFromV1(loaded);
            panel =
                std::make_unique<C::TemplateDesigner>(loaded.panelTemplate ? *loaded.panelTemplate : v1Panel, v1Panel);
            layout = loaded;
        }

        void ApplyThemeMode()
        {
            theme = themeMode == 2 ? C::ResolveTheme(themeDocument, true, HighContrastSystem())
                                   : C::ResolveTheme(themeDocument, themeMode == 1, C::QuerySystemColors());
        }

        // The layout with the templates as they are now.
        C::LayoutDefinition Current() const
        {
            auto current          = layout;
            current.cardTemplate  = std::make_shared<const C::CardTemplate>(card->Template());
            current.panelTemplate = std::make_shared<const C::CardTemplate>(panel->Template());
            return current;
        }

        bool Modified() const { return card && panel && (card->Modified() || panel->Modified()); }

        bool Save()
        {
            std::optional<std::string> problem = document->Set("/version", 2);
            // Templates are written once they exist or were changed, so an untouched v1 layout
            // stays v1 in every other respect.
            if (!problem && (hadCardTemplate || card->Modified()))
                problem = document->Set("/card/template", card->Document());
            if (!problem && (hadPanelTemplate || panel->Modified()))
                problem = document->Set("/panel/template", panel->Document());
            std::string error;
            std::optional<std::string> saved;
            if (!problem)
                saved = document->Save(&error);
            if (problem || !saved)
            {
                ShowMessage(InfoBarSeverity::Error, Tr("designer.notSaved", L"The layout couldn't be saved"),
                            ToUtf16(problem ? *problem : error));
                return false;
            }
            hadCardTemplate  = hadCardTemplate || card->Modified();
            hadPanelTemplate = hadPanelTemplate || panel->Modified();
            card->MarkSaved();
            panel->MarkSaved();
            layoutName = *saved;
            ShowMessage(InfoBarSeverity::Success, Tr("designer.saved", L"Saved"),
                        Format(Tr("designer.savedAs", L"Saved as the layout “{0}”."), {ToUtf16(*saved)}));
            if (onSaved)
                onSaved(*saved);
            UpdateTitle();
            return true;
        }

        void UpdateTitle()
        {
            if (onTitle)
                onTitle(
                    Format(Tr("designer.title", L"Design “{0}”{1}"), {ToUtf16(layoutName), Modified() ? L" •" : L""}));
        }

        void ShowMessage(InfoBarSeverity severity, const std::wstring& title, const std::wstring& text)
        {
            auto message = view.Message();
            message.Severity(severity);
            message.Title(title);
            message.Message(text);
            message.IsOpen(true);
        }

        // ---- Edits ----------------------------------------------------------------------------

        // After an edit. `keepInspector`: the edit came from a box in the Properties pane that
        // doesn't change which boxes there are, so the pane stays as it is (keeping the focus).
        void Edited(const std::optional<std::string>& refused, bool keepInspector = false)
        {
            if (refused)
            {
                ShowMessage(InfoBarSeverity::Warning, Tr("designer.cantDoThat", L"That can't be done"),
                            ToUtf16(*refused));
                if (keepInspector)
                    FillInspector(); // put the box back to what the file has
                return;
            }
            view.Message().IsOpen(false);
            if (!Active().At(selection))
                selection = {};
            Refresh(keepInspector);
        }

        void Refresh(bool keepInspector = false)
        {
            building = true;
            DrawCanvas();
            FillLayers();
            FillParts();
            FillCrumbs();
            if (keepInspector)
                FillJson();
            else
                FillInspector();
            UpdateCost();
            view.SwitcherHost().Child(UiLib::SwitcherPreview(Current(), theme, 760));
            view.UndoButton().IsEnabled(Active().CanUndo());
            view.RedoButton().IsEnabled(Active().CanRedo());
            const bool element = !selection.empty();
            view.DuplicateButton().IsEnabled(element);
            view.DeleteButton().IsEnabled(element);
            UpdateTitle();
            building = false;
        }

        // Where a palette item goes: into the selected container, or after the selection.
        void Add(C::TemplateElement element)
        {
            auto& designer       = Active();
            const auto* selected = designer.At(selection);
            if (selected && HoldsChildren(selected->type))
            {
                const auto at      = selected->children.size();
                const auto refused = designer.Insert(selection, at, std::move(element));
                if (!refused)
                    selection.push_back(at);
                Edited(refused);
                return;
            }
            Path parent             = selection.empty() ? Path{} : Path(selection.begin(), selection.end() - 1);
            const std::size_t index = selection.empty() ? 0 : selection.back() + 1;
            const auto refused      = designer.Insert(parent, index, std::move(element));
            if (!refused && !selection.empty())
                selection.back() = index;
            Edited(refused);
        }

        void Move(int direction) // -1 up, +1 down
        {
            if (selection.empty())
                return;
            Path parent(selection.begin(), selection.end() - 1);
            const auto count = Active().At(parent)->children.size();
            const auto index = static_cast<long long>(selection.back()) + direction;
            if (index < 0 || index >= static_cast<long long>(count))
                return;
            const auto refused =
                Active().MoveTo(selection, parent, static_cast<std::size_t>(direction > 0 ? index + 1 : index));
            if (!refused)
                selection.back() = static_cast<std::size_t>(index);
            Edited(refused);
        }

        void MoveOut()
        {
            if (selection.size() < 2)
                return;
            Path parent(selection.begin(), selection.end() - 1);
            Path grand(parent.begin(), parent.end() - 1);
            const auto refused = Active().MoveTo(selection, grand, parent.back() + 1);
            if (!refused)
            {
                grand.push_back(parent.back() + 1);
                selection = grand;
            }
            Edited(refused);
        }

        void MoveIn() // into the previous sibling, when it holds elements
        {
            if (selection.empty() || selection.back() == 0)
                return;
            Path previous = selection;
            --previous.back();
            const auto* target = Active().At(previous);
            if (!target || !HoldsChildren(target->type))
                return;
            const auto end     = target->children.size();
            const auto refused = Active().MoveTo(selection, previous, end);
            if (!refused)
            {
                previous.push_back(end);
                selection = previous;
            }
            Edited(refused);
        }

        void Remove()
        {
            if (selection.empty())
                return;
            Path removed = selection;
            selection.pop_back(); // its parent stays selected
            Edited(Active().Remove(removed));
        }

        void Select(const Path& path)
        {
            if (selection == path)
                return;
            selection = path;
            building  = true;
            DrawOverlay();
            SelectLayer();
            SelectPartRow();
            FillCrumbs();
            FillInspector();
            building = false;
        }

        void SelectParent()
        {
            if (!selection.empty())
                Select(Path(selection.begin(), selection.end() - 1));
        }

        // ---- The canvas -----------------------------------------------------------------------

        C::Rect Zoomed(const C::Rect& r) const { return {r.x * zoom, r.y * zoom, r.width * zoom, r.height * zoom}; }

        void Place(const FrameworkElement& element, const C::Rect& rect)
        {
            const auto z = Zoomed(rect);
            element.Width(std::max(0.0, z.width));
            element.Height(std::max(0.0, z.height));
            Canvas::SetLeft(element, z.x);
            Canvas::SetTop(element, z.y);
            view.DesignCanvas().Children().Append(element);
        }

        Media::SolidColorBrush Spec(const std::string& spec, std::string_view fallback)
        {
            if (spec.empty())
                return Brush(theme.Get(fallback));
            if (spec.front() == '#')
            {
                if (const auto color = C::ParseHexColor(spec))
                    return Brush(*color);
            }
            return Brush(theme.Get(spec));
        }

        // A theme colour or "#RRGGBB" as the preview theme resolves it (for swatches).
        std::optional<C::Color> Resolve(const std::string& spec)
        {
            if (spec.empty())
                return std::nullopt;
            if (spec.front() == '#')
                return C::ParseHexColor(spec);
            const auto& tokens = C::AllColorTokens();
            if (std::find(tokens.begin(), tokens.end(), spec) == tokens.end())
                return std::nullopt;
            return theme.Get(spec);
        }

        TextBlock CanvasText(const std::wstring& text, const C::TextStyle& style, const C::Color& color)
        {
            TextBlock block;
            block.Text(text);
            block.FontSize(std::max(4.0, style.size * zoom));
            block.FontWeight(Windows::UI::Text::FontWeight{static_cast<uint16_t>(style.weight)});
            if (!theme.typography.fontFamily.empty())
                block.FontFamily(Media::FontFamily(ToUtf16(theme.typography.fontFamily)));
            block.Foreground(Brush(color));
            block.TextTrimming(TextTrimming::CharacterEllipsis);
            block.TextWrapping(TextWrapping::NoWrap);
            return block;
        }

        // What "search with highlights" pretends was typed: the first three letters of the title.
        static std::wstring SearchQuery(const std::wstring& title)
        {
            std::wstring query;
            for (const wchar_t c : title)
            {
                if (query.size() == 3)
                    break;
                if (std::iswalnum(c))
                    query += c;
            }
            return query;
        }

        void Highlight(TextBlock& block, const std::wstring& text, bool isTitle,
                       const std::function<std::wstring(std::string_view)>& value, const C::TextStyle& style)
        {
            const std::wstring title   = value("title");
            const std::wstring appName = value("appName");
            const ::AltTabPlus::Search::Candidate candidate{title, appName, 0};
            const auto hits =
                ::AltTabPlus::Search::Rank(::AltTabPlus::Search::Pattern(SearchQuery(title)), std::span(&candidate, 1));
            if (hits.empty())
                return;
            const auto& ranges = isTitle ? hits.front().title : hits.front().appName;
            if (ranges.empty())
                return;
            block.Text(L"");
            auto inlines   = block.Inlines();
            const int size = static_cast<int>(text.size());
            int position   = 0;
            const auto add = [&](int start, int end, bool match)
            {
                if (end <= start)
                    return;
                Documents::Run run;
                run.Text(text.substr(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start)));
                if (match)
                {
                    run.Foreground(Brush(theme.Get(Tok::MatchHighlight)));
                    run.FontWeight(Windows::UI::Text::FontWeight{static_cast<uint16_t>(std::max(style.weight, 700))});
                }
                inlines.Append(run);
            };
            for (const auto& range : ranges)
            {
                const int start = std::clamp(range.start, position, size);
                const int end   = std::clamp(range.start + range.length, start, size);
                add(position, start, false);
                add(start, end, true);
                position = end;
            }
            add(position, size, false);
        }

        const C::TextStyle& RoleStyle(const std::string& role) const
        {
            if (role == "appName")
                return theme.typography.appName;
            if (role == "search")
                return theme.typography.search;
            if (role == "hint")
                return theme.typography.hint;
            return theme.typography.title;
        }

        // One element as the overlay would draw it, with placeholders for icons and previews.
        void DrawElement(const C::TemplateElement& e, const C::Rect& rect,
                         const std::function<std::wstring(std::string_view)>& value)
        {
            auto style = e.style;
            if (const auto selected = e.states.find("selected"); Selected() && selected != e.states.end())
                style = Merge(style, selected->second);
            if (const auto focused = e.states.find("focused"); cardState == 1 && focused != e.states.end())
                style = Merge(style, focused->second);
            if (const auto hovered = e.states.find("hover");
                cardState >= 2 && cardState <= 3 && hovered != e.states.end())
                style = Merge(style, hovered->second);
            if (const auto pressed = e.states.find("pressed"); cardState == 3 && pressed != e.states.end())
                style = Merge(style, pressed->second);
            const double opacity = style.opacity.value_or(1.0);
            const auto radius    = [&](double fallback)
            {
                const double r = style.cornerRadius.value_or(fallback) * zoom;
                return CornerRadius{r, r, r, r};
            };
            FrameworkElement element{nullptr};
            switch (e.type)
            {
            case C::ElementType::Shape:
            case C::ElementType::Stack:
            {
                if (e.type == C::ElementType::Stack && style.background.empty())
                    return;
                Border box;
                box.Background(Spec(style.background, Tok::CardBorder));
                box.CornerRadius(radius(0));
                element = box;
                break;
            }
            case C::ElementType::Thumbnail:
            {
                Border box;
                auto fill = theme.Get(Tok::TextSecondary);
                fill.a    = 40;
                box.Background(style.background.empty() ? Brush(fill) : Spec(style.background, Tok::CardPressed));
                box.CornerRadius(radius(theme.shape.thumbnailRadius));
                element = box;
                break;
            }
            case C::ElementType::Image:
            {
                // The picture itself when its file can be found, else a placeholder box.
                const auto file =
                    C::ResolveAssetPath(e.source, C::AssetBase{Engine::AppDataFolder() / L"layouts", {}}, nullptr);
                if (file && std::filesystem::exists(*file))
                {
                    std::wstring uri = file->wstring();
                    std::replace(uri.begin(), uri.end(), L'\\', L'/');
                    Media::Imaging::BitmapImage bitmap;
                    bitmap.UriSource(Windows::Foundation::Uri(L"file:///" + uri));
                    Image image;
                    image.Source(bitmap);
                    image.Stretch(Media::Stretch::Uniform);
                    element = image;
                }
                else
                {
                    Border box;
                    auto fill = theme.Get(Tok::TextSecondary);
                    fill.a    = 60;
                    box.Background(Brush(fill));
                    box.CornerRadius(radius(4));
                    element = box;
                }
                break;
            }
            case C::ElementType::Icon:
            {
                Border box;
                auto fill = theme.Get(Tok::SelectedOutline);
                fill.a    = 200;
                box.Background(Brush(fill));
                box.CornerRadius(CornerRadius{4 * zoom, 4 * zoom, 4 * zoom, 4 * zoom});
                element = box;
                break;
            }
            case C::ElementType::Text:
            {
                const std::string_view fallback = e.role == "title" ? Tok::TextPrimary : Tok::TextSecondary;
                const auto color                = style.color.empty() ? theme.Get(fallback)
                                                  : style.color.front() == '#'
                                                      ? C::ParseHexColor(style.color).value_or(theme.Get(fallback))
                                                      : theme.Get(style.color);
                const std::wstring shown        = C::FormatFields(e.text, e.fallback, value);
                auto text                       = CanvasText(shown, RoleStyle(e.role), color);
                // The search state highlights what the overlay would: text bound to exactly
                // {title} or {appName}, matched against a query made from the title's start.
                if (cardState == 4 && (e.text == "{title}" || e.text == "{appName}"))
                    Highlight(text, shown, e.text == "{title}", value, RoleStyle(e.role));
                if (e.lines > 1)
                {
                    text.TextWrapping(TextWrapping::WrapWholeWords);
                    text.MaxLines(e.lines);
                }
                element = text;
                break;
            }
            case C::ElementType::Badges:
            {
                StackPanel row;
                row.Orientation(Orientation::Horizontal);
                row.Spacing(4 * zoom);
                const double d = rect.height * zoom;
                for (int i = 0; i < 2; ++i)
                {
                    Border pill;
                    pill.Background(Brush(theme.Get(Tok::BadgeBackground)));
                    pill.Width(d);
                    pill.CornerRadius(CornerRadius{d / 2, d / 2, d / 2, d / 2});
                    row.Children().Append(pill);
                }
                element = row;
                break;
            }
            case C::ElementType::Hint:
            {
                Border box;
                box.Background(Spec(style.background, Tok::HintBackground));
                box.CornerRadius(radius(4));
                auto label = CanvasText(L"1", theme.typography.hint, theme.Get(Tok::HintText));
                label.HorizontalAlignment(HorizontalAlignment::Center);
                label.VerticalAlignment(VerticalAlignment::Center);
                box.Child(label);
                element = box;
                break;
            }
            case C::ElementType::Button:
            {
                FontIcon glyph;
                glyph.Glyph(std::wstring(
                    1, e.glyph.empty() ? L''
                                       : static_cast<wchar_t>(std::wcstoul(ToUtf16(e.glyph).c_str(), nullptr, 16))));
                glyph.FontSize(std::max(4.0, rect.height * zoom * 0.5));
                glyph.Foreground(Spec(style.color, Tok::TextSecondary));
                element = glyph;
                break;
            }
            case C::ElementType::Content:
            case C::ElementType::Search:
            case C::ElementType::Status:
            case C::ElementType::NoResults:
            {
                // Panel slots: a labelled outline of what the overlay puts there.
                Border box;
                auto fill = theme.Get(e.type == C::ElementType::Search ? Tok::SearchBackground : Tok::CardBackground);
                box.Background(Brush(fill));
                box.BorderBrush(Brush(theme.Get(Tok::CardBorder)));
                box.BorderThickness(Thickness{1, 1, 1, 1});
                box.CornerRadius(CornerRadius{4, 4, 4, 4});
                auto label = CanvasText(TypeLabel(e.type), theme.typography.hint, theme.Get(Tok::TextSecondary));
                label.HorizontalAlignment(HorizontalAlignment::Center);
                label.VerticalAlignment(VerticalAlignment::Center);
                box.Child(label);
                element = box;
                break;
            }
            }
            if (!element)
                return;
            element.IsHitTestVisible(false);
            element.Opacity(opacity);
            Place(element, rect);
        }

        // The space the canvas has, less the stage's margin and padding.
        std::pair<double, double> Available()
        {
            const auto area = view.CanvasArea();
            return {std::max(100.0, area.ActualWidth() - 88), std::max(80.0, area.ActualHeight() - 88)};
        }

        void DrawCanvas()
        {
            auto canvas = view.DesignCanvas();
            canvas.Children().Clear();
            overlay.clear();
            items.clear();
            hover.reset();
            {
                auto tint = theme.backdropTint;
                tint.a    = 255;
                view.Stage().Background(Brush(C::Composite(theme.Get(Tok::OverlayBackground), tint)));
            }
            const bool yours   = !yourWindows.empty();
            const auto entries = yours ? yourWindows : Engine::SampleEntries(sample);
            const auto now     = yours ? yourWindowsAt : Engine::SampleNow();
            const auto& entry  = entries.front();
            const auto value   = [&](std::string_view field) { return Engine::FieldValue(entry, field, 1, now); };

            std::vector<C::PlacedElement> placed;
            double width = 0, height = 0;
            const auto [availableWidth, availableHeight] = Available();
            if (!panelMode)
            {
                width  = layout.card.width;
                height = layout.card.height;
                zoom   = (fit ? C::FitZoom(width, height, availableWidth, availableHeight) : userZoom) * scale;
                placed = C::SolveTemplate(card->Template(), theme.typography, width, height, 1.0,
                                          [&](const C::ElementCondition& c) { return C::EvaluateCondition(c, value); });
                canvas.Width(width * zoom);
                canvas.Height(height * zoom);
                Border background;
                background.IsHitTestVisible(false);
                background.Background(Brush(theme.Get(Selected()       ? Tok::CardSelected
                                                      : cardState == 2 ? Tok::CardHover
                                                      : cardState == 3 ? Tok::CardPressed
                                                                       : Tok::CardBackground)));
                const double outline =
                    Selected() ? std::max(2.0, theme.shape.borderThickness) : theme.shape.borderThickness;
                background.BorderBrush(Brush(theme.Get(Selected() ? Tok::SelectedOutline : Tok::CardBorder)));
                background.BorderThickness(Thickness{outline * zoom, outline * zoom, outline * zoom, outline * zoom});
                const double r = theme.shape.cardRadius * zoom;
                background.CornerRadius(CornerRadius{r, r, r, r});
                Place(background, {0, 0, width, height});
            }
            else
            {
                auto current     = Current();
                auto input       = Engine::MakeGeometryInput(entries, 0, RECT{0, 0, 1920, 1040}, 96, POINT{}, true);
                input.typography = &theme.typography;
                const auto g     = C::ComputeLayout(current, input);
                C::PanelSlots slots;
                slots.contentWidth  = g.content.width;
                slots.contentHeight = g.content.height;
                slots.searchHeight  = current.search.height;
                slots.searchShown   = g.searchBar.has_value();
                width               = g.overlay.width;
                height              = g.overlay.height;
                zoom   = (fit ? C::FitZoom(width, height, availableWidth, availableHeight) : userZoom) * scale;
                placed = C::SolvePanel(panel->Template(), theme.typography, width, height, slots);
                canvas.Width(width * zoom);
                canvas.Height(height * zoom);
                Border background;
                background.IsHitTestVisible(false);
                auto tint = theme.backdropTint;
                tint.a    = 255;
                background.Background(Brush(C::Composite(theme.Get(Tok::OverlayBackground), tint)));
                const double r = theme.shape.overlayRadius * zoom;
                background.CornerRadius(CornerRadius{r, r, r, r});
                Place(background, {0, 0, width, height});
            }
            view.ZoomText().Text(std::to_wstring(static_cast<int>(std::lround(zoom * 100))) + L" %");

            // Paths of placed elements (placed is in tree order, parents first, hidden ones left out).
            const auto paths = Active().AllPaths();
            std::size_t next = 0;
            for (const auto& p : placed)
            {
                while (next < paths.size() && Active().At(paths[next]) != p.element)
                    ++next;
                if (next == paths.size())
                    break;
                DrawElement(*p.element, p.rect, value);
                items.push_back({paths[next], p.rect});
            }
            lastPlaced = std::move(placed);
            DrawOverlay();
        }

        const C::CanvasItem* ItemFor(const Path& path) const
        {
            for (const auto& item : items)
            {
                if (item.path == path)
                    return &item;
            }
            return nullptr;
        }

        // ---- The overlay: outlines, the hover and selection frames, name tags, handles ----------

        static constexpr double kHandle = 9; // resize handles, in canvas pixels

        void AddOverlay(const UIElement& element)
        {
            element.IsHitTestVisible(false);
            view.DesignCanvas().Children().Append(element);
            overlay.push_back(element);
        }

        void Frame(const C::Rect& rect, const Media::Brush& brush, double thickness, bool dashed)
        {
            Shapes::Rectangle frame;
            const auto z = Zoomed(rect);
            frame.Width(std::max(1.0, z.width));
            frame.Height(std::max(1.0, z.height));
            Canvas::SetLeft(frame, z.x);
            Canvas::SetTop(frame, z.y);
            frame.Stroke(brush);
            frame.StrokeThickness(thickness);
            if (dashed)
            {
                Media::DoubleCollection dashes;
                dashes.Append(3);
                dashes.Append(2);
                frame.StrokeDashArray(dashes);
            }
            AddOverlay(frame);
        }

        // A small label above the element (inside it when there's no room above).
        void Tag(const C::Rect& rect, const std::wstring& text, bool accent)
        {
            Border tag;
            tag.Padding(Thickness{6, 1, 6, 2});
            tag.CornerRadius(CornerRadius{3, 3, 3, 3});
            tag.Background(
                AppBrush(accent ? L"AccentFillColorDefaultBrush" : L"SolidBackgroundFillColorTertiaryBrush"));
            TextBlock label;
            label.Text(text);
            label.FontSize(11);
            label.Foreground(AppBrush(accent ? L"TextOnAccentFillColorPrimaryBrush" : L"TextFillColorPrimaryBrush"));
            tag.Child(label);
            const auto z = Zoomed(rect);
            Canvas::SetLeft(tag, z.x);
            Canvas::SetTop(tag, z.y >= 20 ? z.y - 19 : z.y + 1);
            AddOverlay(tag);
        }

        void Handle(double x, double y)
        {
            Border handle;
            handle.Width(kHandle);
            handle.Height(kHandle);
            handle.Background(AppBrush(L"SolidBackgroundFillColorBaseBrush"));
            handle.BorderBrush(AppBrush(L"AccentFillColorDefaultBrush"));
            handle.BorderThickness(Thickness{1.5, 1.5, 1.5, 1.5});
            handle.CornerRadius(CornerRadius{2, 2, 2, 2});
            Canvas::SetLeft(handle, x - kHandle / 2);
            Canvas::SetTop(handle, y - kHandle / 2);
            AddOverlay(handle);
        }

        // The selection's rect as it is now: moved or resized while dragging.
        std::optional<C::Rect> SelectionRect() const
        {
            const auto* item = ItemFor(selection);
            if (!item)
                return std::nullopt;
            C::Rect r = item->rect;
            if (drag.pressed && drag.moved)
            {
                switch (drag.kind)
                {
                case Drag::Kind::Move:
                    r.x += drag.dx;
                    r.y += drag.dy;
                    break;
                case Drag::Kind::ResizeRight:  r.width = std::max(1.0, r.width + drag.dx); break;
                case Drag::Kind::ResizeBottom: r.height = std::max(1.0, r.height + drag.dy); break;
                case Drag::Kind::ResizeCorner:
                    r.width  = std::max(1.0, r.width + drag.dx);
                    r.height = std::max(1.0, r.height + drag.dy);
                    break;
                }
            }
            return r;
        }

        void DrawOverlay()
        {
            auto children = view.DesignCanvas().Children();
            for (const auto& element : overlay)
            {
                uint32_t index = 0;
                if (children.IndexOf(element, index))
                    children.RemoveAt(index);
            }
            overlay.clear();
            const auto subtle = AppBrush(L"TextFillColorTertiaryBrush");
            const auto accent = AppBrush(L"AccentFillColorDefaultBrush");
            if (showOutlines)
            {
                for (const auto& item : items)
                {
                    if (!item.path.empty())
                        Frame(item.rect, subtle, 1, true);
                }
            }
            if (hover && *hover < items.size() && items[*hover].path != selection && !drag.pressed)
            {
                const auto& item = items[*hover];
                Frame(item.rect, accent, 1, true);
                if (const auto* e = Active().At(item.path))
                    Tag(item.rect, ElementName(*e), false);
            }
            if (const auto rect = SelectionRect())
            {
                Frame(*rect, accent, 2, false);
                if (const auto* e = Selection())
                {
                    std::wstring text = ElementName(*e);
                    text += L"  " + std::to_wstring(static_cast<int>(std::lround(rect->width))) + L" × " +
                            std::to_wstring(static_cast<int>(std::lround(rect->height)));
                    Tag(*rect, text, true);
                }
                if (!selection.empty())
                {
                    const auto z = Zoomed(*rect);
                    Handle(z.x + z.width, z.y + z.height / 2);
                    Handle(z.x + z.width / 2, z.y + z.height);
                    Handle(z.x + z.width, z.y + z.height);
                }
            }
            for (const auto& guide : drag.guides)
            {
                Shapes::Line line;
                line.Stroke(accent);
                line.StrokeThickness(1);
                Media::DoubleCollection dashes;
                dashes.Append(4);
                dashes.Append(3);
                line.StrokeDashArray(dashes);
                const auto canvas = view.DesignCanvas();
                line.X1(guide.vertical ? guide.at * zoom : 0);
                line.X2(guide.vertical ? guide.at * zoom : canvas.Width());
                line.Y1(guide.vertical ? 0 : guide.at * zoom);
                line.Y2(guide.vertical ? canvas.Height() : guide.at * zoom);
                AddOverlay(line);
            }
        }

        // ---- Pointer on the canvas --------------------------------------------------------------

        Point Dips(XInput::PointerRoutedEventArgs const& args)
        {
            const auto p = args.GetCurrentPoint(view.DesignCanvas()).Position();
            return {static_cast<float>(p.X / zoom), static_cast<float>(p.Y / zoom)};
        }

        // Which resize handle (if any) is under a point, in canvas pixels.
        std::optional<Drag::Kind> HandleAt(Point dips)
        {
            if (selection.empty())
                return std::nullopt;
            const auto* item = ItemFor(selection);
            if (!item)
                return std::nullopt;
            const auto z   = Zoomed(item->rect);
            const double x = dips.X * zoom, y = dips.Y * zoom;
            const double tol  = kHandle;
            const bool right  = std::abs(x - (z.x + z.width)) <= tol && y >= z.y - tol && y <= z.y + z.height + tol;
            const bool bottom = std::abs(y - (z.y + z.height)) <= tol && x >= z.x - tol && x <= z.x + z.width + tol;
            if (right && bottom)
                return Drag::Kind::ResizeCorner;
            if (right)
                return Drag::Kind::ResizeRight;
            if (bottom)
                return Drag::Kind::ResizeBottom;
            return std::nullopt;
        }

        void SetCursor(std::optional<Drag::Kind> kind)
        {
            using Microsoft::UI::Input::InputSystemCursor;
            using Microsoft::UI::Input::InputSystemCursorShape;
            InputSystemCursorShape shape = InputSystemCursorShape::Arrow;
            if (kind == Drag::Kind::ResizeRight)
                shape = InputSystemCursorShape::SizeWestEast;
            else if (kind == Drag::Kind::ResizeBottom)
                shape = InputSystemCursorShape::SizeNorthSouth;
            else if (kind == Drag::Kind::ResizeCorner)
                shape = InputSystemCursorShape::SizeNorthwestSoutheast;
            else if (kind == Drag::Kind::Move)
                shape = InputSystemCursorShape::SizeAll;
            view.ProtectedCursor(InputSystemCursor::Create(shape));
        }

        void Pressed(XInput::PointerRoutedEventArgs const& args)
        {
            if (!args.GetCurrentPoint(view.DesignCanvas()).Properties().IsLeftButtonPressed())
                return;
            args.Handled(true);
            view.CanvasHost().Focus(FocusState::Pointer);
            const Point point = Dips(args);
            drag              = {};
            drag.start        = point;
            if (const auto handle = HandleAt(point))
            {
                drag.kind = *handle;
            }
            else
            {
                const auto hits = C::ItemsAt(items, point.X, point.Y);
                if (hits.empty())
                {
                    Select({});
                    return;
                }
                const bool onSelection =
                    std::any_of(hits.begin(), hits.end(), [&](std::size_t i) { return items[i].path == selection; });
                if (!onSelection)
                    Select(items[hits.front()].path);
                drag.kind               = Drag::Kind::Move;
                drag.startedOnSelection = onSelection;
            }
            if (const auto* item = ItemFor(selection))
                drag.rect = item->rect;
            drag.pressed = true;
            view.CanvasHost().CapturePointer(args.Pointer());
        }

        void Moved(XInput::PointerRoutedEventArgs const& args)
        {
            const Point point = Dips(args);
            if (!drag.pressed)
            {
                // Hover: the element under the pointer, and the cursor over a handle.
                const auto handle = HandleAt(point);
                SetCursor(handle);
                const auto hits                      = C::ItemsAt(items, point.X, point.Y);
                const std::optional<std::size_t> now = hits.empty() ? std::nullopt : std::optional(hits.front());
                if (now != hover)
                {
                    hover = now;
                    DrawOverlay();
                }
                return;
            }
            double dx = point.X - drag.start.X, dy = point.Y - drag.start.Y;
            if (!drag.moved && std::abs(dx) * zoom < 3 && std::abs(dy) * zoom < 3)
                return; // not a drag yet
            if (selection.empty())
                return; // the root doesn't move
            drag.moved = true;
            drag.guides.clear();
            if (drag.kind == Drag::Kind::Move)
            {
                SetCursor(Drag::Kind::Move);
                // Snap to the parent's and siblings' edges and centres.
                std::vector<C::Rect> targets;
                const Path parent(selection.begin(), selection.end() - 1);
                for (const auto& item : items)
                {
                    if (item.path != selection &&
                        (item.path == parent || (item.path.size() == selection.size() &&
                                                 Path(item.path.begin(), item.path.end() - 1) == parent)))
                        targets.push_back(item.rect);
                }
                const auto snapped = C::SnapMove(drag.rect, dx, dy, targets);
                dx                 = snapped.dx;
                dy                 = snapped.dy;
                drag.guides        = snapped.guides;
            }
            drag.dx = dx;
            drag.dy = dy;
            DrawOverlay();
        }

        void Released(XInput::PointerRoutedEventArgs const& args)
        {
            if (!drag.pressed)
                return;
            view.CanvasHost().ReleasePointerCapture(args.Pointer());
            const auto finished = drag;
            drag                = {};
            SetCursor(std::nullopt);
            if (!finished.moved)
            {
                // A click on the selection: the next element underneath (PickAt cycles).
                if (finished.startedOnSelection && finished.kind == Drag::Kind::Move)
                {
                    if (const auto pick = C::PickAt(items, finished.start.X, finished.start.Y, selection))
                        Select(items[*pick].path);
                }
                DrawOverlay();
                return;
            }
            const auto r = finished.rect;
            switch (finished.kind)
            {
            case Drag::Kind::Move: Edited(Active().Nudge(selection, finished.dx, finished.dy)); break;
            case Drag::Kind::ResizeRight:
                Edited(Active().Set(selection, "width", std::lround(std::max(1.0, r.width + finished.dx))));
                break;
            case Drag::Kind::ResizeBottom:
                Edited(Active().Set(selection, "height", std::lround(std::max(1.0, r.height + finished.dy))));
                break;
            case Drag::Kind::ResizeCorner:
                Edited(Active().Resize(selection, std::round(std::max(1.0, r.width + finished.dx)),
                                       std::round(std::max(1.0, r.height + finished.dy))));
                break;
            }
        }

        // Right-click: every element under the pointer, then the usual actions.
        void ContextMenu(XInput::RightTappedRoutedEventArgs const& args)
        {
            args.Handled(true);
            const auto p    = args.GetPosition(view.DesignCanvas());
            const auto hits = C::ItemsAt(items, p.X / zoom, p.Y / zoom);
            if (!hits.empty() &&
                std::none_of(hits.begin(), hits.end(), [&](std::size_t i) { return items[i].path == selection; }))
                Select(items[hits.front()].path);
            MenuFlyout menu;
            if (hits.size() > 1)
            {
                MenuFlyoutSubItem pick;
                pick.Text(Tr("designer.selectUnder", L"Select"));
                for (const auto i : hits)
                {
                    const auto* e = Active().At(items[i].path);
                    if (!e)
                        continue;
                    ToggleMenuFlyoutItem entry;
                    entry.Text(ElementName(*e));
                    entry.IsChecked(items[i].path == selection);
                    entry.Click([this, path = items[i].path](auto&&, auto&&) { Select(path); });
                    pick.Items().Append(entry);
                }
                menu.Items().Append(pick);
                menu.Items().Append(MenuFlyoutSeparator());
            }
            const auto item = [&](const std::wstring& text, wchar_t glyph, bool enabled, std::function<void()> action)
            {
                MenuFlyoutItem entry;
                entry.Text(text);
                FontIcon icon;
                icon.Glyph(std::wstring(1, glyph));
                entry.Icon(icon);
                entry.IsEnabled(enabled);
                entry.Click([action](auto&&, auto&&) { action(); });
                menu.Items().Append(entry);
            };
            const bool element = !selection.empty();
            item(Tr("designer.selectParent", L"Select its parent (Esc)"), L'', element, [this] { SelectParent(); });
            item(Tr("designer.duplicate", L"Duplicate"), L'', element,
                 [this] { Edited(Active().Duplicate(selection)); });
            item(Tr("designer.delete", L"Delete"), L'', element, [this] { Remove(); });
            menu.Items().Append(MenuFlyoutSeparator());
            item(Tr("designer.exportComponent", L"Save the selected element as a component…"), L'', true,
                 [this] { SaveComponent(); });
            Primitives::FlyoutShowOptions options;
            options.Position(args.GetPosition(view.DesignCanvas()));
            menu.ShowAt(view.DesignCanvas(), options);
        }

        void KeyDown(XInput::KeyRoutedEventArgs const& args)
        {
            using Windows::System::VirtualKey;
            const double step = GetKeyState(VK_SHIFT) < 0 ? 10 : 1;
            double dx = 0, dy = 0;
            switch (args.Key())
            {
            case VirtualKey::Left:  dx = -step; break;
            case VirtualKey::Right: dx = step; break;
            case VirtualKey::Up:    dy = -step; break;
            case VirtualKey::Down:  dy = step; break;
            case VirtualKey::Delete:
                args.Handled(true);
                Remove();
                return;
            case VirtualKey::Escape:
                args.Handled(true);
                SelectParent();
                return;
            default: return;
            }
            args.Handled(true);
            if (!selection.empty())
                Edited(Active().Nudge(selection, dx, dy));
        }

        // ---- Drag and drop --------------------------------------------------------------------

        std::wstring DropCaption(const Path& target, DropAt where)
        {
            const auto* e     = Active().At(target);
            std::wstring name = e ? ElementName(*e) : L"";
            const bool add    = dragged.element.has_value();
            switch (where)
            {
            case DropAt::Before:
                return Format(add ? Tr("designer.dropAddBefore", L"Add before {0}")
                                  : Tr("designer.dropMoveBefore", L"Move before {0}"),
                              {name});
            case DropAt::After:
                return Format(add ? Tr("designer.dropAddAfter", L"Add after {0}")
                                  : Tr("designer.dropMoveAfter", L"Move after {0}"),
                              {name});
            case DropAt::Into: break;
            }
            return Format(add ? Tr("designer.dropAddInto", L"Add into {0}")
                              : Tr("designer.dropMoveInto", L"Move into {0}"),
                          {name});
        }

        bool Inside(const Path& path, const Path& container) const
        {
            return path.size() >= container.size() && std::equal(container.begin(), container.end(), path.begin());
        }

        // A drop on a layer row: the height of the row decides (DropZone).
        std::optional<DropAt> LayerDrop(FrameworkElement const& row, Point point, const Path& target)
        {
            if (!dragged.element && !dragged.path)
                return std::nullopt;
            const auto* e = Active().At(target);
            if (!e || (dragged.path && Inside(target, *dragged.path)))
                return std::nullopt;
            const double fraction = point.Y / std::max(1.0, row.ActualHeight());
            const auto where      = C::TemplateDesigner::DropZone(e->type, target.empty(), fraction);
            if (!Active().DropPlace(target, where))
                return std::nullopt;
            return where;
        }

        // A drop on the canvas: the innermost element there that can take it; a container takes
        // it inside, anything else before or after itself along its parent's direction.
        std::optional<std::pair<Path, DropAt>> CanvasDrop(Point dips)
        {
            if (!dragged.element && !dragged.path)
                return std::nullopt;
            auto hits = C::ItemsAt(items, dips.X, dips.Y);
            if (hits.empty())
                return std::pair{Path{}, DropAt::Into};
            for (const auto i : hits)
            {
                const auto& target = items[i].path;
                if (dragged.path && Inside(target, *dragged.path))
                    continue;
                const auto* e = Active().At(target);
                if (!e)
                    continue;
                DropAt where = DropAt::Into;
                if (!target.empty() && !HoldsChildren(e->type))
                {
                    const auto* parent = ParentOf(target);
                    const auto& r      = items[i].rect;
                    const bool across  = parent && parent->type == C::ElementType::Stack &&
                                         parent->direction == C::StackDirection::Horizontal;
                    const double fraction =
                        across ? (dips.X - r.x) / std::max(1.0, r.width) : (dips.Y - r.y) / std::max(1.0, r.height);
                    where = fraction < 0.5 ? DropAt::Before : DropAt::After;
                }
                if (Active().DropPlace(target, where))
                    return std::pair{target, where};
            }
            return std::nullopt;
        }

        void DropOn(const Dragged& what, const Path& target, DropAt where)
        {
            auto& designer   = Active();
            const auto place = designer.DropPlace(target, where);
            if (!place)
                return;
            const auto& [parent, index] = *place;
            if (what.element)
            {
                const auto* holder = designer.At(parent);
                const auto at      = std::min(index, holder ? holder->children.size() : 0);
                const auto refused = designer.Insert(parent, at, *what.element);
                if (!refused)
                {
                    selection = parent;
                    selection.push_back(at);
                }
                Edited(refused);
            }
            else if (what.path)
            {
                const Path moved   = designer.MovedPath(*what.path, parent, index);
                const auto refused = designer.MoveTo(*what.path, parent, index);
                if (!refused)
                    selection = moved;
                Edited(refused);
            }
        }

        void AcceptDrag(DragEventArgs const& args, const std::optional<std::pair<Path, DropAt>>& drop)
        {
            args.Handled(true);
            if (!drop)
            {
                args.AcceptedOperation(Transfer::DataPackageOperation::None);
                return;
            }
            args.AcceptedOperation(dragged.element ? Transfer::DataPackageOperation::Copy
                                                   : Transfer::DataPackageOperation::Move);
            args.DragUIOverride().Caption(DropCaption(drop->first, drop->second));
            args.DragUIOverride().IsCaptionVisible(true);
            args.DragUIOverride().IsGlyphVisible(false);
        }

        void FinishDrop(const std::optional<std::pair<Path, DropAt>>& drop)
        {
            if (!drop)
                return;
            // After the drag ends: the Layers list may be the drag's source, and the edit refills it.
            view.DispatcherQueue().TryEnqueue(
                [weak = view.get_weak(), what = dragged, target = drop->first, where = drop->second]
                {
                    if (const auto self = weak.get())
                        self->Ctl().DropOn(what, target, where);
                });
        }

        // ---- Layers, breadcrumb, Add ------------------------------------------------------------

        void FillLayers()
        {
            layerPaths = Active().AllPaths();
            auto rows  = NewList();
            for (std::size_t i = 0; i < layerPaths.size(); ++i)
            {
                const auto& path = layerPaths[i];
                const auto* e    = Active().At(path);
                std::wstring detail;
                if (!e->id.empty())
                    detail = ToUtf16(e->id);
                if (e->type == C::ElementType::Text && !e->text.empty())
                    detail += (detail.empty() ? L"" : L" · ") + ToUtf16(e->text);
                rows.Append(make<LayerRow>(static_cast<int>(i), std::wstring(1, TypeGlyph(e->type)), TypeLabel(e->type),
                                           detail, path.size() * 14.0, e->visible.has_value()));
            }
            view.LayerList().ItemsSource(rows);
            SelectLayer();
        }

        // The Quick tab: the card's parts, each with a switch. A panel's parts are always shown.
        void FillParts()
        {
            partPaths.clear();
            auto rows = NewList();
            if (!panelMode)
            {
                for (const auto& part : Active().Parts())
                {
                    const auto& e = *part.element;
                    rows.Append(make<PartRow>(static_cast<int>(partPaths.size()), std::wstring(1, TypeGlyph(e.type)),
                                              PartName(e), PartDetail(e), part.shown));
                    partPaths.push_back(part.path);
                }
            }
            view.PartList().ItemsSource(rows);
            view.QuickHelp().Text(panelMode ? Tr("designer.quickPanel", L"The panel's parts are always shown. Pick "
                                                                        L"one on the canvas to change it, or use "
                                                                        L"Layers.")
                                            : Tr("designer.quickHelp", L"Turn parts of each card on or off. Pick one "
                                                                       L"to change its size, colour or text on the "
                                                                       L"right."));
            SelectPartRow();
        }

        void SelectPartRow()
        {
            const auto found = std::find(partPaths.begin(), partPaths.end(), selection);
            view.PartList().SelectedIndex(found == partPaths.end() ? -1
                                                                   : static_cast<int32_t>(found - partPaths.begin()));
        }

        void SetPartShown(int index, bool shown)
        {
            if (index < 0 || static_cast<std::size_t>(index) >= partPaths.size())
                return;
            const auto path = partPaths[static_cast<std::size_t>(index)];
            Edited(Active().SetShown(path, shown));
        }

        void SelectPart(int index)
        {
            if (index >= 0 && static_cast<std::size_t>(index) < partPaths.size())
                Select(partPaths[static_cast<std::size_t>(index)]);
        }

        void SelectLayer()
        {
            for (std::size_t i = 0; i < layerPaths.size(); ++i)
            {
                if (layerPaths[i] == selection)
                {
                    view.LayerList().SelectedIndex(static_cast<int32_t>(i));
                    view.LayerList().ScrollIntoView(view.LayerList().SelectedItem());
                    return;
                }
            }
        }

        void FillCrumbs()
        {
            auto crumbs = single_threaded_observable_vector<IInspectable>();
            for (std::size_t depth = 0; depth <= selection.size(); ++depth)
            {
                if (const auto* e = Active().At(Path(selection.begin(), selection.begin() + depth)))
                    crumbs.Append(box_value(ElementName(*e)));
            }
            view.Crumbs().ItemsSource(crumbs);
        }

        void FillPalette()
        {
            paletteElements.clear();
            const auto add = [&](ObjectVector& list, wchar_t glyph, const std::wstring& title, const std::wstring& tip,
                                 C::TemplateElement element)
            {
                list.Append(
                    make<PaletteItem>(static_cast<int>(paletteElements.size()), std::wstring(1, glyph), title, tip));
                paletteElements.push_back(std::move(element));
            };
            auto types = NewList();
            for (const auto type : Active().PaletteTypes())
                add(types, TypeGlyph(type), TypeLabel(type), TypeNote(type), C::TemplateDesigner::NewElement(type));
            view.TypeGrid().ItemsSource(types);

            auto fields = NewList();
            for (const auto field : panelMode ? C::PanelFields() : C::TemplateFields())
            {
                const auto name = ToUtf16(std::string(field));
                add(fields, TypeGlyph(C::ElementType::Text), L"{" + name + L"}",
                    Format(Tr("designer.addField", L"Add text showing {0}"), {name}),
                    C::TemplateDesigner::FieldElement(field));
            }
            view.FieldList().ItemsSource(fields);

            // The user's components (components/*.json), as copies.
            const C::Catalog catalog(Engine::AppDataFolder());
            auto components = NewList();
            for (const auto& [name, json] : catalog.Components())
            {
                const auto imported = C::ReadTemplateFile(catalog, json, Active().Kind(), theme.typography);
                if (imported.element)
                    add(components, TypeGlyph(imported.element->type), ToUtf16(name),
                        Format(Tr("designer.addComponent", L"Add a copy of the component {0}"), {ToUtf16(name)}),
                        *imported.element);
            }
            view.ComponentList().ItemsSource(components);
            view.ComponentsExpander().Visibility(components.Size() > 0 ? Visibility::Visible : Visibility::Collapsed);
        }

        // ---- Properties -------------------------------------------------------------------------

        Json ElementJson(const Path& path)
        {
            return Active().Document()[Json::json_pointer(C::TemplateDesigner::Pointer(path))];
        }

        // The value of a property key as the file has it ("style.color" looks inside "style").
        static Json ValueOf(const Json& element, const std::string& key)
        {
            const auto dot = key.find('.');
            if (dot == std::string::npos)
                return element.contains(key) ? element[key] : Json();
            const auto top = key.substr(0, dot), sub = key.substr(dot + 1);
            if (!element.contains(top) || !element[top].is_object() || !element[top].contains(sub))
                return Json();
            return element[top][sub];
        }

        ObjectVector TokenList()
        {
            auto list = NewList();
            for (const auto token : C::AllColorTokens())
                list.Append(box_value(ToUtf16(std::string(token))));
            return list;
        }

        AltTabPlus_UI::InspectorItem MakeItem(const C::InspectorProperty& property, const Json& element)
        {
            using E = C::PropertyEditor;
            InspectorItem::Values f;
            f.key            = property.key;
            f.title          = PropertyTitle(property.key);
            f.help           = PropertyHelp(property.key);
            f.resetName      = Format(Tr("designer.defaultNamed", L"Put {0} back to the default"), {f.title});
            const Json value = ValueOf(element, property.key);
            f.isSet          = !value.is_null();
            const auto text  = [&] { return value.is_string() ? ToUtf16(value.get<std::string>()) : std::wstring(); };
            switch (property.editor)
            {
            case E::Text:
                f.editor = L"text";
                f.text   = text();
                break;
            case E::Format:
                f.editor         = L"text";
                f.text           = text();
                f.canInsertField = true;
                break;
            case E::Number:
            case E::Integer:
                f.editor  = L"number";
                f.minimum = property.minimum;
                f.maximum = property.maximum;
                f.step    = property.editor == E::Integer || property.maximum - property.minimum > 2 ? 1 : 0.05;
                if (value.is_number())
                    f.number = value.get<double>();
                break;
            case E::Choice:
            {
                f.editor  = L"choice";
                f.choices = NewList();
                f.choices.Append(box_value(Tr("designer.default", L"Default")));
                f.values.push_back("");
                f.selectedIndex = 0;
                for (const auto& choice : property.choices)
                {
                    if (value.is_string() && value.get<std::string>() == choice)
                        f.selectedIndex = static_cast<int>(f.values.size());
                    f.values.push_back(choice);
                    f.choices.Append(box_value(ChoiceLabel(property.key, choice)));
                }
                break;
            }
            case E::Toggle:
                f.editor = L"toggle";
                f.isOn   = value.is_string() && value.get<std::string>() == "middle";
                break;
            case E::Size:
            {
                f.editor  = L"size";
                f.choices = NewList();
                for (const auto& label :
                     {Tr("designer.size.default", L"Default"), Tr("designer.size.auto", L"Fit its content"),
                      Tr("designer.size.fixed", L"Fixed (DIPs)"), Tr("designer.size.percent", L"Percent of its parent"),
                      Tr("designer.size.fill", L"Fill the space left (share)")})
                    f.choices.Append(box_value(label));
                f.resetName     = Format(Tr("designer.sizeAmount", L"{0} amount"), {f.title});
                f.selectedIndex = 0;
                if (const auto size = value.is_null() ? std::nullopt : C::ParseElementSize(value))
                {
                    switch (size->kind)
                    {
                    case C::ElementSize::Kind::Auto:    f.selectedIndex = 1; break;
                    case C::ElementSize::Kind::Dips:    f.selectedIndex = 2; break;
                    case C::ElementSize::Kind::Percent: f.selectedIndex = 3; break;
                    case C::ElementSize::Kind::Fill:    f.selectedIndex = 4; break;
                    }
                    f.number    = size->value;
                    f.hasAmount = size->kind != C::ElementSize::Kind::Auto;
                }
                break;
            }
            case E::Edges:
            {
                f.editor = L"edges";
                if (const auto edges = value.is_null() ? std::nullopt : C::ParseElementEdges(value))
                {
                    f.left   = edges->left;
                    f.top    = edges->top;
                    f.right  = edges->right;
                    f.bottom = edges->bottom;
                }
                break;
            }
            case E::Colour:
            {
                f.editor = L"colour";
                f.text   = text();
                f.tokens = TokenList();
                if (const auto colour = Resolve(ToUtf8(f.text)))
                {
                    f.swatch    = Windows::UI::Color{colour->a, colour->r, colour->g, colour->b};
                    f.hasSwatch = true;
                }
                break;
            }
            case E::Glyph:
                f.editor = L"glyph";
                f.text   = text();
                if (!f.text.empty())
                    f.glyphText = std::wstring(1, static_cast<wchar_t>(std::wcstoul(f.text.c_str(), nullptr, 16)));
                break;
            case E::File:
                f.editor = L"file";
                f.text   = text();
                break;
            case E::Style:
            {
                f.editor = L"style";
                f.tokens = TokenList();
                if (value.is_object())
                {
                    f.color      = ToUtf16(value.value("color", std::string()));
                    f.background = ToUtf16(value.value("background", std::string()));
                    if (value.contains("opacity") && value["opacity"].is_number())
                        f.number = value["opacity"].get<double>();
                }
                break;
            }
            case E::Condition:
            {
                f.editor = L"condition";
                f.fields = NewList();
                f.fields.Append(box_value(Tr("designer.always", L"Always")));
                const auto& fields = panelMode ? C::PanelFields() : C::TemplateFields();
                for (const auto field : fields)
                    f.fields.Append(
                        box_value(Format(Tr("designer.whenField", L"When {0}"), {ToUtf16(std::string(field))})));
                f.choices = NewList();
                for (const auto& [key, label] : ConditionTests())
                    f.choices.Append(box_value(label));
                if (value.is_object() && value.contains("field"))
                {
                    const auto field = value["field"].get<std::string>();
                    for (std::size_t i = 0; i < fields.size(); ++i)
                    {
                        if (fields[i] == field)
                            f.fieldIndex = static_cast<int>(i) + 1;
                    }
                    f.showTest        = true;
                    f.selectedIndex   = 2; // has a value
                    const auto& tests = ConditionTests();
                    for (std::size_t i = 0; i < tests.size(); ++i)
                    {
                        if (value.contains(tests[i].first))
                        {
                            f.selectedIndex = static_cast<int>(i);
                            if (value[tests[i].first].is_string())
                                f.text = ToUtf16(value[tests[i].first].get<std::string>());
                        }
                    }
                    const std::string test = tests[static_cast<std::size_t>(f.selectedIndex)].first;
                    f.hasValue             = test != "empty" && test != "notEmpty";
                }
                else if (value.is_object())
                {
                    f.simple     = false;
                    f.isCombined = true;
                }
                break;
            }
            }
            return make<InspectorItem>(std::move(f));
        }

        static std::wstring GroupTitle(C::PropertyGroup group)
        {
            switch (group)
            {
            case C::PropertyGroup::Content:    return Tr("designer.group.content", L"Content");
            case C::PropertyGroup::Layout:     return Tr("designer.group.layout", L"Size and position");
            case C::PropertyGroup::Look:       return Tr("designer.group.look", L"Look");
            case C::PropertyGroup::States:     return Tr("designer.group.states", L"Hover, selected and pressed");
            case C::PropertyGroup::Visibility: return Tr("designer.group.visibility", L"When it shows");
            case C::PropertyGroup::Advanced:   return Tr("designer.group.advanced", L"Name and tooltip");
            }
            return {};
        }

        void FillInspector()
        {
            const bool wasBuilding = building;
            building               = true;
            const auto* e          = Selection();
            if (!e)
            {
                view.GroupList().ItemsSource(nullptr);
                building = wasBuilding;
                return;
            }
            view.SelectionGlyph().Glyph(std::wstring(1, TypeGlyph(e->type)));
            view.SelectionTitle().Text(ElementName(*e));
            view.SelectionNote().Text(TypeNote(e->type));
            const Json element = ElementJson(selection);
            auto groups        = NewList();
            const auto list    = C::InspectorProperties(*e, ParentOf(selection), Active().Kind());
            for (const auto group : C::PropertyGroups())
            {
                auto groupItems = NewList();
                for (const auto& property : list)
                {
                    if (property.group == group)
                        groupItems.Append(MakeItem(property, element));
                }
                if (groupItems.Size() == 0)
                    continue;
                const int id    = static_cast<int>(group);
                const bool open = groupOpen.contains(id) ? groupOpen[id] : C::GroupStartsOpen(group);
                groups.Append(make<InspectorGroup>(GroupTitle(group), open, groupItems, id));
            }
            view.GroupList().ItemsSource(groups);
            const bool cardRoot = !panelMode && selection.empty();
            view.AccessibleNamePanel().Visibility(cardRoot ? Visibility::Visible : Visibility::Collapsed);
            if (cardRoot)
                view.AccessibleNameBox().Text(ToUtf16(card->Template().accessibleName));
            FillJson();
            building = wasBuilding;
        }

        void FillJson()
        {
            if (Selection())
                view.JsonBox().Text(ToUtf16(ElementJson(selection).dump(2)));
        }

        // Writes one property ("style.color" inside "style"), if that changes it.
        void SetProperty(const std::string& key, Json value, bool keepInspector)
        {
            if (!Selection())
                return;
            const Json element = ElementJson(selection);
            if (ValueOf(element, key) == value)
                return; // a box being filled, or nothing changed
            const auto dot = key.find('.');
            if (dot == std::string::npos)
            {
                Edited(Active().Set(selection, key, value), keepInspector);
                return;
            }
            const auto top = key.substr(0, dot), sub = key.substr(dot + 1);
            Json object = element.contains(top) && element[top].is_object() ? element[top] : Json::object();
            if (value.is_null())
                object.erase(sub);
            else
                object[sub] = value;
            Edited(Active().Set(selection, top, object.empty() ? Json() : object), keepInspector);
        }

        // A typed colour: a theme colour or "#RRGGBB"; empty puts the default back.
        void SetColour(const std::string& key, const std::wstring& text, bool keepInspector)
        {
            std::string spec = ToUtf8(text);
            spec.erase(0, spec.find_first_not_of(' '));
            spec.erase(spec.find_last_not_of(' ') + 1);
            if (!spec.empty() && !Resolve(spec) && spec.find('@') == std::string::npos)
            {
                ShowMessage(InfoBarSeverity::Warning, Tr("designer.notAColour", L"That isn't a colour"),
                            Tr("designer.notAColourHelp", L"Pick a theme colour from the list, or type #RRGGBB."));
                return;
            }
            SetProperty(key, spec.empty() ? Json() : Json(spec), keepInspector);
        }

        // The state "states.hover" with `sub` changed.
        void SetStateStyle(const std::string& key, const std::string& sub, Json value)
        {
            if (!Selection())
                return;
            const Json element = ElementJson(selection);
            Json style         = ValueOf(element, key);
            if (!style.is_object())
                style = Json::object();
            if (value.is_null())
                style.erase(sub);
            else
                style[sub] = value;
            SetProperty(key, style.empty() ? Json() : style, true);
        }

        // ---- Import and export --------------------------------------------------------------------

        // A layout file's template replaces the one being designed (one undo step); a component
        // file's element is added like a palette item.
        void Import()
        {
            const auto source =
                UiLib::PickOpenFile(hwnd, Tr("designer.importTitle", L"Import a layout or a component"),
                                    {{Tr("designer.importTypes", L"Layout or component (JSON)"), L"*.json"}});
            if (!source)
                return;
            const auto failed = Tr("designer.importFailed", L"That file couldn't be imported");
            const auto text   = ::AltTabPlus::Settings::ReadTextFile(*source);
            if (!text)
            {
                ShowMessage(InfoBarSeverity::Error, failed,
                            Tr("designer.importUnreadable", L"The file couldn't be read."));
                return;
            }
            const auto parsed = ::AltTabPlus::Settings::ParseJson(*text);
            if (!parsed.value)
            {
                ShowMessage(InfoBarSeverity::Error, failed, ToUtf16(parsed.error));
                return;
            }
            const auto imported = C::ReadTemplateFile(C::Catalog(Engine::AppDataFolder()), *parsed.value,
                                                      Active().Kind(), theme.typography);
            if (imported.whole)
            {
                selection = {};
                Edited(Active().Replace(*imported.whole));
            }
            else if (imported.element)
                Add(*imported.element);
            else
                ShowMessage(InfoBarSeverity::Error, failed, ToUtf16(imported.error));
        }

        // A self-contained v2 copy of the layout with the templates as they are now (saved or not).
        void Export()
        {
            const auto target = UiLib::PickSaveFile(hwnd, Tr("designer.exportTitle", L"Export the layout"),
                                                    {{Tr("designer.exportTypes", L"Layout (JSON)"), L"*.json"}},
                                                    ToUtf16(layoutName) + L".json");
            if (!target)
                return;
            Json out = document->Effective();
            out.erase("basedOn");
            out["version"]           = 2;
            out["card"]["template"]  = card->Document();
            out["panel"]["template"] = panel->Document();
            std::string error;
            if (::AltTabPlus::Settings::WriteTextFileAtomic(*target, out.dump(2) + "\n", &error))
                ShowMessage(
                    InfoBarSeverity::Success, Tr("designer.exported", L"Exported"),
                    Format(Tr("designer.exportedTo", L"Saved a copy of the layout to {0}."), {target->wstring()}));
            else
                ShowMessage(InfoBarSeverity::Error, Tr("designer.exportFailed", L"The layout couldn't be exported"),
                            ToUtf16(error));
        }

        // Packages hold saved files, so unsaved changes are saved first (a built-in becomes its
        // "-custom" copy); the components the layout uses go in with it.
        void SaveAsPackageNow()
        {
            if ((Modified() || C::Catalog::IsBuiltIn(C::CatalogKind::Layout, layoutName)) && !Save())
                return;
            UiLib::SaveAsPackage(view.XamlRoot(), hwnd, UiLib::PackageSelection{{}, {layoutName}, {}},
                                 [weak = view.get_weak()](bool ok, const std::wstring& title, const std::wstring& text)
                                 {
                                     if (const auto self = weak.get())
                                         self->Ctl().ShowMessage(ok ? InfoBarSeverity::Success : InfoBarSeverity::Error,
                                                                 title, text);
                                 });
        }

        // The selected element (and its children) as components/<name>.json, which then shows in
        // the Add pane and can be used from any layout with {"use": "<name>"}.
        fire_and_forget SaveComponent()
        {
            auto strong = view.get_strong();
            if (!Selection())
            {
                ShowMessage(InfoBarSeverity::Informational, Tr("designer.componentNoSelection", L"Nothing to save"),
                            Tr("designer.componentPick", L"Select the element to save as a component first."));
                co_return;
            }
            const Json element = ElementJson(selection);
            ContentDialog dialog;
            dialog.XamlRoot(view.XamlRoot());
            dialog.Style(UiLib::AppStyle(L"DefaultContentDialogStyle"));
            dialog.Title(box_value(Tr("designer.saveComponent", L"Save as a component")));
            TextBox box;
            box.Header(box_value(Tr("designer.componentName", L"Component name")));
            box.Text(ToUtf16(element.value("id", std::string("component"))));
            Automation::AutomationProperties::SetName(box, Tr("designer.componentName", L"Component name"));
            dialog.Content(box);
            dialog.PrimaryButtonText(Tr("designer.save", L"Save"));
            dialog.CloseButtonText(Tr("designer.cancel", L"Cancel"));
            dialog.DefaultButton(ContentDialogButton::Primary);
            if (co_await dialog.ShowAsync() != ContentDialogResult::Primary)
                co_return;
            const std::string name = C::SanitizeName(ToUtf8(std::wstring(box.Text())), "component");
            const auto folder      = Engine::AppDataFolder() / L"components";
            std::error_code ignored;
            std::filesystem::create_directories(folder, ignored);
            std::string chosen = name;
            for (int n = 2; std::filesystem::exists(folder / (ToUtf16(chosen) + L".json"), ignored); ++n)
                chosen = name + "-" + std::to_string(n); // never overwrite another component
            std::string error;
            if (!::AltTabPlus::Settings::WriteTextFileAtomic(folder / (ToUtf16(chosen) + L".json"),
                                                             element.dump(2) + "\n", &error))
            {
                ShowMessage(InfoBarSeverity::Error,
                            Tr("designer.componentNotSaved", L"The component couldn't be saved"), ToUtf16(error));
                co_return;
            }
            ShowMessage(InfoBarSeverity::Success, Tr("designer.saved", L"Saved"),
                        Format(Tr("designer.componentSaved",
                                  L"Saved the component “{0}”. It's in the Add pane, and any layout can use it by "
                                  L"name."),
                               {ToUtf16(chosen)}));
            FillPalette();
        }

        // ---- Readouts and preview options --------------------------------------------------------

        void UpdateCost()
        {
            // Budget: 16 ms for Search List, 33 ms for every other layout; 32 windows like the benchmark.
            const double budget = layout.name == "search-list" ? 16 : 33;
            const auto estimate = C::EstimateCost(card->Template(), 32, budget);
            auto text           = Format(Tr("designer.cost", L"{0} elements a card · about {1} ms to the first "
                                                             L"frame with 32 windows (budget {2} ms)"),
                                         {std::to_wstring(estimate.elementsPerCard),
                                          std::to_wstring(static_cast<int>(std::lround(estimate.estimatedMs))),
                                          std::to_wstring(static_cast<int>(budget))});
            if (estimate.overBudget)
                text += L" — " + Tr("designer.overBudget", L"too many elements to stay within budget");
            auto cost = view.CostText();
            cost.Text(text);
            if (estimate.overBudget)
                cost.Foreground(AppBrush(L"SystemFillColorCriticalBrush"));
            else
                cost.Foreground(AppBrush(L"TextFillColorSecondaryBrush"));
        }

        void UpdateViewSummary()
        {
            std::wstring summary;
            for (const auto& box : {view.SampleBox(), view.StateBox(), view.ThemeBox(), view.ScaleBox()})
            {
                if (const auto item = box.SelectedItem())
                    summary += (summary.empty() ? L"" : L" · ") + std::wstring(unbox_value<hstring>(item));
            }
            view.ViewSummary().Text(summary);
        }

        // The engine answers from its own thread within a few milliseconds; the wait is capped so
        // a busy engine can't freeze the designer.
        void ReadYourWindows()
        {
            auto future = engine->CurrentEntries();
            if (future.wait_for(std::chrono::milliseconds(500)) == std::future_status::ready)
                yourWindows = future.get();
            yourWindowsAt = std::chrono::steady_clock::now();
            if (yourWindows.empty())
                ShowMessage(InfoBarSeverity::Informational, Tr("designer.noWindows", L"No windows to show"),
                            Tr("designer.noWindowsText", L"The switcher has no windows to list right now, so the "
                                                         L"designer shows the sample windows instead."));
        }

        void FillViewOptions()
        {
            const auto fill = [](ComboBox const& box, const std::vector<std::wstring>& items, int selected)
            {
                box.Items().Clear();
                for (const auto& item : items)
                    box.Items().Append(box_value(item));
                box.SelectedIndex(selected);
            };
            std::vector<std::wstring> samples;
            for (const auto set : Engine::AllSampleSets())
                samples.push_back(Engine::SampleSetName(set));
            if (engine)
                samples.push_back(Tr("designer.yourWindows", L"Your windows"));
            fill(view.SampleBox(), samples, 0);
            fill(view.StateBox(),
                 {Tr("designer.stateNormal", L"Normal"), Tr("designer.stateSelected", L"Selected"),
                  Tr("designer.stateHover", L"Pointer over it"), Tr("designer.statePressed", L"Pressed"),
                  Tr("designer.stateSearch", L"Search with highlights"),
                  Tr("designer.stateMouseSelected", L"Selected with the mouse")},
                 0);
            fill(view.ThemeBox(),
                 {Tr("designer.light", L"Light"), Tr("designer.dark", L"Dark"),
                  Tr("designer.highContrast", L"High contrast")},
                 themeMode);
            view.ScaleBox().SelectedIndex(0);
            UpdateViewSummary();
        }
    };

    // ========================================================================================
    // DesignerView: opening, closing, and the XAML handlers (each hands over to the controller).
    // ========================================================================================

    void DesignerView::Open(Engine::EngineCore* engine, std::string layoutName,
                            std::function<void(const std::string&)> onSaved,
                            std::function<void(const std::wstring&)> onTitle, HWND hwnd)
    {
        m_controller = std::make_shared<DesignerController>(*this);
        auto& c      = Ctl();
        c.engine     = engine;
        c.layoutName = std::move(layoutName);
        c.onSaved    = std::move(onSaved);
        c.onTitle    = std::move(onTitle);
        c.hwnd       = hwnd;
        c.themeMode  = Engine::AppsUseDarkMode() ? 1 : 0;
        c.Load();
        c.building = true;
        c.FillViewOptions();
        c.FillPalette();
        c.building = false;
        c.Refresh();
    }

    void DesignerView::ShowPanel()
    {
        PanelTab().IsSelected(true);
    }

    bool DesignerView::Modified() const
    {
        return m_controller && m_controller->Modified();
    }

    Windows::Foundation::IAsyncOperation<bool> DesignerView::ConfirmCloseAsync()
    {
        auto strong = get_strong();
        if (!Modified())
            co_return true;
        ContentDialog dialog;
        dialog.XamlRoot(XamlRoot());
        dialog.Style(UiLib::AppStyle(L"DefaultContentDialogStyle"));
        dialog.Title(box_value(Tr("designer.saveChanges", L"Save your changes?")));
        dialog.PrimaryButtonText(Tr("designer.save", L"Save"));
        dialog.SecondaryButtonText(Tr("designer.dontSave", L"Don't save"));
        dialog.CloseButtonText(Tr("designer.cancel", L"Cancel"));
        dialog.DefaultButton(ContentDialogButton::Primary);
        const auto result = co_await dialog.ShowAsync();
        if (result == ContentDialogResult::None)
            co_return false;
        if (result == ContentDialogResult::Primary)
            co_return Ctl().Save();
        co_return true;
    }

    // ---- Commands

    void DesignerView::OnUndo(IInspectable const&, RoutedEventArgs const&)
    {
        if (Ctl().Active().Undo())
            Ctl().Edited(std::nullopt);
    }

    void DesignerView::OnRedo(IInspectable const&, RoutedEventArgs const&)
    {
        if (Ctl().Active().Redo())
            Ctl().Edited(std::nullopt);
    }

    void DesignerView::OnDuplicate(IInspectable const&, RoutedEventArgs const&)
    {
        if (!Ctl().selection.empty())
            Ctl().Edited(Ctl().Active().Duplicate(Ctl().selection));
    }

    void DesignerView::OnDelete(IInspectable const&, RoutedEventArgs const&)
    {
        Ctl().Remove();
    }

    void DesignerView::OnAlign(IInspectable const& sender, RoutedEventArgs const&)
    {
        using AlignTo      = C::TemplateDesigner::AlignTo;
        const auto tag     = unbox_value_or<hstring>(sender.as<FrameworkElement>().Tag(), L"");
        const AlignTo edge = tag == L"left"      ? AlignTo::Left
                             : tag == L"centerX" ? AlignTo::CenterX
                             : tag == L"right"   ? AlignTo::Right
                             : tag == L"top"     ? AlignTo::Top
                             : tag == L"centerY" ? AlignTo::CenterY
                                                 : AlignTo::Bottom;
        Ctl().Edited(Ctl().Active().Align(Ctl().selection, edge));
    }

    void DesignerView::OnDistribute(IInspectable const& sender, RoutedEventArgs const&)
    {
        const bool horizontal = unbox_value_or<hstring>(sender.as<FrameworkElement>().Tag(), L"") == L"x";
        auto& c               = Ctl();
        Path parent           = c.selection;
        if (const auto* e = c.Selection(); e && e->children.empty() && !parent.empty())
            parent.pop_back();
        c.Edited(c.Active().Distribute(parent, horizontal, c.lastPlaced));
    }

    void DesignerView::OnImport(IInspectable const&, RoutedEventArgs const&)
    {
        Ctl().Import();
    }

    void DesignerView::OnExport(IInspectable const&, RoutedEventArgs const&)
    {
        Ctl().Export();
    }

    void DesignerView::OnSaveComponent(IInspectable const&, RoutedEventArgs const&)
    {
        Ctl().SaveComponent();
    }

    void DesignerView::OnSaveAsPackage(IInspectable const&, RoutedEventArgs const&)
    {
        Ctl().SaveAsPackageNow();
    }

    void DesignerView::OnResetElement(IInspectable const&, RoutedEventArgs const&)
    {
        Ctl().Edited(Ctl().Active().Reset(Ctl().selection));
    }

    void DesignerView::OnResetAll(IInspectable const&, RoutedEventArgs const&)
    {
        Ctl().selection = {};
        Ctl().Edited(Ctl().Active().ResetAll());
    }

    void DesignerView::OnTryIt(IInspectable const&, RoutedEventArgs const&)
    {
        if (Ctl().Save() && Ctl().engine)
            Ctl().engine->PostCommand(::AltTabPlus::Input::CommandIds::OpenSticky);
    }

    void DesignerView::OnSave(IInspectable const&, RoutedEventArgs const&)
    {
        Ctl().Save();
    }

    // ---- Layers and Add

    void DesignerView::OnLeftTab(SelectorBar const&, SelectorBarSelectionChangedEventArgs const&)
    {
        const auto selected = LeftTabs().SelectedItem();
        const auto show     = [](bool on) { return on ? Visibility::Visible : Visibility::Collapsed; };
        QuickPanel().Visibility(show(selected == QuickTab()));
        LayersPanel().Visibility(show(selected == LayersTab()));
        AddPanel().Visibility(show(selected == AddTab()));
    }

    void DesignerView::OnPartToggled(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (!m_controller || Ctl().building)
            return;
        const auto toggle = sender.as<ToggleSwitch>();
        if (const auto row = toggle.DataContext().try_as<AltTabPlus_UI::PartRow>())
            Ctl().SetPartShown(row.Index(), toggle.IsOn());
    }

    void DesignerView::OnPartSelected(IInspectable const&, SelectionChangedEventArgs const&)
    {
        if (!m_controller || Ctl().building)
            return;
        if (const auto row = PartList().SelectedItem().try_as<AltTabPlus_UI::PartRow>())
            Ctl().SelectPart(row.Index());
    }

    void DesignerView::OnMoveUp(IInspectable const&, RoutedEventArgs const&)
    {
        Ctl().Move(-1);
    }

    void DesignerView::OnMoveDown(IInspectable const&, RoutedEventArgs const&)
    {
        Ctl().Move(1);
    }

    void DesignerView::OnMoveOut(IInspectable const&, RoutedEventArgs const&)
    {
        Ctl().MoveOut();
    }

    void DesignerView::OnMoveIn(IInspectable const&, RoutedEventArgs const&)
    {
        Ctl().MoveIn();
    }

    void DesignerView::OnLayerSelected(IInspectable const&, SelectionChangedEventArgs const&)
    {
        if (!m_controller)
            return;
        auto& c         = Ctl();
        const int index = LayerList().SelectedIndex();
        if (c.building || index < 0 || static_cast<std::size_t>(index) >= c.layerPaths.size())
            return;
        c.Select(c.layerPaths[static_cast<std::size_t>(index)]);
    }

    void DesignerView::OnLayerKeyDown(IInspectable const&, XInput::KeyRoutedEventArgs const& args)
    {
        if (args.Key() == Windows::System::VirtualKey::Delete)
        {
            args.Handled(true);
            Ctl().Remove();
        }
    }

    void DesignerView::OnLayerDragStarting(IInspectable const&, DragItemsStartingEventArgs const& args)
    {
        auto& c        = Ctl();
        const auto row = args.Items().Size() ? args.Items().GetAt(0).try_as<AltTabPlus_UI::LayerRow>() : nullptr;
        const int i    = row ? row.Index() : -1;
        if (i <= 0 || static_cast<std::size_t>(i) >= c.layerPaths.size()) // the root stays
        {
            args.Cancel(true);
            return;
        }
        c.dragged      = {};
        c.dragged.path = c.layerPaths[static_cast<std::size_t>(i)];
        args.Data().SetText(TypeLabel(c.Active().At(*c.dragged.path)->type));
        args.Data().RequestedOperation(Transfer::DataPackageOperation::Move);
    }

    void DesignerView::OnPaletteDragStarting(IInspectable const&, DragItemsStartingEventArgs const& args)
    {
        auto& c         = Ctl();
        const auto item = args.Items().Size() ? args.Items().GetAt(0).try_as<AltTabPlus_UI::PaletteItem>() : nullptr;
        const int i     = item ? item.Index() : -1;
        if (i < 0 || static_cast<std::size_t>(i) >= c.paletteElements.size())
        {
            args.Cancel(true);
            return;
        }
        c.dragged         = {};
        c.dragged.element = c.paletteElements[static_cast<std::size_t>(i)];
        args.Data().SetText(TypeLabel(c.dragged.element->type));
        args.Data().RequestedOperation(Transfer::DataPackageOperation::Copy);
    }

    void DesignerView::OnDragCompleted(IInspectable const&, DragItemsCompletedEventArgs const&)
    {
        Ctl().dragged = {};
    }

    void DesignerView::OnLayerDragOver(IInspectable const& sender, DragEventArgs const& args)
    {
        auto& c        = Ctl();
        const auto row = ItemOf<AltTabPlus_UI::LayerRow>(sender);
        std::optional<std::pair<Path, DropAt>> drop;
        if (row && static_cast<std::size_t>(row.Index()) < c.layerPaths.size())
        {
            const auto& target = c.layerPaths[static_cast<std::size_t>(row.Index())];
            const auto self    = sender.as<FrameworkElement>();
            if (const auto where = c.LayerDrop(self, args.GetPosition(self), target))
                drop = std::pair{target, *where};
        }
        c.AcceptDrag(args, drop);
    }

    void DesignerView::OnLayerDrop(IInspectable const& sender, DragEventArgs const& args)
    {
        auto& c        = Ctl();
        const auto row = ItemOf<AltTabPlus_UI::LayerRow>(sender);
        args.Handled(true);
        if (!row || static_cast<std::size_t>(row.Index()) >= c.layerPaths.size())
            return;
        const auto& target = c.layerPaths[static_cast<std::size_t>(row.Index())];
        const auto self    = sender.as<FrameworkElement>();
        if (const auto where = c.LayerDrop(self, args.GetPosition(self), target))
            c.FinishDrop(std::pair{target, *where});
    }

    void DesignerView::OnPaletteClick(IInspectable const&, ItemClickEventArgs const& args)
    {
        auto& c         = Ctl();
        const auto item = args.ClickedItem().try_as<AltTabPlus_UI::PaletteItem>();
        if (item && item.Index() >= 0 && static_cast<std::size_t>(item.Index()) < c.paletteElements.size())
            c.Add(c.paletteElements[static_cast<std::size_t>(item.Index())]);
    }

    // ---- Canvas header and preview options

    void DesignerView::OnModeChanged(SelectorBar const&, SelectorBarSelectionChangedEventArgs const&)
    {
        if (!m_controller)
            return;
        auto& c     = Ctl();
        c.panelMode = ModeBar().SelectedItem() == PanelTab();
        c.selection = {};
        c.FillPalette();
        c.Refresh();
    }

    void DesignerView::OnCrumbClicked(BreadcrumbBar const&, BreadcrumbBarItemClickedEventArgs const& args)
    {
        auto& c         = Ctl();
        const auto keep = static_cast<std::size_t>(std::max(0, args.Index()));
        if (keep <= c.selection.size())
            c.Select(Path(c.selection.begin(), c.selection.begin() + keep));
    }

    void DesignerView::OnSampleChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        if (!m_controller || Ctl().building || SampleBox().SelectedIndex() < 0)
            return;
        auto& c          = Ctl();
        const auto index = static_cast<std::size_t>(SampleBox().SelectedIndex());
        const auto& sets = Engine::AllSampleSets();
        c.yourWindows.clear();
        if (index < sets.size())
            c.sample = sets[index];
        else
            c.ReadYourWindows();
        c.UpdateViewSummary();
        c.Refresh();
    }

    void DesignerView::OnStateChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        if (!m_controller || Ctl().building || StateBox().SelectedIndex() < 0)
            return;
        Ctl().cardState = StateBox().SelectedIndex();
        Ctl().UpdateViewSummary();
        Ctl().Refresh();
    }

    void DesignerView::OnThemeModeChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        if (!m_controller || Ctl().building || ThemeBox().SelectedIndex() < 0)
            return;
        Ctl().themeMode = ThemeBox().SelectedIndex();
        Ctl().ApplyThemeMode();
        Ctl().UpdateViewSummary();
        Ctl().Refresh();
    }

    void DesignerView::OnScaleChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        if (!m_controller || Ctl().building || ScaleBox().SelectedIndex() < 0)
            return;
        Ctl().scale = 1.0 + 0.5 * ScaleBox().SelectedIndex();
        Ctl().UpdateViewSummary();
        Ctl().DrawCanvas();
    }

    void DesignerView::OnOutlinesToggled(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_controller)
            return;
        Ctl().showOutlines = OutlinesSwitch().IsOn();
        Ctl().DrawOverlay();
    }

    // ---- Canvas

    void DesignerView::OnCanvasAreaSizeChanged(IInspectable const&, SizeChangedEventArgs const&)
    {
        if (m_controller && Ctl().fit && !Ctl().building)
            Ctl().DrawCanvas();
    }

    void DesignerView::OnCanvasPointerPressed(IInspectable const&, XInput::PointerRoutedEventArgs const& args)
    {
        if (m_controller)
            Ctl().Pressed(args);
    }

    void DesignerView::OnCanvasPointerMoved(IInspectable const&, XInput::PointerRoutedEventArgs const& args)
    {
        if (m_controller)
            Ctl().Moved(args);
    }

    void DesignerView::OnCanvasPointerReleased(IInspectable const&, XInput::PointerRoutedEventArgs const& args)
    {
        if (m_controller)
            Ctl().Released(args);
    }

    void DesignerView::OnCanvasPointerExited(IInspectable const&, XInput::PointerRoutedEventArgs const&)
    {
        if (!m_controller || Ctl().drag.pressed)
            return;
        Ctl().hover.reset();
        Ctl().SetCursor(std::nullopt);
        Ctl().DrawOverlay();
    }

    void DesignerView::OnCanvasRightTapped(IInspectable const&, XInput::RightTappedRoutedEventArgs const& args)
    {
        if (m_controller)
            Ctl().ContextMenu(args);
    }

    void DesignerView::OnCanvasKeyDown(IInspectable const&, XInput::KeyRoutedEventArgs const& args)
    {
        if (m_controller)
            Ctl().KeyDown(args);
    }

    void DesignerView::OnCanvasDragOver(IInspectable const&, DragEventArgs const& args)
    {
        auto& c        = Ctl();
        const auto pos = args.GetPosition(DesignCanvas());
        c.AcceptDrag(args, c.CanvasDrop({static_cast<float>(pos.X / c.zoom), static_cast<float>(pos.Y / c.zoom)}));
    }

    void DesignerView::OnCanvasDrop(IInspectable const&, DragEventArgs const& args)
    {
        auto& c = Ctl();
        args.Handled(true);
        const auto pos = args.GetPosition(DesignCanvas());
        c.FinishDrop(c.CanvasDrop({static_cast<float>(pos.X / c.zoom), static_cast<float>(pos.Y / c.zoom)}));
    }

    namespace
    {
        constexpr double kZoomSteps[] = {0.25, 0.5, 0.75, 1, 1.5, 2, 3, 4};
    }

    void DesignerView::OnZoomIn(IInspectable const&, RoutedEventArgs const&)
    {
        auto& c            = Ctl();
        const double shown = c.zoom / c.scale;
        c.userZoom         = kZoomSteps[std::size(kZoomSteps) - 1];
        for (const double step : kZoomSteps)
        {
            if (step > shown + 0.01)
            {
                c.userZoom = step;
                break;
            }
        }
        c.fit = false;
        c.DrawCanvas();
    }

    void DesignerView::OnZoomOut(IInspectable const&, RoutedEventArgs const&)
    {
        auto& c            = Ctl();
        const double shown = c.zoom / c.scale;
        c.userZoom         = kZoomSteps[0];
        for (auto it = std::rbegin(kZoomSteps); it != std::rend(kZoomSteps); ++it)
        {
            if (*it < shown - 0.01)
            {
                c.userZoom = *it;
                break;
            }
        }
        c.fit = false;
        c.DrawCanvas();
    }

    void DesignerView::OnZoomFit(IInspectable const&, RoutedEventArgs const&)
    {
        Ctl().fit = true;
        Ctl().DrawCanvas();
    }

    // ---- Properties

    void DesignerView::OnGroupExpanding(Expander const& sender, ExpanderExpandingEventArgs const&)
    {
        if (const auto group = sender.DataContext().try_as<AltTabPlus_UI::InspectorGroup>(); group && m_controller)
            Ctl().groupOpen[get_self<InspectorGroup>(group)->Group()] = true;
    }

    void DesignerView::OnGroupCollapsed(Expander const& sender, ExpanderCollapsedEventArgs const&)
    {
        if (const auto group = sender.DataContext().try_as<AltTabPlus_UI::InspectorGroup>(); group && m_controller)
            Ctl().groupOpen[get_self<InspectorGroup>(group)->Group()] = false;
    }

    void DesignerView::OnPropertyDefault(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (const auto* item = InspectorOf(sender))
            Ctl().SetProperty(item->Data().key, Json(), false);
    }

    void DesignerView::OnTextKeyDown(IInspectable const& sender, XInput::KeyRoutedEventArgs const& args)
    {
        if (args.Key() != Windows::System::VirtualKey::Enter)
            return;
        args.Handled(true);
        if (const auto* item = InspectorOf(sender); item && item->Data().editor == L"condition")
            OnConditionValue(sender, nullptr);
        else
            OnTextCommit(sender, nullptr);
    }

    void DesignerView::OnTextCommit(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto* item = InspectorOf(sender);
        if (!item || !m_controller || Ctl().building)
            return;
        const std::wstring text = std::wstring(sender.as<TextBox>().Text());
        const auto& key         = item->Data().key;
        Ctl().SetProperty(key, text.empty() ? Json() : Json(ToUtf8(text)), key != "glyph");
        if (key == "glyph")
            Ctl().FillInspector(); // the preview icon follows
    }

    // The "insert a field" menu of a format box: its items are filled when it opens, and insert
    // "{field}" where the cursor is.
    void DesignerView::OnFieldMenuOpening(IInspectable const& sender, IInspectable const&)
    {
        const auto menu   = sender.as<MenuFlyout>();
        const auto button = menu.Target().try_as<FrameworkElement>();
        const auto grid   = button ? button.Parent().try_as<Panel>() : nullptr;
        const auto box    = grid ? grid.Children().GetAt(0).try_as<TextBox>() : nullptr;
        if (!box || !m_controller)
            return;
        menu.Items().Clear();
        for (const auto field : Ctl().panelMode ? C::PanelFields() : C::TemplateFields())
        {
            MenuFlyoutItem entry;
            const std::wstring token = L"{" + ToUtf16(std::string(field)) + L"}";
            entry.Text(token);
            entry.Click(
                [this, box, token](auto&&, auto&&)
                {
                    std::wstring text = std::wstring(box.Text());
                    const auto at = std::min<std::size_t>(static_cast<std::size_t>(box.SelectionStart()), text.size());
                    text.insert(at, token);
                    box.Text(text);
                    box.SelectionStart(static_cast<int32_t>(at + token.size()));
                    OnTextCommit(box, nullptr);
                });
            menu.Items().Append(entry);
        }
    }

    void DesignerView::OnNumberChanged(NumberBox const& sender, NumberBoxValueChangedEventArgs const& args)
    {
        const auto* item = InspectorOf(sender);
        if (!item || !m_controller || Ctl().building)
            return;
        const double v   = args.NewValue();
        const bool whole = item->Data().step >= 1;
        Ctl().SetProperty(item->Data().key,
                          std::isnan(v) ? Json()
                          : whole       ? Json(std::lround(v))
                                        : Json(std::round(v * 100) / 100),
                          true);
    }

    void DesignerView::OnChoiceChanged(IInspectable const& sender, SelectionChangedEventArgs const&)
    {
        const auto* item = InspectorOf(sender);
        const int index  = sender.as<ComboBox>().SelectedIndex();
        if (!item || !m_controller || Ctl().building || index < 0 ||
            static_cast<std::size_t>(index) >= item->Data().values.size())
            return;
        const auto& value = item->Data().values[static_cast<std::size_t>(index)];
        // A container's direction changes which properties apply (spacing), so the pane follows.
        Ctl().SetProperty(item->Data().key, value.empty() ? Json() : Json(value), item->Data().key != "direction");
    }

    void DesignerView::OnToggled(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto* item = InspectorOf(sender);
        if (!item || !m_controller || Ctl().building)
            return;
        Ctl().SetProperty(item->Data().key, sender.as<ToggleSwitch>().IsOn() ? Json("middle") : Json(), true);
    }

    void DesignerView::OnSizeKindChanged(IInspectable const& sender, SelectionChangedEventArgs const&)
    {
        const auto* item = InspectorOf(sender);
        const int kind   = sender.as<ComboBox>().SelectedIndex();
        if (!item || !m_controller || Ctl().building || kind < 0)
            return;
        auto& c            = Ctl();
        const auto& key    = item->Data().key;
        const Json current = c.ValueOf(c.ElementJson(c.selection), key);
        // Keep the amount when it fits the new kind; else something sensible.
        double amount = current.is_null() ? 0 : C::ParseElementSize(current).value_or(C::ElementSize{}).value;
        Json value;
        switch (kind)
        {
        case 1: value = "auto"; break;
        case 2:
        {
            if (amount <= 0)
            {
                const auto* placed = c.ItemFor(c.selection);
                amount = placed ? std::round(key == "width" ? placed->rect.width : placed->rect.height) : 100;
            }
            value = amount;
            break;
        }
        case 3:
            value = C::ElementSizeToJson({C::ElementSize::Kind::Percent, amount > 0 && amount <= 100 ? amount : 100});
            break;
        case 4:
            value = C::ElementSizeToJson({C::ElementSize::Kind::Fill, amount > 0 && amount <= 20 ? amount : 1});
            break;
        default: break; // the default: removed
        }
        c.SetProperty(key, value, false);
    }

    void DesignerView::OnSizeAmountChanged(NumberBox const& sender, NumberBoxValueChangedEventArgs const& args)
    {
        const auto* item = InspectorOf(sender);
        if (!item || !m_controller || Ctl().building || std::isnan(args.NewValue()))
            return;
        auto& c            = Ctl();
        const auto& key    = item->Data().key;
        const Json current = c.ValueOf(c.ElementJson(c.selection), key);
        const auto size    = current.is_null() ? std::nullopt : C::ParseElementSize(current);
        if (!size || size->kind == C::ElementSize::Kind::Auto)
            return;
        auto changed  = *size;
        changed.value = std::max(size->kind == C::ElementSize::Kind::Fill ? 1.0 : 0.0, args.NewValue());
        c.SetProperty(key, C::ElementSizeToJson(changed), true);
    }

    void DesignerView::OnEdgeChanged(NumberBox const& sender, NumberBoxValueChangedEventArgs const& args)
    {
        const auto* item = InspectorOf(sender);
        if (!item || !m_controller || Ctl().building)
            return;
        auto& c            = Ctl();
        const auto& key    = item->Data().key;
        const Json current = c.ValueOf(c.ElementJson(c.selection), key);
        auto edges         = current.is_null() ? C::Edges{} : C::ParseElementEdges(current).value_or(C::Edges{});
        const double v     = std::isnan(args.NewValue()) ? 0 : std::max(0.0, args.NewValue());
        const auto side    = unbox_value_or<hstring>(sender.Tag(), L"");
        (side == L"left" ? edges.left : side == L"top" ? edges.top : side == L"right" ? edges.right : edges.bottom) = v;
        const bool none = edges == C::Edges{};
        c.SetProperty(key, none && current.is_null() ? Json() : C::ElementEdgesToJson(edges), true);
    }

    void DesignerView::OnColourChosen(IInspectable const& sender, SelectionChangedEventArgs const&)
    {
        const auto* item = InspectorOf(sender);
        const auto combo = sender.as<ComboBox>();
        if (!item || !m_controller || Ctl().building || combo.SelectedIndex() < 0)
            return;
        Ctl().SetColour(item->Data().key, std::wstring(unbox_value<hstring>(combo.SelectedItem())), false);
    }

    void DesignerView::OnColourTyped(ComboBox const& sender, ComboBoxTextSubmittedEventArgs const& args)
    {
        const auto* item = InspectorOf(sender);
        if (!item || !m_controller)
            return;
        args.Handled(true);
        Ctl().SetColour(item->Data().key, std::wstring(args.Text()), false);
    }

    void DesignerView::OnColourPicked(IInspectable const& sender, RoutedEventArgs const&)
    {
        // The picker is the first thing in the flyout's panel; the button's Tag is the key.
        const auto panel  = sender.as<FrameworkElement>().Parent().try_as<Panel>();
        const auto picker = panel ? panel.Children().GetAt(0).try_as<ColorPicker>() : nullptr;
        if (!picker || !m_controller)
            return;
        const auto key = ToUtf8(unbox_value_or<hstring>(sender.as<FrameworkElement>().Tag(), L""));
        for (const auto& popup : Media::VisualTreeHelper::GetOpenPopupsForXamlRoot(XamlRoot()))
            popup.IsOpen(false);
        Ctl().SetProperty(key, HexColor(picker.Color()), false);
    }

    void DesignerView::OnChooseFile(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (!m_controller || !InspectorOf(sender))
            return;
        auto& c         = Ctl();
        const auto file = UiLib::PickOpenFile(
            c.hwnd, Tr("designer.choosePicture", L"Choose a picture"),
            {{Tr("designer.pictures", L"Pictures"), L"*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.webp;*.ico"}});
        if (!file)
            return;
        std::string error;
        const auto reference =
            C::ImportAsset(C::Catalog(Engine::AppDataFolder()), C::CatalogKind::Layout, *file, &error);
        if (!reference)
        {
            c.ShowMessage(InfoBarSeverity::Warning, Tr("theme.fileCantBeUsed", L"That file can't be used"),
                          ToUtf16(error));
            return;
        }
        c.SetProperty("source", *reference, false);
    }

    void DesignerView::OnStyleChosen(IInspectable const& sender, SelectionChangedEventArgs const&)
    {
        const auto* item = InspectorOf(sender);
        const auto combo = sender.as<ComboBox>();
        if (!item || !m_controller || Ctl().building || combo.SelectedIndex() < 0)
            return;
        const auto sub = ToUtf8(unbox_value_or<hstring>(combo.Tag(), L""));
        Ctl().SetStateStyle(item->Data().key, sub, ToUtf8(unbox_value<hstring>(combo.SelectedItem())));
    }

    void DesignerView::OnStyleTyped(ComboBox const& sender, ComboBoxTextSubmittedEventArgs const& args)
    {
        const auto* item = InspectorOf(sender);
        if (!item || !m_controller)
            return;
        args.Handled(true);
        auto& c                = Ctl();
        const auto sub         = ToUtf8(unbox_value_or<hstring>(sender.Tag(), L""));
        const std::string spec = ToUtf8(std::wstring(args.Text()));
        if (!spec.empty() && !c.Resolve(spec))
        {
            c.ShowMessage(InfoBarSeverity::Warning, Tr("designer.notAColour", L"That isn't a colour"),
                          Tr("designer.notAColourHelp", L"Pick a theme colour from the list, or type #RRGGBB."));
            return;
        }
        c.SetStateStyle(item->Data().key, sub, spec.empty() ? Json() : Json(spec));
    }

    void DesignerView::OnStyleOpacity(NumberBox const& sender, NumberBoxValueChangedEventArgs const& args)
    {
        const auto* item = InspectorOf(sender);
        if (!item || !m_controller || Ctl().building)
            return;
        const double v = args.NewValue();
        Ctl().SetStateStyle(item->Data().key, "opacity",
                            std::isnan(v) ? Json() : Json(std::round(std::clamp(v, 0.0, 1.0) * 100) / 100));
    }

    void DesignerView::OnConditionChanged(IInspectable const& sender, SelectionChangedEventArgs const&)
    {
        const auto* item = InspectorOf(sender);
        if (!item || !m_controller || Ctl().building)
            return;
        auto& c            = Ctl();
        const auto combo   = sender.as<ComboBox>();
        const auto what    = unbox_value_or<hstring>(combo.Tag(), L"");
        const Json current = c.ValueOf(c.ElementJson(c.selection), "visible");
        const auto& fields = c.panelMode ? C::PanelFields() : C::TemplateFields();
        const auto& tests  = ConditionTests();
        std::string field  = current.is_object() ? current.value("field", std::string()) : std::string();
        std::string test   = "notEmpty";
        std::string value;
        for (const auto& [key, label] : tests)
        {
            if (current.is_object() && current.contains(key))
            {
                test = key;
                if (current[key].is_string())
                    value = current[key].get<std::string>();
            }
        }
        const int index = combo.SelectedIndex();
        if (index < 0)
            return;
        if (what == L"field")
        {
            if (index == 0)
            {
                c.SetProperty("visible", Json(), false); // always shown
                return;
            }
            field = std::string(fields[static_cast<std::size_t>(index - 1)]);
        }
        else
            test = tests[static_cast<std::size_t>(index)].first;
        if (field.empty())
            return;
        Json condition{{"field", field}};
        condition[test] = test == "empty" || test == "notEmpty" ? Json(true) : Json(value);
        c.SetProperty("visible", condition, false);
    }

    void DesignerView::OnConditionValue(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (!m_controller || Ctl().building)
            return;
        auto& c            = Ctl();
        const Json current = c.ValueOf(c.ElementJson(c.selection), "visible");
        if (!current.is_object() || !current.contains("field"))
            return;
        Json condition = current;
        for (const char* key : {"is", "isNot", "greater", "less"})
        {
            if (condition.contains(key))
                condition[key] = ToUtf8(std::wstring(sender.as<TextBox>().Text()));
        }
        c.SetProperty("visible", condition, true);
    }

    void DesignerView::OnAccessibleNameCommit(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_controller || Ctl().building)
            return;
        auto& c         = Ctl();
        const auto text = ToUtf8(std::wstring(AccessibleNameBox().Text()));
        if (text != c.card->Template().accessibleName)
            c.Edited(c.card->SetAccessibleName(text), true);
    }

    void DesignerView::OnApplyJson(IInspectable const&, RoutedEventArgs const&)
    {
        auto& c           = Ctl();
        const auto parsed = ::AltTabPlus::Settings::ParseJson(ToUtf8(std::wstring(JsonBox().Text())));
        if (!parsed.value)
        {
            c.ShowMessage(InfoBarSeverity::Warning, Tr("designer.notJson", L"That isn't valid JSON"),
                          ToUtf16(parsed.error));
            return;
        }
        c.Edited(c.Active().SetElement(c.selection, *parsed.value));
    }
}
