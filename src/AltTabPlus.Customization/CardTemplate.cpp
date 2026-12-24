#include "CardTemplate.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "AltTabPlus.Common/StringConvert.h"
#include "CardContent.h"
#include "JsonReader.h"

namespace AltTabPlus::Customization
{
    namespace
    {
        constexpr std::initializer_list<std::pair<std::string_view, ElementType>> kTypes = {
            {"text", ElementType::Text},     {"icon", ElementType::Icon},     {"thumbnail", ElementType::Thumbnail},
            {"badges", ElementType::Badges}, {"hint", ElementType::Hint},     {"shape", ElementType::Shape},
            {"stack", ElementType::Stack},   {"button", ElementType::Button}, {"content", ElementType::Content},
            {"search", ElementType::Search}, {"status", ElementType::Status}, {"noResults", ElementType::NoResults},
            {"image", ElementType::Image},
        };

        bool IsPanelOnly(ElementType type)
        {
            return type == ElementType::Content || type == ElementType::Search || type == ElementType::Status ||
                   type == ElementType::NoResults;
        }
        bool IsCardOnly(ElementType type)
        {
            return type == ElementType::Icon || type == ElementType::Thumbnail || type == ElementType::Badges ||
                   type == ElementType::Hint || type == ElementType::Button;
        }
        constexpr std::initializer_list<std::pair<std::string_view, ElementAlign>> kAligns = {
            {"start", ElementAlign::Start},
            {"center", ElementAlign::Center},
            {"end", ElementAlign::End},
            {"stretch", ElementAlign::Stretch},
        };
        constexpr std::initializer_list<std::pair<std::string_view, StackDirection>> kDirections = {
            {"horizontal", StackDirection::Horizontal},
            {"vertical", StackDirection::Vertical},
            {"layers", StackDirection::Layers},
        };
        constexpr std::initializer_list<std::pair<std::string_view, ElementAnchor>> kAnchors = {
            {"topLeft", ElementAnchor::TopLeft},         {"top", ElementAnchor::Top},
            {"topRight", ElementAnchor::TopRight},       {"left", ElementAnchor::Left},
            {"center", ElementAnchor::Center},           {"right", ElementAnchor::Right},
            {"bottomLeft", ElementAnchor::BottomLeft},   {"bottom", ElementAnchor::Bottom},
            {"bottomRight", ElementAnchor::BottomRight},
        };
        constexpr std::initializer_list<std::string_view> kElementKeys = {
            "id",      "type",  "width",    "height",  "align", "anchor",   "margin", "padding", "direction",
            "spacing", "text",  "fallback", "role",    "lines", "trim",     "size",   "command", "glyph",
            "tooltip", "style", "states",   "visible", "use",   "children", "source",
        };
        constexpr std::initializer_list<std::string_view> kStates = {"hover", "selected", "pressed", "focused"};
        constexpr std::initializer_list<std::string_view> kRoles  = {"title", "appName", "search", "hint"};

        template <class E> std::string_view NameOf(E value, std::initializer_list<std::pair<std::string_view, E>> names)
        {
            for (const auto& [name, v] : names)
            {
                if (v == value)
                    return name;
            }
            return {};
        }

        // "auto", 24, "50%", "fill", "2*"
        std::optional<ElementSize> ParseSize(const Json& value)
        {
            if (value.is_number())
                return value.get<double>() >= 0
                           ? std::optional(ElementSize{ElementSize::Kind::Dips, value.get<double>()})
                           : std::nullopt;
            if (!value.is_string())
                return std::nullopt;
            const std::string text = value.get<std::string>();
            if (text == "auto")
                return ElementSize{};
            if (text == "fill")
                return ElementSize{ElementSize::Kind::Fill, 1};
            try
            {
                std::size_t used   = 0;
                const double share = std::stod(text, &used);
                if (used + 1 == text.size() && text.back() == '%' && share >= 0)
                    return ElementSize{ElementSize::Kind::Percent, share};
                if (used + 1 == text.size() && text.back() == '*' && share > 0)
                    return ElementSize{ElementSize::Kind::Fill, share};
            }
            catch (...)
            {
            }
            return std::nullopt;
        }

        Json SizeToJson(const ElementSize& size)
        {
            switch (size.kind)
            {
            case ElementSize::Kind::Dips:    return size.value;
            case ElementSize::Kind::Percent: return Json(std::to_string(static_cast<int>(size.value)) + "%");
            case ElementSize::Kind::Fill:
                return size.value == 1 ? Json("fill") : Json(std::to_string(static_cast<int>(size.value)) + "*");
            default: return "auto";
            }
        }

        // 8, [8, 4], [left, top, right, bottom]
        std::optional<Edges> ParseEdges(const Json& value)
        {
            if (value.is_number())
            {
                const double v = value.get<double>();
                return Edges{v, v, v, v};
            }
            if (!value.is_array() || (value.size() != 2 && value.size() != 4))
                return std::nullopt;
            for (const auto& item : value)
            {
                if (!item.is_number())
                    return std::nullopt;
            }
            if (value.size() == 2)
                return Edges{value[0].get<double>(), value[1].get<double>(), value[0].get<double>(),
                             value[1].get<double>()};
            return Edges{value[0].get<double>(), value[1].get<double>(), value[2].get<double>(),
                         value[3].get<double>()};
        }

        Json EdgesToJson(const Edges& e)
        {
            if (e.left == e.top && e.top == e.right && e.right == e.bottom)
                return e.left;
            return Json::array({e.left, e.top, e.right, e.bottom});
        }

        ElementStyle ReadStyle(JsonReader& read, const Json& json, const std::string& path)
        {
            ElementStyle style;
            read.CheckKnownKeys(json, path, {"color", "background", "opacity", "cornerRadius"});
            for (const auto& [key, out] : {std::pair<const char*, std::string*>{"color", &style.color},
                                           std::pair<const char*, std::string*>{"background", &style.background}})
            {
                // A theme token or "#RRGGBB"; anything else would draw in the "missing" colour.
                if (!read.String(json, key, path, *out) || out->empty())
                    continue;
                const bool known = out->front() == '#' ? ParseHexColor(*out).has_value()
                                                       : std::find(AllColorTokens().begin(), AllColorTokens().end(),
                                                                   *out) != AllColorTokens().end();
                if (!known)
                {
                    read.Error(path + "/" + key, "\"" + *out + "\" isn't a colour token or #RRGGBB");
                    out->clear();
                }
            }
            double number = 0;
            if (read.Number(json, "opacity", path, number, 0, 1))
                style.opacity = number;
            if (read.Number(json, "cornerRadius", path, number, 0, 200))
                style.cornerRadius = number;
            return style;
        }

