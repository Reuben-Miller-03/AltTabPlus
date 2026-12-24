#include "DesignerInspector.h"

#include <algorithm>

namespace AltTabPlus::Customization
{
    namespace
    {
        bool HoldsChildren(ElementType type)
        {
            return type == ElementType::Stack || type == ElementType::Shape || type == ElementType::Thumbnail;
        }

        // Elements whose own colour is their text or glyph; the rest are filled boxes.
        bool HasForeground(ElementType type)
        {
            return type == ElementType::Text || type == ElementType::Button;
        }

        bool HasBackground(ElementType type)
        {
            return type != ElementType::Text && type != ElementType::Icon && type != ElementType::Badges &&
                   type != ElementType::Image && type != ElementType::Button;
        }
    }

    std::vector<InspectorProperty> InspectorProperties(const TemplateElement& element, const TemplateElement* parent,
                                                       TemplateKind kind)
    {
        std::vector<InspectorProperty> list;
        const auto add = [&](std::string key, PropertyGroup group, PropertyEditor editor,
                             std::vector<std::string> choices = {}, double minimum = 0, double maximum = 0)
        { list.push_back({std::move(key), group, editor, std::move(choices), minimum, maximum}); };
        using G         = PropertyGroup;
        using E         = PropertyEditor;
        const auto type = element.type;
        const bool card = kind == TemplateKind::Card;

        // ---- Content
        switch (type)
        {
        case ElementType::Text:
            add("text", G::Content, E::Format);
            add("fallback", G::Content, E::Text);
            add("role", G::Content, E::Choice, {"title", "appName", "search", "hint"});
            add("lines", G::Content, E::Integer, {}, 1, 5);
            add("trim", G::Content, E::Toggle);
            break;
        case ElementType::Button:
            add("command", G::Content, E::Text);
            add("glyph", G::Content, E::Glyph);
            add("tooltip", G::Content, E::Format);
            add("size", G::Content, E::Number, {}, 0, 512);
            break;
        case ElementType::Image:
            add("source", G::Content, E::File);
            add("size", G::Content, E::Number, {}, 0, 512);
            break;
        case ElementType::Icon:
        case ElementType::Hint: add("size", G::Content, E::Number, {}, 0, 512); break;
        default:                break;
        }

        // ---- Layout
        add("width", G::Layout, E::Size);
        add("height", G::Layout, E::Size);
        if (parent)
        {
            if (parent->direction == StackDirection::Layers)
                add("anchor", G::Layout, E::Choice,
                    {"topLeft", "top", "topRight", "left", "center", "right", "bottomLeft", "bottom", "bottomRight"});
            else
                add("align", G::Layout, E::Choice, {"start", "center", "end", "stretch"});
            add("margin", G::Layout, E::Edges);
        }
        if (HoldsChildren(type))
        {
            add("direction", G::Layout, E::Choice, {"horizontal", "vertical", "layers"});
            if (element.direction != StackDirection::Layers)
                add("spacing", G::Layout, E::Number, {}, 0, 200);
            add("padding", G::Layout, E::Edges);
        }

        // ---- Look
        if (HasForeground(type))
            add("style.color", G::Look, E::Colour);
        if (HasBackground(type))
            add("style.background", G::Look, E::Colour);
        add("style.opacity", G::Look, E::Number, {}, 0, 1);
        if (HasBackground(type) || type == ElementType::Image)
            add("style.cornerRadius", G::Look, E::Number, {}, 0, 200);

        // ---- States and visibility: cards only (a panel has no hover or fields).
        if (card)
        {
            for (const char* state : {"hover", "selected", "pressed", "focused"})
                add(std::string("states.") + state, G::States, E::Style);
            add("visible", G::Visibility, E::Condition);
        }

        // ---- Advanced
        add("id", G::Advanced, E::Text);
        if (type != ElementType::Button)
            add("tooltip", G::Advanced, E::Format);
        return list;
    }

    const std::vector<PropertyGroup>& PropertyGroups()
    {
        static const std::vector<PropertyGroup> groups = {PropertyGroup::Content,    PropertyGroup::Layout,
                                                          PropertyGroup::Look,       PropertyGroup::States,
                                                          PropertyGroup::Visibility, PropertyGroup::Advanced};
        return groups;
    }

    bool GroupStartsOpen(PropertyGroup group)
    {
        return group == PropertyGroup::Content || group == PropertyGroup::Layout || group == PropertyGroup::Look;
    }

    std::vector<std::size_t> ItemsAt(const std::vector<CanvasItem>& items, double x, double y)
    {
        std::vector<std::size_t> hits;
        for (std::size_t i = 0; i < items.size(); ++i)
        {
            const auto& r = items[i].rect;
            if (x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height)
                hits.push_back(i);
        }
        // Innermost first: deeper paths first, and at the same depth the later one (drawn on top).
        std::sort(hits.begin(), hits.end(),
                  [&](std::size_t a, std::size_t b)
                  {
                      const auto da = items[a].path.size(), db = items[b].path.size();
                      return da != db ? da > db : a > b;
                  });
        return hits;
    }

    std::optional<std::size_t> PickAt(const std::vector<CanvasItem>& items, double x, double y,
                                      const std::vector<std::size_t>& selection)
    {
        const auto hits = ItemsAt(items, x, y);
        if (hits.empty())
            return std::nullopt;
        for (std::size_t i = 0; i < hits.size(); ++i)
        {
            if (items[hits[i]].path == selection)
                return hits[(i + 1) % hits.size()];
        }
        return hits.front();
    }

    double FitZoom(double width, double height, double availableWidth, double availableHeight, double minimum,
                   double maximum)
    {
        constexpr double kMargin = 48; // room for the stage's padding and the selection's handles
        if (width <= 0 || height <= 0)
            return 1.0;
        const double w = std::max(1.0, availableWidth - kMargin);
        const double h = std::max(1.0, availableHeight - kMargin);
        return std::clamp(std::min(w / width, h / height), minimum, maximum);
    }
}
