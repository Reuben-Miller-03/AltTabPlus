#include "pch.h"

#include "DocumentEditorPage.xaml.h"
#if __has_include("DocumentEditorPage.g.cpp")
#include "DocumentEditorPage.g.cpp"
#endif
#if __has_include("EditorField.g.cpp")
#include "EditorField.g.cpp"
#endif
#if __has_include("EditorFieldTemplateSelector.g.cpp")
#include "EditorFieldTemplateSelector.g.cpp"
#endif
#if __has_include("EditorSection.g.cpp")
#include "EditorSection.g.cpp"
#endif
#if __has_include("PartChoice.g.cpp")
#include "PartChoice.g.cpp"
#endif

#include <algorithm>
#include <chrono>
#include <cmath>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Customization/CardContent.h"
#include "AltTabPlus.Customization/Layout.h"
#include "AltTabPlus.Customization/Library.h"
#include "AltTabPlus.Customization/Theme.h"
#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Engine/Appearance.h"
#include "AltTabPlus.Engine/EngineCore.h"
#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Settings/SettingsEditor.h"
#include "FileDialogs.h"
#include "PackageDialogs.h"
#include "ScreenColorPicker.h"
#include "SettingsUi.h"
#include "SwitcherPreview.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using Windows::Foundation::IInspectable;
namespace Customization = ::AltTabPlus::Customization;
namespace Engine        = ::AltTabPlus::Engine;
namespace UiLib         = ::AltTabPlus::UI;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::ToUtf8;
using ::AltTabPlus::Common::Tr;
using ::AltTabPlus::Common::Localization::Format;
using Json = ::AltTabPlus::Settings::Json;

namespace winrt::AltTabPlus_UI::implementation
{
    namespace
    {
        // A choice the file doesn't set (a layout without a background, say) would show an empty
        // box: offer "Not set" first and select it. Its value is "", which OnChoiceChanged turns
        // into a reset.
        template <typename Fields> void AddNotSetChoice(Fields& field, const Json& current)
        {
            if (current.is_string())
                return;
            field.choices.Append(box_value(hstring(Tr("editor.notSet", L"Not set"))));
            field.values.push_back(std::string());
            field.selectedIndex = 0;
        }

        // Small enough to keep in view while the fields scroll.
        constexpr double kPreviewWidth = 380;

        // "overlayBackground" → "Switcher background": the files say overlay, people don't.
        std::wstring ColourName(const std::string& token)
        {
            std::wstring name = UiLib::PrettyName(token);
            if (name.starts_with(L"Overlay "))
                name = L"Switcher " + name.substr(8);
            return name;
        }

        FieldVector NewList()
        {
            return single_threaded_observable_vector<IInspectable>();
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

        // The field a control belongs to, from its DataContext (templates) or Tag (the pointer).
        EditorField* FieldOf(IInspectable const& sender)
        {
            if (const auto field = sender.as<FrameworkElement>().DataContext().try_as<AltTabPlus_UI::EditorField>())
                return get_self<EditorField>(field);
            return nullptr;
        }

        std::string PointerOf(IInspectable const& sender)
        {
            return ToUtf8(unbox_value_or<hstring>(sender.as<FrameworkElement>().Tag(), L""));
        }

        // What a background file's extension makes it.
        std::string BackgroundKind(const std::filesystem::path& file)
        {
            std::wstring extension = file.extension().wstring();
            for (auto& c : extension)
                c = static_cast<wchar_t>(towlower(c));
            return extension == L".mp4" || extension == L".webm"   ? "video"
                   : extension == L".gif" || extension == L".webp" ? "animatedImage"
                                                                   : "image";
        }

        // Closes the colour flyout before the page is built again under it.
        void CloseFlyouts(const XamlRoot& root)
        {
            if (!root)
                return;
            for (const auto& popup : Media::VisualTreeHelper::GetOpenPopupsForXamlRoot(root))
                popup.IsOpen(false);
        }
    }

    hstring EditorField::Pointer() const
    {
        return hstring(ToUtf16(m_fields.pointer));
    }