        Json StyleToJson(const ElementStyle& style)
        {
            Json json = Json::object();
            if (!style.color.empty())
                json["color"] = style.color;
            if (!style.background.empty())
                json["background"] = style.background;
            if (style.opacity)
                json["opacity"] = *style.opacity;
            if (style.cornerRadius)
                json["cornerRadius"] = *style.cornerRadius;
            return json;
        }

        std::optional<ElementCondition> ReadCondition(JsonReader& read, const Json& json, const std::string& path)
        {
            if (!json.is_object())
            {
                read.Error(path, "must be an object like {\"field\": \"state\", \"is\": \"minimized\"}");
                return std::nullopt;
            }
            ElementCondition condition;
            for (const auto& [key, kind] :
                 {std::pair{"all", ElementCondition::Kind::All}, std::pair{"any", ElementCondition::Kind::Any}})
            {
                if (const auto found = json.find(key); found != json.end())
                {
                    condition.kind = kind;
                    if (!found->is_array())
                    {
                        read.Error(path + "/" + key, "must be a list of conditions");
                        return std::nullopt;
                    }
                    for (std::size_t i = 0; i < found->size(); ++i)
                    {
                        if (auto child = ReadCondition(read, (*found)[i], path + "/" + key + "/" + std::to_string(i)))
                            condition.children.push_back(std::move(*child));
                    }
                    return condition;
                }
            }
            if (const auto found = json.find("not"); found != json.end())
            {
                condition.kind = ElementCondition::Kind::Not;
                if (auto child = ReadCondition(read, *found, path + "/not"))
                    condition.children.push_back(std::move(*child));
                return condition;
            }
            read.CheckKnownKeys(json, path, {"field", "is", "isNot", "empty", "notEmpty", "greater", "less"});
            if (!read.String(json, "field", path, condition.field) ||
                std::find(TemplateFields().begin(), TemplateFields().end(), condition.field) == TemplateFields().end())
            {
                read.Error(path + "/field", "needs a field from the list of bindable fields");
                return std::nullopt;
            }
            using Test = ElementCondition::Test;
            for (const auto& [key, test] : {std::pair{"is", Test::Is}, std::pair{"isNot", Test::IsNot},
                                            std::pair{"greater", Test::Greater}, std::pair{"less", Test::Less}})
            {
                if (const auto found = json.find(key); found != json.end())
                {
                    condition.test  = test;
                    condition.value = found->is_string() ? found->get<std::string>() : found->dump();
                    return condition;
                }
            }
            bool flag = false;
            if (read.Bool(json, "empty", path, flag) && flag)
                condition.test = Test::Empty;
            return condition;
        }

        Json ConditionToJson(const ElementCondition& c)
        {
            using Kind = ElementCondition::Kind;
            if (c.kind == Kind::All || c.kind == Kind::Any)
            {
                Json list = Json::array();
                for (const auto& child : c.children)
                    list.push_back(ConditionToJson(child));
                return Json{{c.kind == Kind::All ? "all" : "any", list}};
            }
            if (c.kind == Kind::Not)
                return Json{{"not", c.children.empty() ? Json::object() : ConditionToJson(c.children.front())}};
            Json json{{"field", c.field}};
            switch (c.test)
            {
            case ElementCondition::Test::Is:      json["is"] = c.value; break;
            case ElementCondition::Test::IsNot:   json["isNot"] = c.value; break;
            case ElementCondition::Test::Greater: json["greater"] = c.value; break;
            case ElementCondition::Test::Less:    json["less"] = c.value; break;
            case ElementCondition::Test::Empty:   json["empty"] = true; break;
            default:                              json["notEmpty"] = true; break;
            }
            return json;
        }

        struct Reader
        {
            JsonReader& read;
            const std::map<std::string, Json>* components;
            TemplateKind kind = TemplateKind::Card;
            std::set<std::string> ids;
            int count    = 0;
            int contents = 0; // panel: Content elements seen

