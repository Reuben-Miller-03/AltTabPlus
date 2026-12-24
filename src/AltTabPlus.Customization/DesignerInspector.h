#pragma once

#include <optional>
#include <string>
#include <vector>

#include "CardTemplate.h"

namespace AltTabPlus::Customization
{
    // What the layout designer's property panel shows for an element:
    // only the properties that do something for this element where it sits,
    // in groups, each with the kind of control that edits it. Every property in the file stays
    // reachable: what isn't listed here is in the element's JSON, which the panel also edits.
    // Pure.

    enum class PropertyGroup
    {
        Content,    // what it shows: text, field, picture, command
        Layout,     // size, position, spacing, how it places its children
        Look,       // colours, opacity, corners
        States,     // looks while hovered, selected, pressed, focused (cards only)
        Visibility, // shown only when a condition holds (cards only)
        Advanced,   // id, tooltip
    };

    enum class PropertyEditor
    {
        Text,      // plain text
        Format,    // text with {fields}
        Number,    // a number from `minimum` to `maximum`
        Integer,   // a whole number from `minimum` to `maximum`
        Choice,    // one of `choices` (the file's values), or the default
        Toggle,    // on or off
        Size,      // auto, DIPs, a percentage or a share of what's left ("auto", 24, "50%", "fill")
        Edges,     // left, top, right and bottom
        Colour,    // a theme colour or "#RRGGBB"
        Glyph,     // a Segoe Fluent Icons code point ("E8BB")
        File,      // a picture file
        Style,     // a state's colours, opacity and corners (key "states.<state>")
        Condition, // when the element is shown
    };

    struct InspectorProperty
    {
        // The key in the element's JSON ("width", "trim"), "style.<key>" for a key of its style,
        // or "states.<state>" for a whole state.
        std::string key;
        PropertyGroup group   = PropertyGroup::Advanced;
        PropertyEditor editor = PropertyEditor::Text;
        std::vector<std::string> choices; // Choice: the values as written in the file
        double minimum = 0;
        double maximum = 0;
    };

    // The properties to show for `element`, in display order. `parent` is the element holding it
    // (null for the root): an element in a row or column is aligned across it, one in a layered
    // parent is anchored, and the root has neither and no margins.
    std::vector<InspectorProperty> InspectorProperties(const TemplateElement& element, const TemplateElement* parent,
                                                       TemplateKind kind);

    // The groups in display order, and whether a group starts open (the rarer ones start closed).
    const std::vector<PropertyGroup>& PropertyGroups();
    bool GroupStartsOpen(PropertyGroup group);

    // ---- Picking on the canvas -------------------------------------------------------------

    // What's drawn on the canvas: an element's path and where it is, parents before children
    // (SolveTemplate's order).
    struct CanvasItem
    {
        std::vector<std::size_t> path;
        Rect rect;
    };
    // The items under (x, y), innermost first: what a click there could mean.
    std::vector<std::size_t> ItemsAt(const std::vector<CanvasItem>& items, double x, double y);
    // What a click at a point selects: the innermost item there, or, when the current selection is
    // already one of the items there, the next one out (so clicking again reaches the elements
    // underneath, then wraps back to the innermost). Index into `items`; nullopt for empty space.
    std::optional<std::size_t> PickAt(const std::vector<CanvasItem>& items, double x, double y,
                                      const std::vector<std::size_t>& selection);

    // The zoom that fits `width` × `height` into the space available (minus a margin), clamped.
    double FitZoom(double width, double height, double availableWidth, double availableHeight, double minimum = 0.25,
                   double maximum = 4.0);
}
