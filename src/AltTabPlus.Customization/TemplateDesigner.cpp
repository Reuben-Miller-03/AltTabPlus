#include "TemplateDesigner.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>

#include "AltTabPlus.Settings/Json.h"

namespace AltTabPlus::Customization
{
    using Settings::Json;

    namespace
    {
        std::string_view TypeName(ElementType type)
        {
            switch (type)
            {
            case ElementType::Text:      return "text";
            case ElementType::Icon:      return "icon";
            case ElementType::Thumbnail: return "thumbnail";
            case ElementType::Badges:    return "badges";
            case ElementType::Hint:      return "hint";
            case ElementType::Shape:     return "shape";
            case ElementType::Stack:     return "stack";
            case ElementType::Button:    return "button";
            case ElementType::Content:   return "content";
            case ElementType::Search:    return "search";
            case ElementType::Status:    return "status";
            case ElementType::NoResults: return "noResults";
            }
            return "element";
        }

        // Stacks lay children out; a shape or a preview holds them in layers (a badge over the
        // preview, text on a coloured box).
        bool HoldsChildren(ElementType type)
        {
            return type == ElementType::Stack || type == ElementType::Shape || type == ElementType::Thumbnail;
        }

        Json ElementJson(const TemplateElement& element)
        {
            CardTemplate wrapper;
            wrapper.root = element;
            return CardTemplateToJson(wrapper)["root"];
        }

        void CollectIds(const Json& element, std::set<std::string>& ids)
        {
            if (const auto id = element.find("id"); id != element.end() && id->is_string())
                ids.insert(id->get<std::string>());
            if (const auto children = element.find("children"); children != element.end() && children->is_array())
            {
                for (const auto& child : *children)
                    CollectIds(child, ids);
            }
        }

        // `margin` as written in a file, from edges.
        Json EdgesJson(const Edges& e)
        {
            if (e.left == e.right && e.top == e.bottom)
                return e.left == e.top ? Json(e.left) : Json::array({e.left, e.top});
            return Json::array({e.left, e.top, e.right, e.bottom});
        }

        double Round(double v)
        {
            return std::round(v * 2) / 2; // half-DIP steps, so files stay readable
        }

        // The margins that move an element by (dx, dy): in a layered parent by its anchor
        // (left/top anchored: the near margin; right/bottom: the far one; centred: both, so the
        // room it's centred in shifts by the whole step); in a stack, its leading margins.
        Edges MovedMargins(const TemplateElement& e, StackDirection parentDirection, double dx, double dy)
        {
            Edges m = e.margin;
            if (parentDirection == StackDirection::Layers)
            {
                const int column = static_cast<int>(e.anchor) % 3;
                const int row    = static_cast<int>(e.anchor) / 3;
                if (column != 2)
                    m.left += dx;
                if (column != 0)
                    m.right -= dx;
                if (row != 2)
                    m.top += dy;
                if (row != 0)
                    m.bottom -= dy;
            }
            else
            {
                m.left += dx;
                m.top += dy;
            }
            for (double* v : {&m.left, &m.top, &m.right, &m.bottom})
                *v = std::max(0.0, Round(*v));
            return m;
        }

        void WriteMargins(Json& element, const Edges& m)
        {
            if (m == Edges{})
                element.erase("margin");
            else
                element["margin"] = EdgesJson(m);
        }

        constexpr std::string_view kAnchorNames[9] = {"topLeft", "top",        "topRight", "left",       "center",
                                                      "right",   "bottomLeft", "bottom",   "bottomRight"};

        const TemplateElement* FindById(const TemplateElement& e, std::string_view id)
        {
            if (e.id == id)
                return &e;
            for (const auto& child : e.children)
            {
                if (const auto* found = FindById(child, id))
                    return found;
            }
            return nullptr;
        }
    }

    TemplateDesigner::TemplateDesigner(CardTemplate start, std::optional<CardTemplate> preset)
        : m_template(std::move(start)), m_preset(preset ? std::move(*preset) : m_template),
          m_json(CardTemplateToJson(m_template)), m_saved(m_json)
    {
    }

    // ---- The element tree -------------------------------------------------------------------