    DataTemplate EditorFieldTemplateSelector::SelectTemplateCore(IInspectable const& item)
    {
        const auto field = item.try_as<AltTabPlus_UI::EditorField>();
        if (!field)
            return nullptr;
        const auto kind = field.Kind();
        if (kind == L"colour")
            return m_colour;
        if (kind == L"choice")
            return m_choice;
        if (kind == L"slider")
            return m_slider;
        if (kind == L"toggle")
            return m_toggle;
        if (kind == L"file")
            return m_file;
        if (kind == L"parts")
            return m_parts;
        return m_text;
    }

    DataTemplate EditorFieldTemplateSelector::SelectTemplateCore(IInspectable const& item, DependencyObject const&)
    {
        return SelectTemplateCore(item);
    }

    void DocumentEditorPage::Attach(UiLib::SettingsHost& host, Customization::CatalogKind kind, ShowPreview show)
    {
        m_show = std::move(show);
        m_host = &host;
        m_kind = kind;
        const Customization::Catalog catalog(Engine::AppDataFolder());
        m_editor = std::make_unique<Customization::DocumentEditor>(
            catalog, kind, host.Editor().Values().GetString(IsTheme() ? "appearance.theme" : "appearance.layout"));
        Fill();
    }

    void DocumentEditorPage::Fill()
    {
        auto& editor = *m_editor;
        const Customization::Catalog catalog(Engine::AppDataFolder());
        const auto name = ToUtf16(catalog.DisplayName(m_kind, editor.Name()));
        if (editor.IsBuiltIn())
            Note().Text(Format(Tr("editor.builtInNote", L"Changing anything makes your own copy of “{0}”."), {name}));
        else
            Note().Text(Format(Tr("editor.userNote", L"Changes are saved to “{0}”."), {name}));
        ArrangeButton().Visibility(!IsTheme() && editor.Layout().arrangement == Customization::Arrangement::Canvas
                                       ? Visibility::Visible
                                       : Visibility::Collapsed);
        ShowPreviews();

        std::vector<IInspectable> sections;
        for (auto& section : IsTheme() ? ThemeSections() : LayoutSections())
            sections.push_back(section);
        m_list = UiLib::GradualList::Show(SectionList(), std::move(sections), 1);
    }

    // The switcher with this theme or layout and the current other one,
    // and the theme's readability problems in either mode.
    void DocumentEditorPage::ShowPreviews()
    {
        auto& editor       = *m_editor;
        const auto& values = m_host->Editor().Values();
        const Customization::Catalog catalog(Engine::AppDataFolder());
        const auto system = Customization::QuerySystemColors();
        const auto mode   = values.GetString("appearance.colorMode");
        const bool dark   = mode == "system" ? Engine::AppsUseDarkMode() : mode == "dark";
        if (IsTheme())
        {
            m_show(UiLib::SwitcherPreview(catalog.LoadLayout(values.GetString("appearance.layout")),
                                          Customization::ResolveTheme(editor.Theme(), dark, system), kPreviewWidth));
            std::vector<std::wstring> warnings;
            for (const bool darkMode : {false, true})
            {
                for (const auto& issue : editor.Check(darkMode, system))
                {
                    std::wstring text = ToUtf16(issue.message);
                    if (std::find(warnings.begin(), warnings.end(), text) == warnings.end())
                        warnings.push_back(std::move(text));
                }
            }
            std::wstring message;
            for (std::size_t i = 0; i < warnings.size() && i < 4; ++i)
                message += (i ? L"\n" : L"") + warnings[i];
            Warnings().Message(message);
            Warnings().IsOpen(!warnings.empty());
        }
        else
        {
            const auto layout = editor.Layout();
            m_show(UiLib::SwitcherPreview(
                layout,
                Customization::ResolveTheme(catalog.LoadTheme(values.GetString("appearance.theme")), dark, system),
                kPreviewWidth));
            Warnings().IsOpen(false);
        }
    }

