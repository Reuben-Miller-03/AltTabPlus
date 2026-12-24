#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"
#include "Layout.h"
#include "Theme.h"

namespace AltTabPlus::Customization
{
    // Layout format v2: a card is a tree of elements instead of a list of
    // fixed parts. Declarative only: what to show, where, bound to a fixed catalogue of fields,
    // shown under declarative conditions. Placed by a small stack/anchor solver (SolveTemplate),
    // all in C++; the overlay only draws the result.

    enum class ElementType
    {
        Text,      // a format string over fields: "{title}", "{appName} — {desktop.name}"
        Icon,      // the app's icon
        Thumbnail, // the live preview slot (or the icon when there's no preview)
        Badges,    // the row of state badges (pinned, admin, minimised, …)
        Hint,      // the hint-key label
        Shape,     // a filled rectangle: backgrounds, separators
        Stack,     // lays its children out in a row or column (or on top of each other)
        Button,    // runs a command on the entry: "window.close", …
        Image,     // a picture file (a logo, a decoration): "source", relative to the layout file
        // Panel templates only (`panel.template`): where the overlay's own controls go.
        Content,   // the cards (exactly one)
        Search,    // the search box, when the layout shows it
        Status,    // the "This monitor only" chip
        NoResults, // the "No windows match" message
    };

    enum class TemplateKind
    {
        Card,  // card.template: one per entry, bound to window fields
        Panel, // panel.template: the overlay around the cards, bound to panel fields
    };

    // A width or height: "auto" (the content's own size), DIPs, a percentage of the parent, or a
    // share of what's left in a stack ("fill" = "1*", "2*", …).
    struct ElementSize
    {
        enum class Kind
        {
            Auto,
            Dips,
            Percent,
            Fill,
        } kind                                    = Kind::Auto;
        double value                              = 0;
        bool operator==(const ElementSize&) const = default;
    };

    enum class ElementAlign // across a stack's direction
    {
        Start,
        Center,
        End,
        Stretch,
    };

    enum class StackDirection
    {
        Horizontal,
        Vertical,
        Layers, // children placed on top of each other by their anchor
    };

    enum class ElementAnchor // where a child of a layered parent goes
    {
        TopLeft,
        Top,
        TopRight,
        Left,
        Center,
        Right,
        BottomLeft,
        Bottom,
        BottomRight,
    };

    struct Edges
    {
        double left = 0, top = 0, right = 0, bottom = 0;
        bool operator==(const Edges&) const = default;
    };

    // A declarative test on a field: {"field": "state", "is": "minimized"}, combined with
    // "all"/"any"/"not". Evaluated in C++ when the view is built (Engine), never by the UI.
    struct ElementCondition
    {
        enum class Kind
        {
            Field,
            All,
            Any,
            Not,
        } kind = Kind::Field;
        std::string field;
        enum class Test
        {
            Is,
            IsNot,
            Empty,
            NotEmpty,
            Greater,
            Less,
        } test = Test::NotEmpty;
        std::string value;
        std::vector<ElementCondition> children;
        bool operator==(const ElementCondition&) const = default;
    };

    // Colours are theme tokens ("textSecondary", "{accent}@50" style specs are resolved by the
    // theme); a literal "#RRGGBB" is allowed and checked for contrast.
    struct ElementStyle
    {
        std::string color;
        std::string background;
        std::optional<double> opacity;
        std::optional<double> cornerRadius;
        bool operator==(const ElementStyle&) const = default;
    };

    struct TemplateElement
    {
        std::string id; // unique in the template; the designer and tests find elements by it
        ElementType type = ElementType::Stack;
        ElementSize width;
        ElementSize height;
        ElementAlign align   = ElementAlign::Center;   // in a stack, across its direction
        ElementAnchor anchor = ElementAnchor::TopLeft; // in a layered parent
        Edges margin;
        Edges padding;
        StackDirection direction = StackDirection::Layers; // how this element's children are placed
        double spacing           = 0;                      // between a stack's children

        std::string text;           // Text: format string
        std::string fallback;       // Text: shown when every field in it is empty
        std::string role = "title"; // Text: the theme's typography role (title, appName, search, hint)
        int lines        = 1;
        bool trimMiddle  = false; // "…" in the middle (paths) instead of at the end
        double size      = 0;     // Icon/Hint/Button: square size in DIPs (0 = the type's default)
        std::string command;      // Button
        std::string glyph;        // Button: a Segoe Fluent Icons code point, "E8BB"
        std::string tooltip;      // a format string, like text
        std::string source;       // Image: the file (absolute once the catalog has loaded the layout)

        ElementStyle style;
        std::map<std::string, ElementStyle> states; // "hover", "selected", "pressed", "focused"
        std::optional<ElementCondition> visible;
        std::string use; // a component's name; replaced by the component when the layout loads