    std::string TemplateDesigner::Pointer(const Path& path)
    {
        std::string pointer = "/root";
        for (const auto index : path)
            pointer += "/children/" + std::to_string(index);
        return pointer;
    }

    const TemplateElement* TemplateDesigner::At(const Path& path) const
    {
        const TemplateElement* e = &m_template.root;
        for (const auto index : path)
        {
            if (index >= e->children.size())
                return nullptr;
            e = &e->children[index];
        }
        return e;
    }

    std::optional<TemplateDesigner::Path> TemplateDesigner::Find(std::string_view id) const
    {
        for (const auto& path : AllPaths())
        {
            if (At(path)->id == id)
                return path;
        }
        return std::nullopt;
    }

    std::vector<TemplateDesigner::Path> TemplateDesigner::AllPaths() const
    {
        std::vector<Path> paths;
        std::function<void(const TemplateElement&, Path&)> walk = [&](const TemplateElement& e, Path& path)
        {
            paths.push_back(path);
            for (std::size_t i = 0; i < e.children.size(); ++i)
            {
                path.push_back(i);
                walk(e.children[i], path);
                path.pop_back();
            }
        };
        Path path;
        walk(m_template.root, path);
        return paths;
    }

    int TemplateDesigner::ElementCount() const
    {
        return static_cast<int>(AllPaths().size());
    }

    // ---- Edits ------------------------------------------------------------------------------

    std::optional<std::string> TemplateDesigner::Apply(Json next)
    {
        std::vector<ValidationIssue> issues;
        auto parsed = ParseCardTemplate(next, "", &issues, nullptr, m_template.kind);
        for (const auto& issue : issues)
        {
            if (issue.severity == ValidationIssue::Severity::Error)
                return issue.message;
        }
        Step step{Json::diff(m_json, next), Json::diff(next, m_json)};
        if (step.forward.empty())
            return std::nullopt; // nothing changed: nothing to undo
        m_history.resize(m_done);
        m_history.push_back(std::move(step));
        ++m_done;
        m_json     = std::move(next);
        m_template = std::move(parsed);
        return std::nullopt;
    }

    bool TemplateDesigner::Undo()
    {
        if (!CanUndo())
            return false;
        --m_done;
        m_json     = m_json.patch(m_history[m_done].backward);
        m_template = ParseCardTemplate(m_json, "", nullptr, nullptr, m_template.kind);
        return true;
    }

    bool TemplateDesigner::Redo()
    {
        if (!CanRedo())
            return false;
        m_json = m_json.patch(m_history[m_done].forward);
        ++m_done;
        m_template = ParseCardTemplate(m_json, "", nullptr, nullptr, m_template.kind);
        return true;
    }

    std::string TemplateDesigner::UniqueId(std::string base) const
    {
        std::set<std::string> ids;
        CollectIds(m_json["root"], ids);
        std::replace(base.begin(), base.end(), '.', '-');
        if (base.empty())
            base = "element";
        if (!ids.count(base))
            return base;
        for (int n = 2;; ++n)
        {
            std::string candidate = base + std::to_string(n);
            if (!ids.count(candidate))
                return candidate;
        }
    }

    std::optional<std::string> TemplateDesigner::Insert(const Path& parent, std::size_t index, TemplateElement element)
    {
        const TemplateElement* holder = At(parent);
        if (!holder)
            return "That element isn't there any more.";
        if (!HoldsChildren(holder->type))
            return "Only stacks, shapes and previews hold other elements.";
        element.id     = UniqueId(element.id.empty() ? std::string(TypeName(element.type)) : element.id);
        Json next      = m_json;
        Json& target   = next[Json::json_pointer(Pointer(parent))];
        Json& children = target["children"];
        if (!children.is_array())
            children = Json::array();
        index = std::min(index, children.size());
        children.insert(children.begin() + static_cast<std::ptrdiff_t>(index), ElementJson(element));
        return Apply(std::move(next));
    }