            std::optional<TemplateElement> Element(const Json& json, const std::string& path, int depth,
                                                   std::vector<std::string>& using_)
            {
                if (!json.is_object())
                {
                    read.Error(path, "must be an element object");
                    return std::nullopt;
                }
                if (depth > kMaxTemplateDepth)
                {
                    read.Error(path,
                               "elements are nested more than " + std::to_string(kMaxTemplateDepth) + " levels deep");
                    return std::nullopt;
                }
                if (++count > kMaxTemplateElements)
                {
                    read.Error(path, "a card can have at most " + std::to_string(kMaxTemplateElements) + " elements");
                    return std::nullopt;
                }
                // {"use": "badge-row"}: the component, with this element's own keys laid over it.
                if (const auto use = json.find("use"); use != json.end() && use->is_string())
                {
                    const std::string name = use->get<std::string>();
                    if (std::find(using_.begin(), using_.end(), name) != using_.end())
                    {
                        read.Error(path + "/use", "the component \"" + name + "\" uses itself");
                        return std::nullopt;
                    }
                    const auto found = components ? components->find(name) : decltype(components->end()){};
                    if (!components || found == components->end())
                    {
                        read.Error(path + "/use", "there's no component \"" + name + "\"");
                        return std::nullopt;
                    }
                    Json merged = found->second;
                    for (const auto& [key, value] : json.items())
                    {
                        if (key != "use")
                            merged[key] = value;
                    }
                    using_.push_back(name);
                    --count;
                    auto element = Element(merged, path, depth, using_);
                    using_.pop_back();
                    if (element)
                        element->use = name;
                    return element;
                }

                read.CheckKnownKeys(json, path, kElementKeys);
                TemplateElement element;
                if (!read.Enum(json, "type", path, element.type, kTypes))
                {
                    read.Error(path + "/type", "every element needs a type");
                    return std::nullopt;
                }
                const bool panel = kind == TemplateKind::Panel;
                if (panel ? IsCardOnly(element.type) : IsPanelOnly(element.type))
                {
                    read.Error(path + "/type", "\"" + std::string(NameOf(element.type, kTypes)) + "\" only works in " +
                                                   (panel ? "card" : "panel") + " templates");
                    return std::nullopt;
                }
                if (element.type == ElementType::Content && ++contents > 1)
                {
                    read.Error(path + "/type", "a panel has one \"content\" element");
                    return std::nullopt;
                }
                read.String(json, "id", path, element.id);
                if (!element.id.empty() && !ids.insert(element.id).second)
                    read.Error(path + "/id", "\"" + element.id + "\" is used by another element");
                for (const auto& [key, out] : {std::pair<const char*, ElementSize*>{"width", &element.width},
                                               std::pair<const char*, ElementSize*>{"height", &element.height}})
                {
                    if (const auto found = json.find(key); found != json.end())
                    {
                        if (auto size = ParseSize(*found))
                            *out = *size;
                        else
                            read.Error(path + "/" + key, "use \"auto\", a number of DIPs, \"50%\", \"fill\" or \"2*\"");
                    }
                }
                read.Enum(json, "align", path, element.align, kAligns);
                read.Enum(json, "anchor", path, element.anchor, kAnchors);
                for (const auto& [key, out] : {std::pair<const char*, Edges*>{"margin", &element.margin},
                                               std::pair<const char*, Edges*>{"padding", &element.padding}})
                {
                    if (const auto found = json.find(key); found != json.end())
                    {
                        if (auto edges = ParseEdges(*found))
                            *out = *edges;
                        else
                            read.Error(path + "/" + key,
                                       "use a number, [horizontal, vertical] or [left, top, right, bottom]");
                    }
                }
                read.Enum(json, "direction", path, element.direction, kDirections);
                if (element.type == ElementType::Stack && json.find("direction") == json.end())
                    element.direction = StackDirection::Horizontal;
                read.Number(json, "spacing", path, element.spacing, 0, 200);
                read.String(json, "text", path, element.text);
                read.String(json, "fallback", path, element.fallback);
                if (read.String(json, "role", path, element.role) &&
                    std::find(kRoles.begin(), kRoles.end(), element.role) == kRoles.end())
                {
                    read.Error(path + "/role", "use title, appName, search or hint");
                    element.role = "title";
                }
                read.Int(json, "lines", path, element.lines, 1, 5);
                std::string trim;
                if (read.String(json, "trim", path, trim))
                    element.trimMiddle = trim == "middle";
                read.Number(json, "size", path, element.size, 0, 512);
                read.String(json, "command", path, element.command);
                read.String(json, "glyph", path, element.glyph);
                read.String(json, "tooltip", path, element.tooltip);
                read.String(json, "source", path, element.source);
                if (element.type == ElementType::Image && element.source.empty())
                    read.Warning(path + "/source", "an image needs a \"source\" file; it shows nothing");
                const auto& fields = panel ? PanelFields() : TemplateFields();
                for (const auto& field : FieldsIn(element.text + element.tooltip))
                {
                    if (std::find(fields.begin(), fields.end(), field) == fields.end())
                        read.Warning(path + "/text", "\"{" + field + "}\" isn't a field; it stays empty");
                }
                if (const Json* style = read.Object(json, "style", path))
                    element.style = ReadStyle(read, *style, path + "/style");
                if (const Json* states = read.Object(json, "states", path))
                {
                    read.CheckKnownKeys(*states, path + "/states", kStates);
                    for (const auto state : kStates)
                    {
                        if (const Json* style = read.Object(*states, state, path + "/states"))
                            element.states[std::string(state)] =
                                ReadStyle(read, *style, path + "/states/" + std::string(state));
                    }
                }
                if (const auto visible = json.find("visible"); visible != json.end())
                {
                    if (panel)
                        read.Warning(path + "/visible", "panel elements are always shown; the condition is ignored");
                    else
                        element.visible = ReadCondition(read, *visible, path + "/visible");
                }
                if (const auto children = json.find("children"); children != json.end())
                {
                    if (!children->is_array())
                    {
                        read.Error(path + "/children", "must be a list of elements");
                    }
                    else
                    {
                        for (std::size_t i = 0; i < children->size(); ++i)
                        {
                            if (auto child =
                                    Element((*children)[i], path + "/children/" + std::to_string(i), depth + 1, using_))
                                element.children.push_back(std::move(*child));
                        }
                    }
                }
                return element;
            }
        };

        Json ElementToJson(const TemplateElement& e)
        {
            Json json;
            if (!e.id.empty())
                json["id"] = e.id;
            json["type"] = std::string(NameOf(e.type, kTypes));
            if (e.width.kind != ElementSize::Kind::Auto)
                json["width"] = SizeToJson(e.width);
            if (e.height.kind != ElementSize::Kind::Auto)
                json["height"] = SizeToJson(e.height);
            if (e.align != ElementAlign::Center)
                json["align"] = std::string(NameOf(e.align, kAligns));
            if (e.anchor != ElementAnchor::TopLeft)
                json["anchor"] = std::string(NameOf(e.anchor, kAnchors));
            if (e.margin != Edges{})
                json["margin"] = EdgesToJson(e.margin);
            if (e.padding != Edges{})
                json["padding"] = EdgesToJson(e.padding);
            const StackDirection defaultDirection =
                e.type == ElementType::Stack ? StackDirection::Horizontal : StackDirection::Layers;
            if (e.direction != defaultDirection)
                json["direction"] = std::string(NameOf(e.direction, kDirections));
            if (e.spacing != 0)
                json["spacing"] = e.spacing;
            if (!e.text.empty())
                json["text"] = e.text;
            if (!e.fallback.empty())
                json["fallback"] = e.fallback;
            if (e.type == ElementType::Text && e.role != "title")
                json["role"] = e.role;
            if (e.lines != 1)
                json["lines"] = e.lines;
            if (e.trimMiddle)
                json["trim"] = "middle";
            if (e.size != 0)
                json["size"] = e.size;
            if (!e.command.empty())
                json["command"] = e.command;
            if (!e.glyph.empty())
                json["glyph"] = e.glyph;
            if (!e.tooltip.empty())
                json["tooltip"] = e.tooltip;
            if (!e.source.empty())
                json["source"] = e.source;
            if (e.style != ElementStyle{})
                json["style"] = StyleToJson(e.style);
            if (!e.states.empty())
            {
                Json states = Json::object();
                for (const auto& [state, style] : e.states)
                    states[state] = StyleToJson(style);
                json["states"] = states;
            }
            if (e.visible)
                json["visible"] = ConditionToJson(*e.visible);
            if (!e.children.empty())
            {
                Json children = Json::array();
                for (const auto& child : e.children)
                    children.push_back(ElementToJson(child));
                json["children"] = children;
            }
            return json;
        }
    }

    // ---- Fields --------------------------------------------------------------------------------

    std::optional<ElementSize> ParseElementSize(const Json& value)
    {
        return ParseSize(value);
    }

    Json ElementSizeToJson(const ElementSize& size)
    {
        return SizeToJson(size);
    }

    std::optional<Edges> ParseElementEdges(const Json& value)
    {
        return ParseEdges(value);
    }