    std::vector<AltTabPlus_UI::EditorSection> DocumentEditorPage::ThemeSections()
    {
        auto& editor = *m_editor;
        std::vector<AltTabPlus_UI::EditorSection> sections;
        FieldVector fields{nullptr};
        const auto section = [&](const std::wstring& title, const std::wstring& note = {})
        {
            fields = NewList();
            sections.push_back(make<EditorSection>(title, note, fields));
        };
        const auto base = [&](const std::string& pointer, const wchar_t* kind, const std::wstring& title)
        {
            EditorField::Fields field;
            field.pointer   = pointer;
            field.kind      = kind;
            field.title     = title;
            field.canReset  = editor.IsOwn(pointer);
            field.resetName = Format(Tr("editor.resetNamed", L"Reset {0}"), {title});
            if (!Customization::IsThemeFieldUsed(pointer))
                field.note = Tr("theme.notUsedYet", L"Not used yet");
            return field;
        };
        const auto add    = [&](EditorField::Fields field) { fields.Append(make<EditorField>(std::move(field))); };
        const auto choice = [&](const std::wstring& title, const std::string& pointer, std::vector<std::string> values)
        {
            auto field         = base(pointer, L"choice", title);
            const auto current = editor.Value(pointer);
            field.choices      = NewList();
            AddNotSetChoice(field, current);
            for (std::size_t i = 0; i < values.size(); ++i)
            {
                field.choices.Append(box_value(UiLib::PrettyName(values[i])));
                if (current.is_string() && current.get<std::string>() == values[i])
                    field.selectedIndex = static_cast<int>(field.values.size() + i);
            }
            field.values.insert(field.values.end(), values.begin(), values.end());
            add(std::move(field));
        };
        const auto slider =
            [&](const std::wstring& title, const std::string& pointer, double minimum, double maximum, double step)
        {
            auto field         = base(pointer, L"slider", title);
            const auto current = editor.Value(pointer);
            field.minimum      = minimum;
            field.maximum      = maximum;
            field.step         = step;
            field.whole        = step >= 1;
            field.value        = std::clamp(current.is_number() ? current.get<double>() : minimum, minimum, maximum);
            add(std::move(field));
        };
        const auto text = [&](const std::wstring& title, const std::string& pointer, const wchar_t* kind,
                              std::wstring value, const std::wstring& note)
        {
            auto field = base(pointer, kind, title);
            field.text = std::move(value);
            if (!note.empty())
                field.note = field.note.empty() ? note : note + L" · " + field.note;
            add(std::move(field));
        };
        const auto file = [&](const std::string& pointer)
        {
            const auto current = editor.Value(pointer);
            auto field         = base(pointer, L"file", Tr("settings2.backgroundFile", L"Picture or video"));
            field.note = current.is_string() ? ToUtf16(current.get<std::string>()) : Tr("theme.noFile", L"None chosen");
            add(std::move(field));
        };

        section(Tr("settings.colours", L"Colours"),
                Tr("settings3.clickAColourToChange", L"Click a colour to change it."));
        const auto mode = m_host->Editor().Values().GetString("appearance.colorMode");
        const auto resolved =
            Customization::ResolveTheme(editor.Theme(), mode == "system" ? Engine::AppsUseDarkMode() : mode == "dark",
                                        Customization::QuerySystemColors());
        for (const auto token : Customization::AllColorTokens())
        {
            // A theme can give light and dark mode a colour each, over the one for both: change the
            // one that shows.
            std::string pointer    = "/colors/" + std::string(token);
            const std::string mine = (resolved.dark ? "/dark" : "/light") + pointer;
            if (editor.Value(mine).is_string())
                pointer = mine;
            const auto color = resolved.Get(token);
            auto field       = base(pointer, L"colour", ColourName(std::string(token)));
            field.color      = Windows::UI::Color{color.a, color.r, color.g, color.b};
            field.text       = ToUtf16(HexColor(field.color));
            const auto spec  = editor.Value(pointer);
            if (spec.is_string())
                field.note = field.note.empty() ? ToUtf16(spec.get<std::string>())
                                                : ToUtf16(spec.get<std::string>()) + L" · " + field.note;
            add(std::move(field));
        }

        section(Tr("settings.backdrop", L"Backdrop"),
                Tr("theme.backdropNote", L"None shows only the cards, with the desktop behind them. Transparent also "
                                         L"shows the desktop, darkened by the tint."));
        choice(Tr("settings2.material", L"Material"), "/backdrop/type",
               {"mica", "micaAlt", "acrylic", "solid", "transparent", "none", "image"});
        slider(Tr("settings2.tintStrength", L"Tint strength"), "/backdrop/tintOpacity", 0, 1, 0.05);

        // A picture, video or gradient behind the cards.
        section(Tr("settings.background", L"Background"),
                Tr("theme.backgroundNote",
                   L"Shown behind the cards. Videos and animations play only while the "
                   L"switcher is open, and show a still with reduced motion or battery saver."));
        choice(Tr("settings2.backgroundKind", L"Kind"), "/background/kind",
               {"none", "image", "animatedImage", "video", "gradient"});
        file("/background/source");
        choice(Tr("settings2.backgroundFit", L"Fit"), "/background/fit", {"fill", "fit", "tile", "center", "stretch"});
        slider(Tr("settings2.backgroundOpacity", L"Opacity"), "/background/opacity", 0, 1, 0.05);
        slider(Tr("settings2.backgroundBlur", L"Blur (still pictures)"), "/background/blur", 0, 64, 1);
        slider(Tr("settings2.backgroundTint", L"Darken or tint"), "/background/tintOpacity", 0, 1, 0.05);
        choice(Tr("settings2.backgroundScrim", L"Keep text readable"), "/background/scrim", {"none", "auto"});
        choice(Tr("settings2.gradientShape", L"Gradient"), "/background/gradient", {"linear", "radial"});
        slider(Tr("settings2.gradientAngle", L"Gradient angle"), "/background/angle", 0, 360, 5);
        {
            // Any colours the theme accepts ("#203040, system:accent").
            const auto current = editor.Value("/background/stops");
            std::wstring stops;
            if (current.is_array())
            {
                for (const auto& stop : current)
                {
                    std::string color;
                    if (stop.is_string())
                        color = stop.get<std::string>();
                    else if (stop.is_object())
                        color = stop.value("color", std::string());
                    stops += (stops.empty() ? L"" : L", ") + ToUtf16(color);
                }
            }
            text(Tr("settings2.gradientColours", L"Gradient colours"), "/background/stops", L"stops", stops,
                 Tr("theme.gradientColoursNote", L"Two or more, separated by commas"));
        }

        section(Tr("settings.shape", L"Shape"));
        slider(Tr("settings2.windowCorners", L"Window corners"), "/shape/overlayRadius", 0, 32, 1);
        slider(Tr("settings2.cardCorners", L"Card corners"), "/shape/cardRadius", 0, 32, 1);
        slider(Tr("settings2.borderThickness", L"Border thickness"), "/shape/borderThickness", 0, 4, 1);
        slider(Tr("settings2.shadow", L"Shadow"), "/shape/shadowDepth", 0, 64, 1);
        slider(Tr("settings2.focusThickness", L"Focus ring"), "/shape/focusThickness", 0, 6, 1);
        slider(Tr("settings2.spacing", L"Spacing"), "/shape/spacingScale", 0.5, 2, 0.05);

        section(Tr("settings.text", L"Text"));
        {
            const auto current = editor.Value("/typography/fontFamily");
            text(Tr("settings.font", L"Font"), "/typography/fontFamily", L"text",
                 current.is_string() ? ToUtf16(current.get<std::string>()) : L"",
                 Tr("settings3.anyInstalledFontEG", L"Any installed font, e.g. Segoe UI Variable"));
        }
        slider(Tr("settings2.titleSize", L"Title size"), "/typography/title/size", 8, 32, 1);
        slider(Tr("settings2.appNameSize", L"App name size"), "/typography/appName/size", 8, 32, 1);
        choice(Tr("settings2.iconStyle", L"Icons"), "/iconStyle", {"app", "monochrome"});

        section(Tr("settings.motion", L"Motion"));
        choice(Tr("settings2.openingAnimation", L"Opening animation"), "/motion/open",
               {"none", "fade", "scale", "slide"});
        choice(Tr("settings2.closingAnimation", L"Closing animation"), "/motion/close",
               {"none", "fade", "scale", "slide"});
        slider(Tr("settings2.animationLengthMs", L"Animation length (ms)"), "/motion/durationMs", 0, 600, 10);
        choice(Tr("settings2.selectionEffect", L"Selection effect"), "/motion/selection",
               {"none", "slide", "grow", "glow"});
        choice(Tr("settings2.hoverEffect", L"Hover effect"), "/motion/hover", {"tint", "lift", "none"});
        {
            auto field =
                base("/motion/animateSelection", L"toggle", Tr("settings2.animateSelection", L"Animate the selection"));
            const auto current = editor.Value("/motion/animateSelection");
            field.isOn         = !current.is_boolean() || current.get<bool>();
            add(std::move(field));
        }
        slider(Tr("settings2.springStiffness", L"Slide springiness"), "/motion/springStiffness", 50, 1000, 10);
        return sections;
    }