        std::vector<TemplateElement> children;
        bool operator==(const TemplateElement&) const = default;
    };

    struct CardTemplate
    {
        TemplateKind kind = TemplateKind::Card;
        TemplateElement root;
        std::string accessibleName                 = "{title}, {appName}"; // what Narrator reads for a card
        bool operator==(const CardTemplate&) const = default;
    };

    // Hard caps, so a template can't make the switcher miss its budgets.
    inline constexpr int kMaxTemplateElements = 64;
    inline constexpr int kMaxTemplateDepth    = 6;

    // The fields text, tooltips and conditions can use.
    const std::vector<std::string_view>& TemplateFields();
    // The fields a panel template's text can use: count (entries shown), total (before search),
    // query, selection.title, selection.appName, layout.name.
    const std::vector<std::string_view>& PanelFields();
    // The fields named in a format string ("{appName} — {desktop.name}" → appName, desktop.name).
    std::vector<std::string> FieldsIn(std::string_view format);
    // Fills a format string. `value` returns a field's text ("" when empty or unknown); when every
    // field is empty the result is `fallback`.
    std::wstring FormatFields(std::string_view format, std::string_view fallback,
                              const std::function<std::wstring(std::string_view field)>& value);
    bool EvaluateCondition(const ElementCondition& condition,
                           const std::function<std::wstring(std::string_view field)>& value);

    // A size and edges in the file's forms: "auto", 24, "50%", "fill", "2*"; 8, [8, 4] or
    // [left, top, right, bottom]. nullopt when the value isn't one of them.
    std::optional<ElementSize> ParseElementSize(const Json& value);
    Json ElementSizeToJson(const ElementSize& size);
    std::optional<Edges> ParseElementEdges(const Json& value);
    Json ElementEdgesToJson(const Edges& edges);

    // Reading and writing `card.template`. Components (`{"use": "name"}`) are looked up in
    // `components` (name → element JSON), checked for cycles, and inlined.
    CardTemplate ParseCardTemplate(const Json& json, const std::string& path, std::vector<ValidationIssue>* issues,
                                   const std::map<std::string, Json>* components = nullptr,
                                   TemplateKind kind                             = TemplateKind::Card);
    Json CardTemplateToJson(const CardTemplate& card);
    // JSON Schema of `card.template`; it refers to "#/$defs/element" and "#/$defs/condition",
    // which CardTemplateDefs() provides for the schema's root.
    Json CardTemplateSchema();
    Json CardTemplateDefs();

    // Warnings for text whose typed "#RRGGBB" colour (or the typed background behind it) reads
    // below WCAG AA on this theme, normal and selected. Token-only pairs are the theme's business
    // (ResolveTheme checks them). `path` is the template's JSON pointer ("/card/template").
    std::vector<ValidationIssue> CheckTemplateContrast(const CardTemplate& card, const ResolvedTheme& theme,
                                                       const std::string& path);

    // Where each visible element goes in a card of `width` × `height` DIPs; `scale` shrinks
    // DIP sizes like LayoutGeometry::scale. Parents come before their children. Pure.
    struct PlacedElement
    {
        const TemplateElement* element = nullptr;
        Rect rect; // card coordinates
        int depth = 0;
    };
    using ConditionFn = std::function<bool(const ElementCondition&)>;
    std::vector<PlacedElement> SolveTemplate(const CardTemplate& card, const Typography& typography, double width,
                                             double height, double scale = 1.0, const ConditionFn& visible = {});

    // Panel templates (`panel.template`). The panel is solved twice: once for its own size around
    // cards of a given size (the overlay grows to fit), once to place everything in that size.
    // Panels have no conditions: their geometry is computed before any field has a value.
    struct PanelSlots
    {
        double contentWidth  = 0;
        double contentHeight = 0;
        double searchHeight  = 40;
        bool searchShown     = false;
    };
    // The panel's own size, never smaller than the cards it holds.
    std::pair<double, double> PanelSize(const CardTemplate& panel, const Typography& typography,
                                        const PanelSlots& slots);
    std::vector<PlacedElement> SolvePanel(const CardTemplate& panel, const Typography& typography, double width,
                                          double height, const PanelSlots& slots);
    // The panel template that places a v1 layout's search bar and content the same way.
    CardTemplate PanelFromV1(const LayoutDefinition& layout);

    // The v2 template that draws a v1 card the same way (ComputeCardContent), for opening a v1
    // layout in the designer and for checking that both agree. Element ids: icon, title, appName,
    // preview, badges, close, hint.
    CardTemplate TemplateFromV1(const LayoutDefinition& layout, const Typography& typography = {});
}