    std::optional<std::string> TemplateDesigner::Remove(const Path& path)
    {
        if (path.empty())
            return "The root element can't be removed.";
        if (!At(path))
            return "That element isn't there any more.";
        Json next = m_json;
        Path parent(path.begin(), path.end() - 1);
        Json& children = next[Json::json_pointer(Pointer(parent))]["children"];
        children.erase(children.begin() + static_cast<std::ptrdiff_t>(path.back()));
        if (children.empty())
            next[Json::json_pointer(Pointer(parent))].erase("children");
        return Apply(std::move(next));
    }

    std::optional<std::string> TemplateDesigner::Duplicate(const Path& path)
    {
        if (path.empty())
            return "The root element can't be duplicated.";
        if (!At(path))
            return "That element isn't there any more.";
        Json copy = m_json[Json::json_pointer(Pointer(path))];
        // The copy's ids must be new; they're made unique against the template and each other.
        std::set<std::string> ids;
        CollectIds(m_json["root"], ids);
        std::function<void(Json&)> rename = [&](Json& e)
        {
            if (const auto id = e.find("id"); id != e.end() && id->is_string())
            {
                std::string base = id->get<std::string>();
                std::string candidate;
                for (int n = 2;; ++n)
                {
                    candidate = base + std::to_string(n);
                    if (!ids.count(candidate))
                        break;
                }
                ids.insert(candidate);
                *id = candidate;
            }
            if (const auto children = e.find("children"); children != e.end() && children->is_array())
            {
                for (auto& child : *children)
                    rename(child);
            }
        };
        rename(copy);
        Json next = m_json;
        Path parent(path.begin(), path.end() - 1);
        Json& children = next[Json::json_pointer(Pointer(parent))]["children"];
        children.insert(children.begin() + static_cast<std::ptrdiff_t>(path.back() + 1), copy);
        return Apply(std::move(next));
    }

    std::optional<std::string> TemplateDesigner::MoveTo(const Path& path, const Path& newParent, std::size_t index)
    {
        if (path.empty())
            return "The root element can't be moved.";
        if (!At(path) || !At(newParent))
            return "That element isn't there any more.";
        if (newParent.size() >= path.size() && std::equal(path.begin(), path.end(), newParent.begin()))
            return "An element can't go inside itself.";
        if (!HoldsChildren(At(newParent)->type))
            return "Only stacks, shapes and previews hold other elements.";
        Json next = m_json;
        const Path oldParent(path.begin(), path.end() - 1);
        Json element  = next[Json::json_pointer(Pointer(path))];
        Json& oldList = next[Json::json_pointer(Pointer(oldParent))]["children"];
        oldList.erase(oldList.begin() + static_cast<std::ptrdiff_t>(path.back()));
        // Taking it out shifts its later siblings (and anything under them) up by one.
        Path target = newParent;
        if (target.size() > oldParent.size() && std::equal(oldParent.begin(), oldParent.end(), target.begin()) &&
            target[oldParent.size()] > path.back())
            --target[oldParent.size()];
        if (target == oldParent && index > path.back())
            --index;
        Json& newList = next[Json::json_pointer(Pointer(target))]["children"];
        if (!newList.is_array())
            newList = Json::array();
        index = std::min(index, newList.size());
        newList.insert(newList.begin() + static_cast<std::ptrdiff_t>(index), element);
        if (oldList.empty())
            next[Json::json_pointer(Pointer(oldParent))].erase("children");
        return Apply(std::move(next));
    }

    TemplateDesigner::Path TemplateDesigner::MovedPath(const Path& path, const Path& newParent, std::size_t index) const
    {
        if (path.empty())
            return path;
        // The same arithmetic as MoveTo: taking the element out shifts its later siblings up.
        const Path oldParent(path.begin(), path.end() - 1);
        Path target = newParent;
        if (target.size() > oldParent.size() && std::equal(oldParent.begin(), oldParent.end(), target.begin()) &&
            target[oldParent.size()] > path.back())
            --target[oldParent.size()];
        std::size_t count = 0;
        if (const auto* parent = At(newParent))
            count = parent->children.size();
        if (target == oldParent)
        {
            if (index > path.back())
                --index;
            --count;
        }
        target.push_back(std::min(index, count));
        return target;
    }