    // A form generated from the layout schema: allowed values become drop-downs, true/false
    // switches, ranged numbers sliders, sizes text boxes and the card's parts check boxes.
    std::vector<AltTabPlus_UI::EditorSection> DocumentEditorPage::LayoutSections()
    {
        auto& editor = *m_editor;
        std::vector<AltTabPlus_UI::EditorSection> sections;
        FieldVector fields{nullptr};
        const auto section = [&](const std::wstring& title, const std::wstring& note = {})
        {
            fields = NewList();
            sections.push_back(make<EditorSection>(title, note, fields));
        };
        const auto field = [&](const std::string& pointer, const std::string& key, const Json& spec)
        {
            const auto current = editor.Value(pointer);
            EditorField::Fields item;
            item.pointer = pointer;
            item.title   = UiLib::PrettyName(key);
            item.note =
                spec.contains("description") ? Tr("note." + key, ToUtf16(spec["description"].get<std::string>())) : L"";
            item.canReset   = editor.IsOwn(pointer);
            item.resetName  = Format(Tr("editor.resetNamed", L"Reset {0}"), {item.title});
            const auto type = spec.value("type", "");
            if (spec.contains("enum"))
            {
                item.kind    = L"choice";
                item.choices = NewList();
                AddNotSetChoice(item, current);
                for (const auto& value : spec["enum"])
                {
                    const auto text = value.get<std::string>();
                    if (current.is_string() && current.get<std::string>() == text)
                        item.selectedIndex = static_cast<int>(item.values.size());
                    item.values.push_back(text);
                    item.choices.Append(box_value(UiLib::PrettyName(text)));
                }
            }
            else if (type == "boolean")
            {
                item.kind = L"toggle";
                item.isOn = current.is_boolean() && current.get<bool>();
            }
            else if (spec.contains("minimum") && spec.contains("maximum"))
            {
                item.kind    = L"slider";
                item.whole   = type == "integer";
                item.minimum = spec["minimum"].get<double>();
                item.maximum = std::min(spec["maximum"].get<double>(), item.whole ? 2000.0 : 1000.0);
                item.step    = item.whole || item.maximum - item.minimum > 20 ? 1 : 0.05;
                item.value =
                    std::clamp(current.is_number() ? current.get<double>() : item.minimum, item.minimum, item.maximum);
            }
            else if (type == "array" && spec.contains("items") && spec["items"].contains("enum"))
            {
                // The card's parts, in the order they're listed.
                item.kind  = L"parts";
                item.parts = NewList();
                for (const auto& part : spec["items"]["enum"])
                {
                    const auto name = part.get<std::string>();
                    bool on         = false;
                    if (current.is_array())
                        on = std::find(current.begin(), current.end(), Json(name)) != current.end();
                    item.parts.Append(make<PartChoice>(ToUtf16(pointer), ToUtf16(name), UiLib::PrettyName(name), on));
                }
            }
            else
            {
                // Text, and sizes that may be DIPs or a percentage ("900" or "80%").
                // Only a field that takes a number is a size; others ("auto" or a colour) are text.
                bool size = false;
                if (spec.contains("anyOf"))
                {
                    for (const auto& option : spec["anyOf"])
                        size = size || option.value("type", "") == "number" || option.value("type", "") == "integer";
                }
                item.kind = size ? L"size" : L"text";
                item.text = current.is_string()   ? ToUtf16(current.get<std::string>())
                            : current.is_number() ? ToUtf16(current.dump())
                                                  : L"";
            }
            fields.Append(make<EditorField>(std::move(item)));
        };

        const Json schema      = Customization::LayoutJsonSchema();
        const auto& properties = schema["properties"];
        section(Tr("settings.arrangement", L"Arrangement"));
        for (const char* key : {"arrangement", "groupBy", "sectionHeaderHeight"})
        {
            if (properties.contains(key))
                field(std::string("/") + key, key, properties[key]);
        }
        struct Section
        {
            const char* key;
            const char* id;
            const wchar_t* title;
        };
        static constexpr Section kSections[] = {{"card", "layout.section.card", L"Cards"},
                                                {"placement", "layout.section.placement", L"Placement and size"},
                                                {"search", "layout.section.search", L"Search box"},
                                                {"behaviour", "layout.section.behaviour", L"Behaviour"},
                                                {"previews", "layout.section.previews", L"Previews"},
                                                {"filmstrip", "layout.section.filmstrip", L"Filmstrip"},
                                                {"canvas", "layout.section.canvas", L"Canvas"},
                                                {"carousel", "layout.section.carousel", L"Carousel"}};
        for (const auto& [key, id, title] : kSections)
        {
            if (!properties.contains(key) || !properties[key].contains("properties"))
                continue;
            section(Tr(id, title));
            const auto& children = properties[key]["properties"];
            for (auto it = children.begin(); it != children.end(); ++it)
                field(std::string("/") + key + "/" + it.key(), it.key(), it.value());
        }

        // Its own background, replacing the theme's for this layout.
        if (properties.contains("background") && properties["background"].contains("properties"))
        {
            section(Tr("layout.section.background", L"Background"),
                    Tr("layout.backgroundNote", L"Replaces the theme's background while this layout is used."));
            const auto& background = properties["background"]["properties"];
            for (const char* key : {"kind", "fit", "opacity", "blur", "tintOpacity", "scrim", "gradient", "angle"})
            {
                if (background.contains(key))
                    field(std::string("/background/") + key, key, background[key]);
            }
            const auto current = editor.Value("/background/source");
            EditorField::Fields source;
            source.pointer = "/background/source";
            source.kind    = L"file";
            source.title   = Tr("settings2.backgroundFile", L"Picture or video");
            source.note =
                current.is_string() ? ToUtf16(current.get<std::string>()) : Tr("theme.noFile", L"None chosen");
            source.canReset  = editor.IsOwn(source.pointer);
            source.resetName = Format(Tr("editor.resetNamed", L"Reset {0}"), {source.title});
            fields.Append(make<EditorField>(std::move(source)));
        }
        return sections;
    }