    Json ElementEdgesToJson(const Edges& edges)
    {
        return EdgesToJson(edges);
    }

    const std::vector<std::string_view>& TemplateFields()
    {
        static const std::vector<std::string_view> fields = {
            "title",           "appName",      "processName", "exePath",        "pid",
            "className",       "state",        "isActive",    "monitor.number", "monitor.name",
            "desktop.number",  "desktop.name", "bounds.size", "elevated",       "hung",
            "pinned",          "group.name",   "hintLabel",   "ordinal",        "tab.title",
            "tab.parentTitle", "tab.index",    "tab.count",   "kind",           "lastActivatedAgo",
        };
        return fields;
    }

    const std::vector<std::string_view>& PanelFields()
    {
        static const std::vector<std::string_view> fields = {
            "count", "total", "query", "selection.title", "selection.appName", "layout.name",
        };
        return fields;
    }

    std::vector<std::string> FieldsIn(std::string_view format)
    {
        std::vector<std::string> fields;
        for (std::size_t open = format.find('{'); open != std::string_view::npos; open = format.find('{', open + 1))
        {
            const auto close = format.find('}', open);
            if (close == std::string_view::npos)
                break;
            fields.emplace_back(format.substr(open + 1, close - open - 1));
        }
        return fields;
    }

    std::wstring FormatFields(std::string_view format, std::string_view fallback,
                              const std::function<std::wstring(std::string_view field)>& value)
    {
        std::wstring out;
        bool anyField = false, anyValue = false;
        std::size_t at = 0;
        while (at < format.size())
        {
            const auto open = format.find('{', at);
            if (open == std::string_view::npos)
            {
                out += Common::ToUtf16(format.substr(at));
                break;
            }
            const auto close = format.find('}', open);
            if (close == std::string_view::npos)
            {
                out += Common::ToUtf16(format.substr(at));
                break;
            }
            out += Common::ToUtf16(format.substr(at, open - at));
            anyField             = true;
            const std::wstring v = value ? value(format.substr(open + 1, close - open - 1)) : std::wstring();
            anyValue |= !v.empty();
            out += v;
            at = close + 1;
        }
        if (anyField && !anyValue)
            return Common::ToUtf16(fallback);
        return out;
    }

    bool EvaluateCondition(const ElementCondition& c, const std::function<std::wstring(std::string_view field)>& value)
    {
        using Kind = ElementCondition::Kind;
        switch (c.kind)
        {
        case Kind::All:
            return std::all_of(c.children.begin(), c.children.end(),
                               [&](const ElementCondition& child) { return EvaluateCondition(child, value); });
        case Kind::Any:
            return std::any_of(c.children.begin(), c.children.end(),
                               [&](const ElementCondition& child) { return EvaluateCondition(child, value); });
        case Kind::Not: return c.children.empty() || !EvaluateCondition(c.children.front(), value);
        default:        break;
        }
        const std::wstring field  = value ? value(c.field) : std::wstring();
        const std::wstring wanted = Common::ToUtf16(c.value);
        const auto number         = [](const std::wstring& text) { return std::wcstod(text.c_str(), nullptr); };
        switch (c.test)
        {
        case ElementCondition::Test::Is:      return field == wanted;
        case ElementCondition::Test::IsNot:   return field != wanted;
        case ElementCondition::Test::Empty:   return field.empty() || field == L"false" || field == L"0";
        case ElementCondition::Test::Greater: return number(field) > number(wanted);
        case ElementCondition::Test::Less:    return number(field) < number(wanted);
        default:                              return !field.empty() && field != L"false" && field != L"0";
        }
    }

    // ---- Reading and writing -----------------------------------------------------------------

    CardTemplate ParseCardTemplate(const Json& json, const std::string& path, std::vector<ValidationIssue>* issues,
                                   const std::map<std::string, Json>* components, TemplateKind kind)
    {
        JsonReader read(issues);
        CardTemplate card;
        card.kind = kind;
        if (!json.is_object())
        {
            read.Error(path, "must be an object with a \"root\" element");
            return card;
        }
        read.CheckKnownKeys(json, path, {"root", "accessibleName"});
        read.String(json, "accessibleName", path, card.accessibleName);
        Reader reader{read, components, kind, {}, 0, 0};
        std::vector<std::string> using_;
        if (const auto root = json.find("root"); root != json.end())
        {
            if (auto element = reader.Element(*root, path + "/root", 1, using_))
                card.root = std::move(*element);
            if (kind == TemplateKind::Panel && reader.contents == 0)
                read.Error(path + "/root", "a panel needs a \"content\" element for the cards");
        }
        else
        {
            read.Error(path + "/root", "a template needs a root element");
        }
        return card;
    }

    Json CardTemplateToJson(const CardTemplate& card)
    {
        Json json{{"root", ElementToJson(card.root)}};
        if (card.accessibleName != "{title}, {appName}")
            json["accessibleName"] = card.accessibleName;
        return json;
    }