    TemplateDesigner::DropAt TemplateDesigner::DropZone(ElementType target, bool isRoot, double fraction)
    {
        if (isRoot)
            return DropAt::Into;
        if (HoldsChildren(target))
            return fraction < 0.25 ? DropAt::Before : fraction > 0.75 ? DropAt::After : DropAt::Into;
        return fraction < 0.5 ? DropAt::Before : DropAt::After;
    }

    std::optional<std::pair<TemplateDesigner::Path, std::size_t>> TemplateDesigner::DropPlace(const Path& target,
                                                                                              DropAt where) const
    {
        const auto* e = At(target);
        if (!e)
            return std::nullopt;
        if (where == DropAt::Into)
        {
            if (!HoldsChildren(e->type))
                return std::nullopt;
            return std::pair{target, e->children.size()};
        }
        if (target.empty())
            return std::nullopt;
        return std::pair{Path(target.begin(), target.end() - 1), target.back() + (where == DropAt::After ? 1 : 0)};
    }

    std::optional<std::string> TemplateDesigner::Replace(const CardTemplate& replacement)
    {
        if (replacement.kind != m_template.kind)
            return m_template.kind == TemplateKind::Card ? "That's a panel template, not a card template."
                                                         : "That's a card template, not a panel template.";
        return Apply(CardTemplateToJson(replacement));
    }

    std::optional<std::string> TemplateDesigner::Set(const Path& path, std::string_view key, const Json& value)
    {
        if (!At(path))
            return "That element isn't there any more.";
        Json next     = m_json;
        Json& element = next[Json::json_pointer(Pointer(path))];
        if (value.is_null())
            element.erase(std::string(key));
        else
            element[std::string(key)] = value;
        return Apply(std::move(next));
    }

    std::optional<std::string> TemplateDesigner::SetElement(const Path& path, const Json& element)
    {
        if (!At(path))
            return "That element isn't there any more.";
        if (!element.is_object() || !element.contains("type"))
            return "An element is an object with a \"type\", like {\"type\": \"text\", \"text\": \"{title}\"}.";
        Json next                               = m_json;
        next[Json::json_pointer(Pointer(path))] = element;
        return Apply(std::move(next));
    }

    std::optional<std::string> TemplateDesigner::SetAccessibleName(const std::string& format)
    {
        if (m_template.kind != TemplateKind::Card)
            return "Only card templates have an accessible name.";
        Json next = m_json;
        if (format.empty() || format == "{title}, {appName}")
            next.erase("accessibleName");
        else
            next["accessibleName"] = format;
        return Apply(std::move(next));
    }

    std::optional<std::string> TemplateDesigner::Nudge(const Path& path, double dx, double dy)
    {
        const TemplateElement* e = At(path);
        if (!e)
            return "That element isn't there any more.";
        if (path.empty())
            return "The root element fills the card; resize the card instead.";
        const TemplateElement* parent = At(Path(path.begin(), path.end() - 1));
        const Edges m                 = MovedMargins(*e, parent->direction, dx, dy);
        if (m == e->margin)
            return std::nullopt;
        return Set(path, "margin", m == Edges{} ? Json() : EdgesJson(m));
    }

    std::optional<std::string> TemplateDesigner::Align(const Path& path, AlignTo edge)
    {
        const TemplateElement* e = At(path);
        if (!e)
            return "That element isn't there any more.";
        if (path.empty())
            return "The root element fills the card, so there's nothing to align it with.";
        const TemplateElement* parent     = At(Path(path.begin(), path.end() - 1));
        const bool horizontal             = edge == AlignTo::Left || edge == AlignTo::CenterX || edge == AlignTo::Right;
        const int place                   = (edge == AlignTo::Left || edge == AlignTo::Top)          ? 0
                                            : (edge == AlignTo::CenterX || edge == AlignTo::CenterY) ? 1
                                                                                                     : 2;
        Json next                         = m_json;
        Json& element                     = next[Json::json_pointer(Pointer(path))];
        Edges m                           = e->margin;
        (horizontal ? m.left : m.top)     = 0;
        (horizontal ? m.right : m.bottom) = 0;
        if (parent->direction == StackDirection::Layers)
        {
            const int column = horizontal ? place : static_cast<int>(e->anchor) % 3;
            const int row    = horizontal ? static_cast<int>(e->anchor) / 3 : place;
            const int anchor = row * 3 + column;
            if (anchor == 0)
                element.erase("anchor");
            else
                element["anchor"] = std::string(kAnchorNames[anchor]);
        }
        else
        {
            if ((parent->direction == StackDirection::Horizontal) == horizontal)
                return horizontal ? "In a row the order places elements across; move it in the tree instead."
                                  : "In a column the order places elements down; move it in the tree instead.";
            constexpr std::string_view names[3] = {"start", "center", "end"};
            if (place == 1)
                element.erase("align");
            else
                element["align"] = std::string(names[place]);
        }
        WriteMargins(element, m);
        return Apply(std::move(next));
    }