    void DocumentEditorPage::Change(const std::string& pointer, Json value, bool redraw)
    {
        if (!m_editor || m_editor->Value(pointer) == value)
            return; // a control being filled, or nothing changed
        if (const auto problem = m_editor->Set(pointer, std::move(value)))
        {
            m_host->Notify(false, Tr("settings3.thatValueCanTBe", L"That value can't be used"), ToUtf16(*problem));
            return;
        }
        if (redraw)
        {
            Save(true);
            return;
        }
        // Sliders and text: save after a short pause, without rebuilding the page under the mouse.
        if (!m_timer)
        {
            m_timer = DispatcherQueue().CreateTimer();
            m_timer.Interval(std::chrono::milliseconds(350));
            m_timer.IsRepeating(false);
            m_timer.Tick(
                [weak = get_weak()](auto&&, auto&&)
                {
                    if (const auto self = weak.get())
                        self->Save(false);
                });
        }
        m_pending = true;
        m_timer.Stop();
        m_timer.Start();
    }

    void DocumentEditorPage::Save(bool redraw)
    {
        m_pending = false;
        if (m_timer)
            m_timer.Stop();
        if (!m_editor || !m_host)
            return;
        const bool wasBuiltIn = m_editor->IsBuiltIn();
        std::string error;
        const auto saved = m_editor->Save(&error);
        if (!saved)
        {
            m_host->Notify(false,
                           IsTheme() ? Tr("settings3.theThemeCouldnTBe", L"The theme couldn't be saved")
                                     : Tr("settings3.theLayoutCouldnTBe", L"The layout couldn't be saved"),
                           ToUtf16(error));
            return;
        }
        const std::string key = IsTheme() ? "appearance.theme" : "appearance.layout";
        if (m_host->Editor().Values().GetString(key) != *saved)
            m_host->SetSetting(key, *saved);
        // A new "-custom" copy changes the headings and every Reset link.
        if (redraw || wasBuiltIn)
            m_host->RedrawPage();
        else
            ShowPreviews();
    }