    Json CardTemplateDefs()
    {
        const Json size =
            Json{{"oneOf", Json::array({Json{{"type", "number"}, {"minimum", 0}},
                                        Json{{"type", "string"}, {"pattern", "^(auto|fill|[0-9.]+%|[0-9.]+\\*)$"}}})}};
        const Json edges =
            Json{{"oneOf",
                  Json::array({Json{{"type", "number"}}, Json{{"type", "array"}, {"items", {{"type", "number"}}}}})}};
        const Json style = Json{{"type", "object"},
                                {"additionalProperties", false},
                                {"properties",
                                 {{"color", {{"type", "string"}}},
                                  {"background", {{"type", "string"}}},
                                  {"opacity", {{"type", "number"}, {"minimum", 0}, {"maximum", 1}}},
                                  {"cornerRadius", {{"type", "number"}, {"minimum", 0}}}}}};
        const auto names = [](auto values)
        {
            Json list = Json::array();
            for (const auto& [name, value] : values)
                list.push_back(std::string(name));
            return list;
        };
        Json fields = Json::array();
        for (const auto field : TemplateFields())
            fields.push_back(std::string(field));
        Json states = Json{{"type", "object"}, {"additionalProperties", false}, {"properties", Json::object()}};
        for (const auto state : kStates)
            states["properties"][std::string(state)] = style;
        Json element =
            Json{{"type", "object"},
                 {"additionalProperties", false},
                 {"required", Json::array({"type"})},
                 {"properties",
                  {{"id", {{"type", "string"}}},
                   {"type", {{"enum", names(kTypes)}}},
                   {"width", size},
                   {"height", size},
                   {"align", {{"enum", names(kAligns)}}},
                   {"anchor", {{"enum", names(kAnchors)}}},
                   {"margin", edges},
                   {"padding", edges},
                   {"direction", {{"enum", names(kDirections)}}},
                   {"spacing", {{"type", "number"}, {"minimum", 0}}},
                   {"text", {{"type", "string"}, {"description", "Fields in braces: {title}, {appName}, …"}}},
                   {"fallback", {{"type", "string"}}},
                   {"role", {{"enum", Json::array({"title", "appName", "search", "hint"})}}},
                   {"lines", {{"type", "integer"}, {"minimum", 1}, {"maximum", 5}}},
                   {"trim", {{"enum", Json::array({"end", "middle"})}}},
                   {"size", {{"type", "number"}, {"minimum", 0}}},
                   {"command", {{"type", "string"}}},
                   {"glyph", {{"type", "string"}}},
                   {"tooltip", {{"type", "string"}}},
                   {"source",
                    {{"type", "string"},
                     {"description", "Image: a picture file, relative to this layout file (or asset:name in a "
                                     "package). Drawn to fit its box; \"size\" makes it a square."}}},
                   {"style", style},
                   {"states", states},
                   {"visible", {{"$ref", "#/$defs/condition"}}},
                   {"use", {{"type", "string"}, {"description", "A component's name"}}},
                   {"children", {{"type", "array"}, {"items", {{"$ref", "#/$defs/element"}}}}}}}};
        Json condition = Json{{"type", "object"},
                              {"properties",
                               {{"field", {{"enum", fields}}},
                                {"is", {}},
                                {"isNot", {}},
                                {"greater", {}},
                                {"less", {}},
                                {"empty", {{"type", "boolean"}}},
                                {"notEmpty", {{"type", "boolean"}}},
                                {"all", {{"type", "array"}, {"items", {{"$ref", "#/$defs/condition"}}}}},
                                {"any", {{"type", "array"}, {"items", {{"$ref", "#/$defs/condition"}}}}},
                                {"not", {{"$ref", "#/$defs/condition"}}}}}};
        return Json{{"element", element}, {"condition", condition}};
    }

    Json CardTemplateSchema()
    {
        return Json{{"type", "object"},
                    {"additionalProperties", false},
                    {"description", "Layout format 2: the card as a tree of elements"},
                    {"properties",
                     {{"root", {{"$ref", "#/$defs/element"}}},
                      {"accessibleName", {{"type", "string"}, {"description", "What Narrator reads for a card"}}}}}};
    }

    // ---- Contrast ------------------------------------------------------------------------------

    namespace
    {
        struct ContrastChecker
        {
            const ResolvedTheme& theme;
            std::vector<ValidationIssue> issues;

            Color Resolve(const std::string& spec, std::string_view fallback) const
            {
                if (spec.empty())
                    return theme.Get(fallback);
                if (spec.front() == '#')
                    return ParseHexColor(spec).value_or(theme.Get(fallback));
                return theme.Get(spec);
            }

            // `background` is what's behind this element, already opaque; `typed` says whether
            // it came from a typed colour.
            void Walk(const TemplateElement& e, const std::string& path, const std::string& state, Color background,
                      bool typedBackground)
            {
                ElementStyle style = e.style;
                if (const auto over = e.states.find(state); !state.empty() && over != e.states.end())
                {
                    if (!over->second.color.empty())
                        style.color = over->second.color;
                    if (!over->second.background.empty())
                        style.background = over->second.background;
                }
                const bool hint = e.type == ElementType::Hint;
                if (!style.background.empty() || hint)
                {
                    background = Composite(
                        Resolve(style.background, hint ? ColorTokens::HintBackground : ColorTokens::CardBackground),
                        background);
                    typedBackground = !style.background.empty() && style.background.front() == '#';
                }
                if (e.type == ElementType::Text || hint)
                {
                    // The hint label is always hintText; text uses its colour or the role's.
                    const std::string colorSpec     = hint ? std::string() : style.color;
                    const std::string_view fallback = hint                ? ColorTokens::HintText
                                                      : e.role == "title" ? ColorTokens::TextPrimary
                                                                          : ColorTokens::TextSecondary;
                    const bool typedColor           = !colorSpec.empty() && colorSpec.front() == '#';
                    const double ratio              = ContrastRatio(Resolve(colorSpec, fallback), background);
                    if ((typedColor || typedBackground) && ratio < kContrastAANormalText)
                    {
                        char ratioText[16];
                        std::snprintf(ratioText, sizeof(ratioText), "%.1f", ratio);
                        issues.push_back({ValidationIssue::Severity::Warning, path + "/style",
                                          "\"" + (e.id.empty() ? std::string("text") : e.id) + "\" has a contrast of " +
                                              ratioText + ":1" + (state.empty() ? "" : " when " + state) + " in the " +
                                              theme.name + " theme; WCAG AA needs 4.5:1"});
                    }
                }
                for (std::size_t i = 0; i < e.children.size(); ++i)
                    Walk(e.children[i], path + "/children/" + std::to_string(i), state, background, typedBackground);
            }
        };
    }

    std::vector<ValidationIssue> CheckTemplateContrast(const CardTemplate& card, const ResolvedTheme& theme,
                                                       const std::string& path)
    {
        ContrastChecker checker{theme, {}};
        // Cards are drawn on the overlay; translucent colours are judged on it as if it were opaque.
        const Color overlay = WithAlpha(theme.Get(ColorTokens::OverlayBackground), 255);
        checker.Walk(card.root, path + "/root", "", Composite(theme.Get(ColorTokens::CardBackground), overlay), false);
        checker.Walk(card.root, path + "/root", "selected", Composite(theme.Get(ColorTokens::CardSelected), overlay),
                     false);
        return std::move(checker.issues);
    }

    // ---- Solving -------------------------------------------------------------------------------

    namespace
    {
        constexpr double kDefaultIcon   = 20;
        constexpr double kDefaultBadges = 18;

        const TextStyle& RoleStyle(const Typography& typography, const std::string& role)
        {
            if (role == "appName")
                return typography.appName;
            if (role == "search")
                return typography.search;
            if (role == "hint")
                return typography.hint;
            return typography.title;
        }

        bool IsSquare(ElementType type)
        {
            return type == ElementType::Icon || type == ElementType::Hint || type == ElementType::Button;
        }

        struct Solver
        {
            const Typography& typography;
            double scale;
            const ConditionFn& visible;
            std::vector<PlacedElement> out;
            const PanelSlots* panel = nullptr; // solving a panel template