    std::optional<std::string> TemplateDesigner::Distribute(const Path& parentPath, bool horizontal,
                                                            const std::vector<PlacedElement>& placed)
    {
        const TemplateElement* parent = At(parentPath);
        if (!parent)
            return "That element isn't there any more.";
        if (parent->children.size() < 2)
            return "There's nothing to spread out: this element has fewer than two children.";
        Json next = m_json;
        if (parent->direction != StackDirection::Layers)
        {
            if ((parent->direction == StackDirection::Horizontal) != horizontal)
                return horizontal ? "This stack is a column; spread its children vertically."
                                  : "This stack is a row; spread its children horizontally.";
            for (std::size_t i = 0; i < parent->children.size(); ++i)
            {
                Edges m                           = parent->children[i].margin;
                (horizontal ? m.left : m.top)     = 0;
                (horizontal ? m.right : m.bottom) = 0;
                Path child                        = parentPath;
                child.push_back(i);
                WriteMargins(next[Json::json_pointer(Pointer(child))], m);
            }
            return Apply(std::move(next));
        }

        struct Item
        {
            std::size_t index;
            double start, size;
        };
        std::vector<Item> items;
        for (std::size_t i = 0; i < parent->children.size(); ++i)
        {
            for (const auto& p : placed)
            {
                if (p.element == &parent->children[i])
                {
                    items.push_back({i, horizontal ? p.rect.x : p.rect.y, horizontal ? p.rect.width : p.rect.height});
                    break;
                }
            }
        }
        if (items.size() < 3)
            return "Spreading out needs three or more visible children.";
        std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.start < b.start; });
        double total = 0;
        for (const auto& item : items)
            total += item.size;
        const double span = items.back().start + items.back().size - items.front().start;
        const double gap  = (span - total) / static_cast<double>(items.size() - 1);
        double at         = items.front().start;
        for (const auto& item : items)
        {
            const double shift = at - item.start;
            at += item.size + gap;
            if (std::abs(shift) < 0.25)
                continue;
            const TemplateElement& child = parent->children[item.index];
            Path childPath               = parentPath;
            childPath.push_back(item.index);
            WriteMargins(next[Json::json_pointer(Pointer(childPath))],
                         MovedMargins(child, StackDirection::Layers, horizontal ? shift : 0, horizontal ? 0 : shift));
        }
        return Apply(std::move(next));
    }

    std::optional<std::string> TemplateDesigner::Resize(const Path& path, double width, double height)
    {
        const TemplateElement* e = At(path);
        if (!e)
            return "That element isn't there any more.";
        Json next         = m_json;
        Json& element     = next[Json::json_pointer(Pointer(path))];
        element["width"]  = std::max(1.0, Round(width));
        element["height"] = std::max(1.0, Round(height));
        return Apply(std::move(next));
    }

    std::optional<std::string> TemplateDesigner::Reset(const Path& path)
    {
        const TemplateElement* e = At(path);
        if (!e)
            return "That element isn't there any more.";
        if (path.empty())
            return ResetAll();
        const TemplateElement* original = e->id.empty() ? nullptr : FindById(m_preset.root, e->id);
        if (!original)
            return "This element isn't in the preset, so there's nothing to reset it to.";
        Json next                               = m_json;
        next[Json::json_pointer(Pointer(path))] = ElementJson(*original);
        return Apply(std::move(next));
    }

    std::optional<std::string> TemplateDesigner::ResetAll()
    {
        return Apply(CardTemplateToJson(m_preset));
    }

    bool TemplateDesigner::IsNever(const ElementCondition& condition)
    {
        return condition.kind == ElementCondition::Kind::Any && condition.children.empty();
    }

    std::vector<TemplateDesigner::Part> TemplateDesigner::Parts() const
    {
        std::vector<Part> parts;
        if (m_template.kind != TemplateKind::Card)
            return parts;
        for (const auto& path : AllPaths())
        {
            const TemplateElement* e = At(path);
            // The preview is a part even though badges sit on it; hiding it hides them too.
            const bool container =
                e && (e->type == ElementType::Stack || (e->type == ElementType::Shape && !e->children.empty()));
            if (path.empty() || !e || container)
                continue;
            parts.push_back({path, e, !(e->visible && IsNever(*e->visible))});
        }
        return parts;
    }

    std::optional<std::string> TemplateDesigner::SetShown(const Path& path, bool shown)
    {
        const TemplateElement* e = At(path);
        if (!e)
            return "That element isn't there any more.";
        if (path.empty())
            return "The card itself is always shown.";
        if (m_template.kind != TemplateKind::Card)
            return "Panel elements are always shown.";
        const bool hidden = e->visible && IsNever(*e->visible);
        if (hidden != shown)
            return std::nullopt; // already so
        if (!shown)
            return Set(path, "visible", Json{{"any", Json::array()}});
        // Back to the preset's own condition ("only when minimised"), unless that is "never" too.
        const TemplateElement* original = e->id.empty() ? nullptr : FindById(m_preset.root, e->id);
        if (original && original->visible && !IsNever(*original->visible))
            return Set(path, "visible", ElementJson(*original)["visible"]);
        return Set(path, "visible", Json());
    }

    ImportedTemplate ReadTemplateFile(const Catalog& catalog, const Json& file, TemplateKind kind,
                                      const Typography& typography)
    {
        ImportedTemplate result;
        const auto notATemplate = "The file isn't a layout or a template component.";
        if (!file.is_object())
        {
            result.error = notATemplate;
            return result;
        }
        const auto firstError = [](const std::vector<ValidationIssue>& issues) -> std::string
        {
            for (const auto& issue : issues)
            {
                if (issue.severity == ValidationIssue::Severity::Error)
                    return issue.path.empty() ? issue.message : issue.path + ": " + issue.message;
            }
            return {};
        };
        std::vector<ValidationIssue> issues;
        const auto components = catalog.Components();
        if (file.contains("type"))
        {
            // A component: one element (and its children).
            const auto parsed = ParseCardTemplate(Json{{"root", file}}, "", &issues, &components, kind);
            result.error      = firstError(issues);
            if (result.error.empty())
                result.element = parsed.root;
            return result;
        }
        if (!file.contains("card") && !file.contains("panel") && !file.contains("arrangement") &&
            !file.contains("basedOn"))
        {
            result.error = notATemplate;
            return result;
        }
        Json merged = file;
        if (const auto base = file.find("basedOn"); base != file.end() && base->is_string())
        {
            const auto resolved = catalog.ResolvedJson(CatalogKind::Layout, base->get<std::string>());
            if (!resolved)
            {
                result.error = "The layout it's based on, \"" + base->get<std::string>() + "\", isn't installed.";
                return result;
            }
            merged = Settings::MergeJson(*resolved, file);
            merged.erase("basedOn");
        }
        const auto layout = ParseLayout(merged, &issues, &components);
        result.error      = firstError(issues);
        if (!result.error.empty())
            return result;
        if (kind == TemplateKind::Card)
            result.whole = layout.cardTemplate ? *layout.cardTemplate : TemplateFromV1(layout, typography);
        else
            result.whole = layout.panelTemplate ? *layout.panelTemplate : PanelFromV1(layout);
        return result;
    }

    // ---- Palette ----------------------------------------------------------------------------

    TemplateElement TemplateDesigner::NewElement(ElementType type)
    {
        TemplateElement e;
        e.type = type;
        switch (type)
        {
        case ElementType::Text: e.text = "{title}"; break;
        case ElementType::Stack:
            e.direction = StackDirection::Horizontal;
            e.spacing   = 4;
            break;
        case ElementType::Shape:
            e.height           = {ElementSize::Kind::Dips, 1};
            e.align            = ElementAlign::Stretch;
            e.style.background = "cardBorder";
            break;
        case ElementType::Thumbnail:
            e.width  = {ElementSize::Kind::Fill, 1};
            e.height = {ElementSize::Kind::Fill, 1};
            e.align  = ElementAlign::Stretch;
            break;
        case ElementType::Button:
            e.command = "window.close";
            e.glyph   = "E8BB";
            e.tooltip = "Close";
            break;
        case ElementType::Image:     e.size = 32; break;
        case ElementType::Search:
        case ElementType::Status:
        case ElementType::NoResults: e.align = ElementAlign::Stretch; break;
        default:                     break;
        }
        return e;
    }

    TemplateElement TemplateDesigner::FieldElement(std::string_view field)
    {
        TemplateElement e = NewElement(ElementType::Text);
        e.id              = std::string(field);
        e.text            = "{" + std::string(field) + "}";
        if (field != "title" && field != "count" && field != "selection.title")
            e.role = "appName";
        return e;
    }

    std::vector<ElementType> TemplateDesigner::PaletteTypes() const
    {
        if (m_template.kind == TemplateKind::Panel)
            return {ElementType::Text,   ElementType::Shape,  ElementType::Stack,    ElementType::Image,
                    ElementType::Search, ElementType::Status, ElementType::NoResults};
        return {ElementType::Text,  ElementType::Icon,  ElementType::Thumbnail, ElementType::Badges, ElementType::Hint,
                ElementType::Shape, ElementType::Stack, ElementType::Button,    ElementType::Image};
    }

    // ---- Snapping ---------------------------------------------------------------------------

    SnapResult SnapMove(const Rect& moving, double dx, double dy, const std::vector<Rect>& targets, double threshold)
    {
        SnapResult result{dx, dy, {}};
        const auto snapAxis = [&](bool vertical, double& delta)
        {
            const double start   = (vertical ? moving.x : moving.y) + delta;
            const double size    = vertical ? moving.width : moving.height;
            const double mine[3] = {start, start + size / 2, start + size};
            double best = threshold + 1, bestShift = 0, bestAt = 0;
            for (const auto& t : targets)
            {
                const double tStart    = vertical ? t.x : t.y;
                const double tSize     = vertical ? t.width : t.height;
                const double theirs[3] = {tStart, tStart + tSize / 2, tStart + tSize};
                for (const double a : mine)
                {
                    for (const double b : theirs)
                    {
                        if (std::abs(b - a) < best)
                        {
                            best      = std::abs(b - a);
                            bestShift = b - a;
                            bestAt    = b;
                        }
                    }
                }
            }
            if (best <= threshold)
            {
                delta += bestShift;
                result.guides.push_back({vertical, bestAt});
            }
        };
        snapAxis(true, result.dx);
        snapAxis(false, result.dy);
        return result;
    }

    // ---- Cost -------------------------------------------------------------------------------

    TemplateCost EstimateCost(const CardTemplate& card, int cards, double budgetMs)
    {
        TemplateCost cost;
        cost.cards                                            = std::max(0, cards);
        int depth                                             = 0;
        int total                                             = 0;
        std::function<void(const TemplateElement&, int)> walk = [&](const TemplateElement& e, int level)
        {
            ++total;
            depth = std::max(depth, level);
            // Containers with nothing to paint aren't drawn (OverlayModel leaves them out).
            if (!(e.type == ElementType::Stack && e.style.background.empty()))
                ++cost.elementsPerCard;
            for (const auto& child : e.children)
                walk(child, level + 1);
        };
        walk(card.root, 1);
        cost.overCaps    = total > kMaxTemplateElements || depth > kMaxTemplateDepth;
        cost.estimatedMs = kFrameBaseMs + kFramePerElementMs * cost.elementsPerCard * cost.cards;
        cost.overBudget  = cost.estimatedMs > budgetMs;
        return cost;
    }
}