    void DocumentEditorPage::OnReset(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (!m_editor)
            return;
        m_editor->Reset(PointerOf(sender));
        Save(true);
    }

    void DocumentEditorPage::OnColourApply(IInspectable const& sender, RoutedEventArgs const&)
    {
        // The picker is the first thing in the flyout's panel.
        const auto panel  = sender.as<FrameworkElement>().Parent().try_as<Panel>();
        const auto picker = panel ? panel.Children().GetAt(0).try_as<ColorPicker>() : nullptr;
        if (!picker)
            return;
        const auto pointer = PointerOf(sender);
        CloseFlyouts(XamlRoot());
        Change(pointer, HexColor(picker.Color()), true);
    }

    void DocumentEditorPage::OnColourPick(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto pointer = PointerOf(sender);
        CloseFlyouts(XamlRoot());
        if (const auto picked = UiLib::PickScreenColor(m_host->Hwnd()))
        {
            const Windows::UI::Color color{255, GetRValue(*picked), GetGValue(*picked), GetBValue(*picked)};
            Change(pointer, HexColor(color), true);
        }
    }

    void DocumentEditorPage::OnChoiceChanged(IInspectable const& sender, SelectionChangedEventArgs const&)
    {
        const auto* field = FieldOf(sender);
        const int index   = sender.as<ComboBox>().SelectedIndex();
        if (!field || index < 0 || static_cast<std::size_t>(index) >= field->Data().values.size())
            return;
        const auto& value = field->Data().values[static_cast<std::size_t>(index)];
        if (value.empty())
        {
            // "Not set": back to what the file inherits (nothing to do while the box is filled).
            if (m_editor && !m_editor->Value(field->Data().pointer).is_null())
            {
                m_editor->Reset(field->Data().pointer);
                Save(true);
            }
            return;
        }
        Change(field->Data().pointer, value, true);
    }