            bool Shown(const TemplateElement& e) const
            {
                if (e.visible && visible && !visible(*e.visible))
                    return false;
                if (e.type == ElementType::Search)
                    return panel && panel->searchShown;
                // A container with nothing to show takes no room (no gap either).
                if (e.type == ElementType::Stack && !e.children.empty())
                {
                    return std::any_of(e.children.begin(), e.children.end(),
                                       [&](const TemplateElement& child) { return Shown(child); });
                }
                return true;
            }

            // The content's own size along each axis, negative when it takes what it's given.
            std::pair<double, double> Natural(const TemplateElement& e) const
            {
                const double fill = -1;
                double w = fill, h = fill;
                switch (e.type)
                {
                case ElementType::Text:
                    h = LineHeight(RoleStyle(typography, e.role), scale) * std::max(1, e.lines);
                    break;
                case ElementType::Icon:
                case ElementType::Hint:
                case ElementType::Button: w = h = (e.size > 0 ? e.size : kDefaultIcon) * scale; break;
                case ElementType::Image:
                    if (e.size > 0)
                        w = h = e.size * scale;
                    break;
                case ElementType::Badges: h = (e.size > 0 ? e.size : kDefaultBadges) * scale; break;
                case ElementType::Content:
                    if (panel)
                    {
                        w = panel->contentWidth;
                        h = panel->contentHeight;
                    }
                    break;
                case ElementType::Search:    h = panel ? panel->searchHeight : 40; break;
                case ElementType::Status:    h = LineHeight(typography.hint) + 4; break;
                case ElementType::NoResults: h = LineHeight(typography.title) + 4; break;
                case ElementType::Stack:
                    if (e.direction == StackDirection::Layers && panel)
                    {
                        // A panel's layers are as big as their biggest child (the content, usually).
                        double mw = 0, mh = 0;
                        for (const auto& child : e.children)
                        {
                            if (!Shown(child))
                                continue;
                            const auto [cw, ch] = Size(child, -1, -1);
                            const Edges& m      = child.margin;
                            if (cw >= 0)
                                mw = std::max(mw, cw + (m.left + m.right) * scale);
                            if (ch >= 0)
                                mh = std::max(mh, ch + (m.top + m.bottom) * scale);
                        }
                        w = mw + (e.padding.left + e.padding.right) * scale;
                        h = mh + (e.padding.top + e.padding.bottom) * scale;
                    }
                    else if (e.direction != StackDirection::Layers)
                    {
                        const bool horizontal = e.direction == StackDirection::Horizontal;
                        double main = 0, cross = 0;
                        bool mainFills = false;
                        int shown      = 0;
                        for (const auto& child : e.children)
                        {
                            if (!Shown(child))
                                continue;
                            ++shown;
                            const auto [cw, ch] = Size(child, -1, -1);
                            const double cm     = horizontal ? cw : ch;
                            const double cc     = horizontal ? ch : cw;
                            const Edges& m      = child.margin;
                            if (cm < 0)
                                mainFills = true;
                            else
                                main += cm + (horizontal ? m.left + m.right : m.top + m.bottom) * scale;
                            if (cc >= 0)
                                cross =
                                    std::max(cross, cc + (horizontal ? m.top + m.bottom : m.left + m.right) * scale);
                        }
                        main += std::max(0, shown - 1) * e.spacing * scale;
                        const Edges& p = e.padding;
                        main += (horizontal ? p.left + p.right : p.top + p.bottom) * scale;
                        cross += (horizontal ? p.top + p.bottom : p.left + p.right) * scale;
                        (horizontal ? w : h) = mainFills ? fill : main;
                        (horizontal ? h : w) = cross;
                    }
                    break;
                default: break;
                }
                return {w, h};
            }

            // Width and height given what the parent offers (negative = unknown yet).
            std::pair<double, double> Size(const TemplateElement& e, double availW, double availH) const
            {
                auto [w, h]        = Natural(e);
                const auto resolve = [&](const ElementSize& size, double natural, double available)
                {
                    switch (size.kind)
                    {
                    case ElementSize::Kind::Dips:    return size.value * scale;
                    case ElementSize::Kind::Percent: return available >= 0 ? available * size.value / 100 : -1.0;
                    case ElementSize::Kind::Fill:    return -1.0;
                    default:                         return natural;
                    }
                };
                return {resolve(e.width, w, availW), resolve(e.height, h, availH)};
            }

            void Place(const TemplateElement& e, Rect rect, int depth)
            {
                out.push_back({&e, rect, depth});
                const Edges& p = e.padding;
                const Rect inner{rect.x + p.left * scale, rect.y + p.top * scale,
                                 std::max(0.0, rect.width - (p.left + p.right) * scale),
                                 std::max(0.0, rect.height - (p.top + p.bottom) * scale)};
                if (e.direction == StackDirection::Layers)
                {
                    for (const auto& child : e.children)
                    {
                        if (Shown(child))
                            Layer(child, inner, depth + 1);
                    }
                    return;
                }
                const bool horizontal   = e.direction == StackDirection::Horizontal;
                const double mainSize   = horizontal ? inner.width : inner.height;
                const double crossAvail = horizontal ? inner.height : inner.width;

                struct Item
                {
                    const TemplateElement* element;
                    double main;  // < 0: shares the rest
                    double share; // when main < 0
                    double cross; // < 0: stretches
                };
                std::vector<Item> items;
                double used = 0, shares = 0;
                for (const auto& child : e.children)
                {
                    if (!Shown(child))
                        continue;
                    const auto [cw, ch] =
                        Size(child, horizontal ? inner.width : inner.width, horizontal ? inner.height : inner.height);
                    const Edges& m          = child.margin;
                    const double marginMain = (horizontal ? m.left + m.right : m.top + m.bottom) * scale;
                    double main             = horizontal ? cw : ch;
                    double cross            = horizontal ? ch : cw;
                    if (IsSquare(child.type) && main >= 0 && cross >= 0)
                    {
                        // A square squeezed across the stack shrinks along it too.
                        const double crossRoom =
                            crossAvail - (horizontal ? m.top + m.bottom : m.left + m.right) * scale;
                        main = cross = std::max(0.0, std::min(main, crossRoom));
                    }
                    const ElementSize& mainSpec = horizontal ? child.width : child.height;
                    double share                = mainSpec.kind == ElementSize::Kind::Fill ? mainSpec.value : 1;
                    if (main >= 0)
                        used += main + marginMain;
                    else
                    {
                        used += marginMain;
                        shares += share;
                    }
                    items.push_back({&child, main, share, cross});
                }
                if (items.size() > 1)
                    used += static_cast<double>(items.size() - 1) * e.spacing * scale;
                const double rest = std::max(0.0, mainSize - used);
                double at         = horizontal ? inner.x : inner.y;
                for (const auto& item : items)
                {
                    const TemplateElement& child = *item.element;
                    const Edges& m               = child.margin;
                    double main = item.main >= 0 ? item.main : (shares > 0 ? rest * item.share / shares : 0);
                    const double crossMarginStart = (horizontal ? m.top : m.left) * scale;
                    const double crossMarginEnd   = (horizontal ? m.bottom : m.right) * scale;
                    const double crossRoom        = std::max(0.0, crossAvail - crossMarginStart - crossMarginEnd);
                    double cross                  = item.cross < 0 || child.align == ElementAlign::Stretch
                                                        ? crossRoom
                                                        : std::min(item.cross, crossRoom);
                    if (IsSquare(child.type) && item.cross >= 0)
                    {
                        cross = std::min(cross, crossRoom);
                        main  = std::min(main, cross); // a square stays square when squeezed
                        cross = main;
                    }
                    const double crossStart = (horizontal ? inner.y : inner.x) + crossMarginStart;
                    double crossAt          = crossStart;
                    if (child.align == ElementAlign::Center)
                        crossAt = crossStart + (crossRoom - cross) / 2;
                    else if (child.align == ElementAlign::End)
                        crossAt = crossStart + crossRoom - cross;
                    at += (horizontal ? m.left : m.top) * scale;
                    const Rect r = horizontal ? Rect{at, crossAt, std::max(0.0, main), std::max(0.0, cross)}
                                              : Rect{crossAt, at, std::max(0.0, cross), std::max(0.0, main)};
                    Place(child, r, depth + 1);
                    at += main + (horizontal ? m.right : m.bottom) * scale + e.spacing * scale;
                }
            }