    void DocumentEditorPage::OnSliderChanged(IInspectable const& sender,
                                             Primitives::RangeBaseValueChangedEventArgs const& args)
    {
        const auto* field = FieldOf(sender);
        if (!field || !m_editor)
            return;
        const auto& data   = field->Data();
        const auto current = m_editor->Value(data.pointer);
        // The slider reporting the value it was given (clamped to its range) isn't a change.
        const double shown =
            std::clamp(current.is_number() ? current.get<double>() : data.minimum, data.minimum, data.maximum);
        if (std::abs(args.NewValue() - shown) < 0.001)
            return;
        if (data.whole)
            Change(data.pointer, static_cast<int>(std::lround(args.NewValue())), false);
        else
            Change(data.pointer, std::round(args.NewValue() * 100) / 100, false);
    }

    void DocumentEditorPage::OnToggled(IInspectable const& sender, RoutedEventArgs const&)
    {
        if (const auto* field = FieldOf(sender))
            Change(field->Data().pointer, sender.as<ToggleSwitch>().IsOn(), IsTheme());
    }

    void DocumentEditorPage::OnPartChanged(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto part = sender.as<FrameworkElement>().DataContext().try_as<AltTabPlus_UI::PartChoice>();
        if (!part || !m_editor)
            return;
        const auto pointer = ToUtf8(part.Pointer());
        const auto name    = ToUtf8(part.Name());
        const bool on      = sender.as<CheckBox>().IsChecked().Value();
        const auto current = m_editor->Value(pointer);
        Json list          = Json::array();
        if (current.is_array())
        {
            for (const auto& item : current)
            {
                if (item != Json(name))
                    list.push_back(item);
            }
        }
        if (on)
            list.push_back(name);
        // Unchanged when only the order would differ (a box being filled with its value).
        if (current.is_array() && (std::find(current.begin(), current.end(), Json(name)) != current.end()) == on)
            return;
        Change(pointer, list, true);
    }