            void Layer(const TemplateElement& child, const Rect& inner, int depth)
            {
                const Edges& m     = child.margin;
                const double roomW = std::max(0.0, inner.width - (m.left + m.right) * scale);
                const double roomH = std::max(0.0, inner.height - (m.top + m.bottom) * scale);
                auto [w, h]        = Size(child, inner.width, inner.height);
                w                  = w < 0 ? roomW : std::min(w, roomW);
                h                  = h < 0 ? roomH : std::min(h, roomH);
                if (IsSquare(child.type))
                    w = h = std::min(w, h);
                const int column = static_cast<int>(child.anchor) % 3; // 0 left, 1 centre, 2 right
                const int row    = static_cast<int>(child.anchor) / 3; // 0 top, 1 middle, 2 bottom
                const double x   = inner.x + m.left * scale +
                                   (column == 0   ? 0
                                    : column == 1 ? (roomW - w) / 2
                                                  : roomW - w);
                const double y   = inner.y + m.top * scale + (row == 0 ? 0 : row == 1 ? (roomH - h) / 2 : roomH - h);
                Place(child, {x, y, w, h}, depth);
            }
        };
    }

    std::vector<PlacedElement> SolveTemplate(const CardTemplate& card, const Typography& typography, double width,
                                             double height, double scale, const ConditionFn& visible)
    {
        Solver solver{typography, scale, visible, {}};
        if (solver.Shown(card.root) || card.root.children.empty())
            solver.Place(card.root, {0, 0, std::max(0.0, width), std::max(0.0, height)}, 0);
        return std::move(solver.out);
    }

    std::pair<double, double> PanelSize(const CardTemplate& panel, const Typography& typography,
                                        const PanelSlots& slots)
    {
        const ConditionFn none;
        Solver solver{typography, 1.0, none, {}, &slots};
        auto [w, h] = solver.Size(panel.root, -1, -1);
        return {std::max(w, slots.contentWidth), std::max(h, slots.contentHeight)};
    }

    std::vector<PlacedElement> SolvePanel(const CardTemplate& panel, const Typography& typography, double width,
                                          double height, const PanelSlots& slots)
    {
        const ConditionFn none;
        Solver solver{typography, 1.0, none, {}, &slots};
        solver.Place(panel.root, {0, 0, std::max(0.0, width), std::max(0.0, height)}, 0);
        return std::move(solver.out);
    }

    // ---- v1 → v2 -------------------------------------------------------------------------------

    namespace
    {
        TemplateElement Make(std::string id, ElementType type)
        {
            TemplateElement e;
            e.id   = std::move(id);
            e.type = type;
            if (type == ElementType::Stack)
                e.direction = StackDirection::Horizontal;
            return e;
        }
        TemplateElement Stack(std::string id, StackDirection direction, double spacing)
        {
            auto e      = Make(std::move(id), ElementType::Stack);
            e.direction = direction;
            e.spacing   = spacing;
            return e;
        }
        TemplateElement Text(std::string id, std::string format, std::string role, int lines)
        {
            auto e  = Make(std::move(id), ElementType::Text);
            e.text  = std::move(format);
            e.role  = std::move(role);
            e.lines = std::max(1, lines);
            return e;
        }
        TemplateElement Square(std::string id, ElementType type, double size)
        {
            auto e = Make(std::move(id), type);
            e.size = size;
            return e;
        }
        TemplateElement CloseButton()
        {
            auto e    = Square("close", ElementType::Button, 20);
            e.command = "window.close";
            e.glyph   = "E711";
            return e;
        }
    }

    CardTemplate PanelFromV1(const LayoutDefinition& layout)
    {
        // Layers: the search bar and cards in a padded column, and the status chip in the
        // top-right corner over them, where the v1 overlay draws it.
        CardTemplate panel;
        panel.kind           = TemplateKind::Panel;
        panel.root           = Make("panel", ElementType::Stack);
        panel.root.direction = StackDirection::Layers;
        const double m       = layout.placement.margin;
        auto frame           = Stack("frame", StackDirection::Vertical, layout.card.spacing);
        frame.padding        = {m, m, m, m};
        auto search          = Make("search", ElementType::Search);
        search.align         = ElementAlign::Stretch;
        auto content         = Make("content", ElementType::Content);
        content.align        = ElementAlign::Stretch;
        if (layout.search.position == SearchPosition::Top)
            frame.children = {std::move(search), std::move(content)};
        else
            frame.children = {std::move(content), std::move(search)};
        auto status         = Make("status", ElementType::Status);
        status.anchor       = ElementAnchor::TopRight;
        status.margin       = {0, 6, 8, 0};
        panel.root.children = {std::move(frame), std::move(status)};
        return panel;
    }