    void DocumentEditorPage::OnTextChanged(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto* field = FieldOf(sender);
        if (!field)
            return;
        const auto& data        = field->Data();
        const std::string value = ToUtf8(sender.as<TextBox>().Text());
        if (data.kind == L"stops")
        {
            Json list         = Json::array();
            std::size_t start = 0;
            while (start <= value.size())
            {
                const auto end = std::min(value.find(',', start), value.size());
                auto part      = value.substr(start, end - start);
                part.erase(0, part.find_first_not_of(' '));
                part.erase(part.find_last_not_of(' ') + 1);
                if (!part.empty())
                    list.push_back(part);
                start = end + 1;
            }
            // The text shows the colours only; keep the file's form when they're the same.
            if (list.size() >= 2 && ToUtf16(value) != data.text)
                Change(data.pointer, list, false);
            return;
        }
        if (data.kind == L"size" && !value.empty() && value.back() != '%')
        {
            try
            {
                Change(data.pointer, std::stod(value), false);
            }
            catch (...)
            {
                m_host->Notify(false, Tr("settings3.thatSizeCanTBe", L"That size can't be used"),
                               Tr("settings3.useANumberLike900", L"Use a number like 900 or a percentage like 80%"));
            }
            return;
        }
        Change(data.pointer, value, false);
    }

    void DocumentEditorPage::OnChooseFile(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto pointer = PointerOf(sender);
        const auto source =
            UiLib::PickOpenFile(m_host->Hwnd(), Tr("theme.chooseBackgroundFile", L"Choose background file"),
                                {{Tr("theme.picturesAndVideos", L"Pictures and videos"),
                                  L"*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.webp;*.ico;*.mp4;*.webm"}});
        if (!source || !m_editor)
            return;
        const Customization::Catalog catalog(Engine::AppDataFolder());
        std::string error;
        const auto reference = Customization::ImportAsset(catalog, m_kind, *source, &error);
        if (!reference)
        {
            m_host->Notify(false, Tr("theme.fileCantBeUsed", L"That file can't be used"), ToUtf16(error));
            return;
        }
        // The kind follows the file.
        m_editor->Set("/background/kind", BackgroundKind(*source));
        if (m_editor->Value(pointer) == Json(*reference))
            Save(true); // the same file again, but the kind may have changed
        else
            Change(pointer, *reference, true);
    }

    void DocumentEditorPage::OnSaveAsPackage(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_editor)
            return;
        // The theme and layout in use, unless they're built in.
        const auto& values = m_host->Editor().Values();
        UiLib::PackageSelection selection;
        const auto theme  = IsTheme() ? m_editor->Name() : values.GetString("appearance.theme");
        const auto layout = IsTheme() ? values.GetString("appearance.layout") : m_editor->Name();
        if (!Customization::Catalog::IsBuiltIn(Customization::CatalogKind::Theme, theme))
            selection.themes.push_back(theme);
        if (!Customization::Catalog::IsBuiltIn(Customization::CatalogKind::Layout, layout))
            selection.layouts.push_back(layout);
        UiLib::SaveAsPackage(m_host->Root(), m_host->Hwnd(), selection,
                             [host = m_host](bool ok, const std::wstring& title, const std::wstring& message)
                             { host->Notify(ok, title, message); });
    }

    void DocumentEditorPage::OnArrange(IInspectable const&, RoutedEventArgs const&)
    {
        if (const auto engine = m_host->SwitcherEngine())
            engine->PostCommand(::AltTabPlus::Input::CommandIds::OpenSticky);
    }

    // Leaving the page: a change still waiting for its pause is saved, without redrawing a page
    // that is going away.
    void DocumentEditorPage::OnUnloaded(IInspectable const&, RoutedEventArgs const&)
    {
        if (!m_pending || !m_editor || !m_host)
            return;
        m_pending = false;
        if (m_timer)
            m_timer.Stop();
        std::string error;
        if (const auto saved = m_editor->Save(&error))
        {
            const std::string key = IsTheme() ? "appearance.theme" : "appearance.layout";
            if (m_host->Editor().Values().GetString(key) != *saved)
                m_host->SetSetting(key, *saved);
        }
    }
}