    CardTemplate TemplateFromV1(const LayoutDefinition& layout, const Typography& typography)
    {
        const auto& card      = layout.card;
        const bool hasIcon    = card.Has(CardElement::Icon);
        const bool hasTitle   = card.Has(CardElement::Title);
        const bool hasAppName = card.Has(CardElement::AppName);
        const bool hasPreview = card.Has(CardElement::Preview);
        const bool hasBadges  = card.Has(CardElement::Badges);
        const bool hasClose   = card.Has(CardElement::CloseButton);
        const bool hasHint    = card.Has(CardElement::HintKey);
        constexpr double kGap = 6;
        const double pad      = card.padding;

        CardTemplate result;
        TemplateElement& root = result.root;
        const auto title      = [&] { return Text("title", "{title}", "title", card.titleLines); };
        const auto appName    = [&] { return Text("appName", "{appName}", "appName", 1); };

        if (card.iconPosition == IconPosition::Left)
        {
            // One row: [hint] [icon] [title / app name] [badges] [close]
            root         = Stack("card", StackDirection::Horizontal, kGap);
            root.padding = {pad, pad, pad, pad};
            if (hasHint)
                root.children.push_back(Square("hint", ElementType::Hint, 20));
            if (hasIcon)
                root.children.push_back(Square("icon", ElementType::Icon, card.iconSize > 0 ? card.iconSize : 32));
            const double titleH   = LineHeight(typography.title, 1) * std::max(1, card.titleLines);
            const double appNameH = LineHeight(typography.appName, 1);
            if (hasTitle || hasAppName)
            {
                // Two lines when they fit, else side by side with the app name taking a third.
                const bool twoLines = !(hasTitle && hasAppName) || card.height - 2 * pad >= titleH + appNameH;
                // (ComputeCardContent decides from the same design height.)
                auto text  = Stack("text", twoLines ? StackDirection::Vertical : StackDirection::Horizontal,
                                   twoLines ? 0 : kGap);
                text.width = {ElementSize::Kind::Fill, 1};
                text.align = ElementAlign::Stretch;
                if (twoLines)
                    text.align = ElementAlign::Center;
                if (hasTitle)
                {
                    auto t = title();
                    if (!twoLines)
                        t.width = {ElementSize::Kind::Fill, 2};
                    text.children.push_back(std::move(t));
                }
                if (hasAppName)
                {
                    auto a = appName();
                    if (!twoLines)
                        a.width = {ElementSize::Kind::Fill, 1};
                    text.children.push_back(std::move(a));
                }
                if (twoLines)
                {
                    for (auto& child : text.children)
                    {
                        child.width = {ElementSize::Kind::Fill, 1};
                        child.align = ElementAlign::Stretch;
                    }
                }
                root.children.push_back(std::move(text));
            }
            if (hasBadges)
            {
                auto badges  = Make("badges", ElementType::Badges);
                badges.width = {ElementSize::Kind::Dips, 64};
                root.children.push_back(std::move(badges));
            }
            if (hasClose)
                root.children.push_back(CloseButton());
            return result;
        }

        if (hasPreview)
        {
            // A header row (icon, title, close), the app name, then the preview filling the rest
            // with the hint key and badges over it.
            root         = Stack("card", StackDirection::Vertical, kGap);
            root.padding = {pad, pad, pad, pad};
            auto header  = Stack("header", StackDirection::Horizontal, kGap);
            header.align = ElementAlign::Stretch;
            if (hasIcon)
                header.children.push_back(Square("icon", ElementType::Icon, card.iconSize > 0 ? card.iconSize : 20));
            if (hasTitle)
            {
                auto t  = title();
                t.width = {ElementSize::Kind::Fill, 1};
                header.children.push_back(std::move(t));
            }
            if (hasClose)
                header.children.push_back(CloseButton());
            if (!header.children.empty())
                root.children.push_back(std::move(header));
            if (hasAppName)
            {
                auto a  = appName();
                a.align = ElementAlign::Stretch;
                root.children.push_back(std::move(a));
            }
            auto preview   = Make("preview", ElementType::Thumbnail);
            preview.height = {ElementSize::Kind::Fill, 1};
            preview.align  = ElementAlign::Stretch;
            if (hasHint)
            {
                auto hint   = Square("hint", ElementType::Hint, 20);
                hint.margin = {kGap, kGap, 0, 0};
                preview.children.push_back(std::move(hint));
            }
            if (hasBadges)
            {
                auto badges   = Make("badges", ElementType::Badges);
                badges.anchor = ElementAnchor::BottomLeft;
                badges.margin = {kGap, 0, kGap, kGap};
                preview.children.push_back(std::move(badges));
            }
            root.children.push_back(std::move(preview));
            return result;
        }

        // A large centred icon with the title and app name under it; hint, close and badges in
        // the corners.
        root           = Make("card", ElementType::Stack);
        root.direction = StackDirection::Layers;
        root.padding   = {pad, pad, pad, pad};
        auto column    = Stack("column", StackDirection::Vertical, kGap);
        column.width   = {ElementSize::Kind::Fill, 1};
        column.height  = {ElementSize::Kind::Fill, 1};
        if (hasIcon)
        {
            auto box    = Stack("iconBox", StackDirection::Layers, 0);
            box.height  = {ElementSize::Kind::Fill, 1};
            box.align   = ElementAlign::Stretch;
            auto icon   = Square("icon", ElementType::Icon, card.iconSize > 0 ? card.iconSize : 64);
            icon.anchor = ElementAnchor::Center;
            box.children.push_back(std::move(icon));
            column.children.push_back(std::move(box));
        }
        if (hasTitle || hasAppName)
        {
            auto text  = Stack("text", StackDirection::Vertical, 0);
            text.align = ElementAlign::Stretch;
            if (hasTitle)
            {
                auto t  = title();
                t.align = ElementAlign::Stretch;
                text.children.push_back(std::move(t));
            }
            if (hasAppName)
            {
                auto a  = appName();
                a.align = ElementAlign::Stretch;
                text.children.push_back(std::move(a));
            }
            column.children.push_back(std::move(text));
        }
        root.children.push_back(std::move(column));
        if (hasHint)
            root.children.push_back(Square("hint", ElementType::Hint, 20));
        if (hasClose)
        {
            auto close   = CloseButton();
            close.anchor = ElementAnchor::TopRight;
            root.children.push_back(std::move(close));
        }
        if (hasBadges)
        {
            auto badges   = Make("badges", ElementType::Badges);
            badges.margin = {0, hasHint ? 20 + kGap : 0, 0, 0};
            root.children.push_back(std::move(badges));
        }
        return result;
    }
}
