#include "Layout.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>

#include "Background.h"
#include "CardTemplate.h"
#include "JsonReader.h"

namespace AltTabPlus::Customization
{
    // ---- Small helpers ------------------------------------------------------------------------

    namespace
    {
        // card.iconSize for v2 templates: icons that don't set their own size.
        void ApplyIconSize(TemplateElement& element, double size)
        {
            if (element.type == ElementType::Icon && element.size <= 0)
                element.size = size;
            for (auto& child : element.children)
                ApplyIconSize(child, size);
        }
    }

    bool LayoutDefinition::Card::Has(CardElement element) const
    {
        return std::find(elements.begin(), elements.end(), element) != elements.end();
    }

    bool Rect::Intersects(const Rect& other, double epsilon) const noexcept
    {
        return x < other.Right() - epsilon && other.x < Right() - epsilon && y < other.Bottom() - epsilon &&
               other.y < Bottom() - epsilon;
    }

    bool Rect::Contains(const Rect& other, double epsilon) const noexcept
    {
        return other.x >= x - epsilon && other.y >= y - epsilon && other.Right() <= Right() + epsilon &&
               other.Bottom() <= Bottom() + epsilon;
    }

    Rect ToPhysical(const Rect& rect, double dpiScale)
    {
        const double left   = std::floor(rect.x * dpiScale);
        const double top    = std::floor(rect.y * dpiScale);
        const double right  = std::ceil(rect.Right() * dpiScale);
        const double bottom = std::ceil(rect.Bottom() * dpiScale);
        return Rect{left, top, right - left, bottom - top};
    }

    namespace
    {
        // ---- Names ------------------------------------------------------------------------

        template <class E> using Names = std::initializer_list<std::pair<std::string_view, E>>;

        const Names<Arrangement> kArrangements = {
            {"list", Arrangement::List},           {"row", Arrangement::Row},
            {"grid", Arrangement::Grid},           {"wrap", Arrangement::Wrap},
            {"filmstrip", Arrangement::Filmstrip}, {"spread", Arrangement::Spread},
            {"canvas", Arrangement::Canvas},       {"carousel", Arrangement::Carousel}};
        const Names<CarouselShape> kCarouselShapes = {{"row", CarouselShape::Row}, {"stack", CarouselShape::Stack}};
        const Names<MonitorRule> kMonitors         = {{"foreground", MonitorRule::Foreground},
                                                      {"cursor", MonitorRule::Cursor},
                                                      {"primary", MonitorRule::Primary},
                                                      {"each", MonitorRule::Each}};
        const Names<Anchor> kAnchors               = {{"center", Anchor::Center}, {"top", Anchor::Top},
                                                      {"bottom", Anchor::Bottom}, {"left", Anchor::Left},
                                                      {"right", Anchor::Right},   {"cursor", Anchor::Cursor}};
        const Names<Overflow> kOverflows           = {{"scroll", Overflow::Scroll}, {"shrink", Overflow::Shrink}};
        const Names<GroupBy> kGroupBys             = {{"none", GroupBy::None},
                                                      {"app", GroupBy::App},
                                                      {"monitor", GroupBy::Monitor},
                                                      {"desktop", GroupBy::Desktop}};
        const Names<SearchMode> kSearchModes       = {
            {"hidden", SearchMode::Hidden}, {"onType", SearchMode::OnType}, {"always", SearchMode::Always}};
        const Names<SearchPosition> kSearchPositions = {{"top", SearchPosition::Top},
                                                        {"bottom", SearchPosition::Bottom}};
        const Names<PreviewQuality> kQualities       = {
            {"live", PreviewQuality::Live}, {"snapshot", PreviewQuality::Snapshot}, {"icon", PreviewQuality::Icon}};
        const Names<CardElement> kElements = {
            {"icon", CardElement::Icon},       {"title", CardElement::Title},
            {"appName", CardElement::AppName}, {"preview", CardElement::Preview},
            {"badges", CardElement::Badges},   {"closeButton", CardElement::CloseButton},
            {"hintKey", CardElement::HintKey}};
        const Names<IconPosition> kIconPositions = {{"left", IconPosition::Left}, {"top", IconPosition::Top}};

        template <class E> std::string NameOf(const Names<E>& names, E value)
        {
            for (const auto& [name, v] : names)
            {
                if (v == value)
                    return std::string(name);
            }
            return {};
        }

        bool ReadLength(JsonReader& read, const Json& object, std::string_view key, const std::string& path,
                        Length& out)
        {
            read.Describe(
                JsonReader::Child(path, key),
                Json{{"anyOf",
                      {Json{{"type", "number"}, {"exclusiveMinimum", 0}, {"maximum", 20000}},
                       Json{{"type", "string"}, {"pattern", "^[0-9]+(\\.[0-9]+)?%$"}}}},
                     {"description", "A size in DIPs (e.g. 900) or a percentage of the screen (e.g. \"80%\")"}});
            auto found = object.find(std::string(key));
            if (found == object.end())
            {
                return false;
            }
            const std::string where = JsonReader::Child(path, key);
            if (found->is_number())
            {
                const double value = found->get<double>();
                if (value <= 0 || value > 20000)
                {
                    read.Error(where, "must be between 1 and 20000");
                    return false;
                }
                out = {value, false};
                return true;
            }
            if (found->is_string())
            {
                const std::string text = found->get<std::string>();
                if (!text.empty() && text.back() == '%')
                {
                    try
                    {
                        std::size_t used   = 0;
                        const double value = std::stod(text.substr(0, text.size() - 1), &used);
                        if (used == text.size() - 1 && value > 0 && value <= 100)
                        {
                            out = {value, true};
                            return true;
                        }
                    }
                    catch (...)
                    {
                    }
                }
            }
            read.Error(where, "must be a size in DIPs (e.g. 900) or a percentage (e.g. \"80%\")");
            return false;
        }

        // ---- Geometry helpers ---------------------------------------------------------------

        struct Frame
        {
            double availWidth  = 0; // for content
            double availHeight = 0;
            double searchBlock = 0; // search bar height + gap, 0 if hidden
            bool search        = false;
        };

        const Typography& TypographyOf(const GeometryInput& input)
        {
            static const Typography defaults;
            return input.typography ? *input.typography : defaults;
        }

        PanelSlots Slots(const LayoutDefinition& layout, bool search, double width, double height)
        {
            PanelSlots slots;
            slots.contentWidth  = width;
            slots.contentHeight = height;
            slots.searchHeight  = layout.search.height;
            slots.searchShown   = search;
            return slots;
        }

        Frame MakeFrame(const LayoutDefinition& layout, const GeometryInput& input)
        {
            const auto& p = layout.placement;
            const double maxWidth =
                std::min(p.maxWidth.Resolve(input.workArea.width), input.workArea.width - 2 * p.screenMargin);
            const double maxHeight =
                std::min(p.maxHeight.Resolve(input.workArea.height), input.workArea.height - 2 * p.screenMargin);
            Frame frame;
            frame.search      = layout.search.mode == SearchMode::Always ||
                                (layout.search.mode == SearchMode::OnType && input.searchVisible);
            frame.searchBlock = frame.search ? layout.search.height + layout.card.spacing : 0;
            frame.availWidth  = std::max(0.0, maxWidth - 2 * p.margin);
            frame.availHeight = std::max(0.0, maxHeight - 2 * p.margin - frame.searchBlock);
            if (layout.panelTemplate)
            {
                // What the panel needs around empty content is what the cards can't have.
                const auto [chromeW, chromeH] =
                    PanelSize(*layout.panelTemplate, TypographyOf(input), Slots(layout, frame.search, 0, 0));
                frame.availWidth  = std::max(0.0, maxWidth - chromeW);
                frame.availHeight = std::max(0.0, maxHeight - chromeH);
            }
            return frame;
        }

        // Wraps a viewport size into the overlay, search bar and position.
        void Finish(LayoutGeometry& g, const LayoutDefinition& layout, const GeometryInput& input, const Frame& frame,
                    double viewportWidth, double viewportHeight)
        {
            const auto& p          = layout.placement;
            double width           = viewportWidth + 2 * p.margin;
            double height          = viewportHeight + 2 * p.margin + frame.searchBlock;
            const PanelSlots slots = Slots(layout, frame.search, viewportWidth, viewportHeight);
            if (layout.panelTemplate)
                std::tie(width, height) = PanelSize(*layout.panelTemplate, TypographyOf(input), slots);
            const Rect& work     = input.workArea;
            const double minX    = work.x + p.screenMargin;
            const double minY    = work.y + p.screenMargin;
            const double maxX    = std::max(minX, work.Right() - p.screenMargin - width);
            const double maxY    = std::max(minY, work.Bottom() - p.screenMargin - height);
            const double centreX = work.x + (work.width - width) / 2;
            const double centreY = work.y + (work.height - height) / 2;
            double x = centreX, y = centreY;
            switch (p.anchor)
            {
            case Anchor::Center: break;
            case Anchor::Top:    y = minY; break;
            case Anchor::Bottom: y = maxY; break;
            case Anchor::Left:   x = minX; break;
            case Anchor::Right:  x = maxX; break;
            case Anchor::Cursor:
                x = std::clamp(input.cursorX - width / 2, minX, maxX);
                y = std::clamp(input.cursorY - height / 2, minY, maxY);
                break;
            }
            g.overlay = Rect{x, y, width, height};

            if (layout.panelTemplate)
            {
                g.content = Rect{p.margin, p.margin, viewportWidth, viewportHeight};
                for (const auto& placed : SolvePanel(*layout.panelTemplate, TypographyOf(input), width, height, slots))
                {
                    const Rect& r = placed.rect;
                    switch (placed.element->type)
                    {
                    case ElementType::Content:
                        // The cards keep their own size, centred in whatever room the panel gives.
                        g.content =
                            Rect{r.x + std::max(0.0, r.width - viewportWidth) / 2,
                                 r.y + std::max(0.0, r.height - viewportHeight) / 2, viewportWidth, viewportHeight};
                        break;
                    case ElementType::Search:    g.searchBar = r; break;
                    case ElementType::Status:    g.status = r; break;
                    case ElementType::NoResults: g.noResults = r; break;
                    default:                     break;
                    }
                }
                return;
            }

            const bool top = layout.search.position == SearchPosition::Top;
            if (frame.search)
            {
                const double searchY = top ? p.margin : p.margin + viewportHeight + layout.card.spacing;
                g.searchBar          = Rect{p.margin, searchY, viewportWidth, layout.search.height};
            }
            g.content = Rect{p.margin, p.margin + (top ? frame.searchBlock : 0), viewportWidth, viewportHeight};
        }

        // Rows of equal cards, centred, in group order. Returns the content extent.
        void PlaceRows(LayoutGeometry& g, const std::vector<GeometryItem>& items, int columns, double cardWidth,
                       double cardHeight, double spacing, bool grouped, double headerHeight)
        {
            g.items.assign(items.size(), Rect{});
            g.headers.clear();
            const double rowWidth = columns * cardWidth + (columns - 1) * spacing;
            double y              = 0;
            int rows              = 0;
            std::size_t i         = 0;
            while (i < items.size())
            {
                std::size_t end = i;
                while (end < items.size() && (!grouped || items[end].group == items[i].group))
                {
                    ++end;
                }
                if (grouped)
                {
                    g.headers.push_back({items[i].group, Rect{0, y, rowWidth, headerHeight}});
                    y += headerHeight;
                }
                for (std::size_t rowStart = i; rowStart < end; rowStart += static_cast<std::size_t>(columns))
                {
                    const std::size_t count = std::min<std::size_t>(columns, end - rowStart);
                    const double width      = count * cardWidth + (count - 1) * spacing;
                    double x                = (rowWidth - width) / 2;
                    for (std::size_t k = 0; k < count; ++k)
                    {
                        g.items[rowStart + k] = Rect{x, y, cardWidth, cardHeight};
                        x += cardWidth + spacing;
                    }
                    y += cardHeight + spacing;
                    ++rows;
                }
                i = end;
            }
            g.rows          = rows;
            g.columns       = columns;
            g.contentWidth  = rowWidth;
            g.contentHeight = items.empty() ? 0 : y - spacing;
        }

        int LargestGroup(const std::vector<GeometryItem>& items, bool grouped)
        {
            if (!grouped)
            {
                return static_cast<int>(items.size());
            }
            int largest = 0, run = 0;
            for (std::size_t i = 0; i < items.size(); ++i)
            {
                run     = (i > 0 && items[i].group == items[i - 1].group) ? run + 1 : 1;
                largest = std::max(largest, run);
            }
            return largest;
        }

        void Grid(LayoutGeometry& g, const LayoutDefinition& layout, const GeometryInput& input, const Frame& frame,
                  bool singleColumn)
        {
            const auto& c        = layout.card;
            const auto& p        = layout.placement;
            const double spacing = c.spacing;
            const bool grouped   = layout.groupBy != GroupBy::None;
            const int count      = static_cast<int>(input.items.size());

            const auto place = [&](double scale)
            {
                const double cardWidth  = singleColumn ? std::min(c.width * scale, frame.availWidth) : c.width * scale;
                const double cardHeight = c.height * scale;
                int columns             = 1;
                if (!singleColumn)
                {
                    const int fit =
                        std::max(1, static_cast<int>(std::floor((frame.availWidth + spacing) / (cardWidth + spacing))));
                    columns =
                        std::max(1, std::min({fit, p.maxColumns, std::max(1, LargestGroup(input.items, grouped))}));
                }
                PlaceRows(g, input.items, columns, cardWidth, cardHeight, spacing, grouped, layout.sectionHeaderHeight);
                return cardHeight;
            };

            double cardHeight = place(1.0);
            // Visible height: limited by the space and, without sections, by maxRows.
            const auto limit = [&](double rowHeight)
            {
                double cap = frame.availHeight;
                if (!grouped)
                {
                    cap = std::min(cap, p.maxRows * (rowHeight + spacing) - spacing);
                }
                return cap;
            };

            if (g.contentHeight > limit(cardHeight) && p.overflow == Overflow::Shrink)
            {
                for (double scale = 0.95; scale >= 0.25; scale -= 0.05)
                {
                    cardHeight = place(scale);
                    g.scale    = scale;
                    if (g.contentHeight <= frame.availHeight)
                    {
                        break;
                    }
                }
            }
            const double cap      = g.scale < 1.0 ? frame.availHeight : limit(cardHeight);
            double viewportHeight = g.contentHeight;
            if (g.contentHeight > cap)
            {
                g.scrolls      = true;
                viewportHeight = cap;
            }
            g.cardSpacing = spacing;
            Finish(g, layout, input, frame, count == 0 ? std::min(c.width, frame.availWidth) : g.contentWidth,
                   viewportHeight);
        }

        void Row(LayoutGeometry& g, const LayoutDefinition& layout, const GeometryInput& input, const Frame& frame)
        {
            const auto& c        = layout.card;
            const double spacing = c.spacing;
            const auto count     = static_cast<double>(input.items.size());
            double scale         = std::min(1.0, frame.availHeight / c.height);
            const double natural = count * c.width * scale + std::max(0.0, count - 1) * spacing;
            if (natural > frame.availWidth && layout.placement.overflow == Overflow::Shrink && count > 0)
            {
                scale = std::max(0.25, (frame.availWidth - (count - 1) * spacing) / (count * c.width));
            }
            g.scale                 = scale;
            const double cardWidth  = c.width * scale;
            const double cardHeight = c.height * scale;
            g.items.clear();
            double x = 0;
            for (std::size_t i = 0; i < input.items.size(); ++i)
            {
                g.items.push_back(Rect{x, 0, cardWidth, cardHeight});
                x += cardWidth + spacing;
            }
            g.columns            = static_cast<int>(input.items.size());
            g.rows               = input.items.empty() ? 0 : 1;
            g.contentWidth       = input.items.empty() ? 0 : x - spacing;
            g.contentHeight      = input.items.empty() ? 0 : cardHeight;
            g.cardSpacing        = spacing;
            double viewportWidth = g.contentWidth;
            if (g.contentWidth > frame.availWidth)
            {
                g.scrolls     = true; // horizontal
                viewportWidth = frame.availWidth;
            }
            Finish(g, layout, input, frame, viewportWidth, g.contentHeight);
        }

        void Wrap(LayoutGeometry& g, const LayoutDefinition& layout, const GeometryInput& input, const Frame& frame)
        {
            const auto& c        = layout.card;
            const auto& p        = layout.placement;
            const double spacing = c.spacing;

            const auto place = [&](double scale)
            {
                const double height = c.height * scale;
                std::vector<double> widths;
                for (const auto& item : input.items)
                {
                    widths.push_back(std::clamp(height * item.aspect, height * 0.6, height * 2.4));
                }
                // Greedy line breaking, then centre each line.
                g.items.assign(input.items.size(), Rect{});
                std::vector<std::pair<std::size_t, std::size_t>> lines;
                std::size_t start = 0;
                double lineWidth  = 0;
                for (std::size_t i = 0; i < widths.size(); ++i)
                {
                    const double add   = (i == start ? 0 : spacing) + widths[i];
                    const bool tooWide = i > start && (lineWidth + add > frame.availWidth ||
                                                       static_cast<int>(i - start) >= p.maxColumns);
                    if (tooWide)
                    {
                        lines.push_back({start, i});
                        start     = i;
                        lineWidth = widths[i];
                    }
                    else
                    {
                        lineWidth += add;
                    }
                }
                if (start < widths.size())
                {
                    lines.push_back({start, widths.size()});
                }
                double widest = 0;
                for (const auto& [from, to] : lines)
                {
                    double width = 0;
                    for (std::size_t i = from; i < to; ++i)
                        width += widths[i] + (i > from ? spacing : 0);
                    widest = std::max(widest, width);
                }
                double y = 0;
                for (const auto& [from, to] : lines)
                {
                    double width = 0;
                    for (std::size_t i = from; i < to; ++i)
                        width += widths[i] + (i > from ? spacing : 0);
                    double x = (widest - width) / 2;
                    for (std::size_t i = from; i < to; ++i)
                    {
                        g.items[i] = Rect{x, y, widths[i], height};
                        x += widths[i] + spacing;
                    }
                    y += height + spacing;
                }
                g.rows          = static_cast<int>(lines.size());
                g.columns       = lines.empty() ? 0 : static_cast<int>(lines.front().second - lines.front().first);
                g.contentWidth  = widest;
                g.contentHeight = lines.empty() ? 0 : y - spacing;
                return height;
            };

            double height  = place(1.0);
            const auto cap = [&](double h) { return std::min(frame.availHeight, p.maxRows * (h + spacing) - spacing); };
            if (g.contentHeight > cap(height) && p.overflow == Overflow::Shrink)
            {
                for (double scale = 0.95; scale >= 0.25; scale -= 0.05)
                {
                    height  = place(scale);
                    g.scale = scale;
                    if (g.contentHeight <= frame.availHeight)
                        break;
                }
            }
            const double limit    = g.scale < 1.0 ? frame.availHeight : cap(height);
            double viewportHeight = g.contentHeight;
            if (g.contentHeight > limit)
            {
                g.scrolls      = true;
                viewportHeight = limit;
            }
            g.cardSpacing = spacing;
            Finish(g, layout, input, frame, g.contentWidth, viewportHeight);
        }

        // Fits an aspect ratio inside a box, centred.
        Rect Fit(double aspect, const Rect& box)
        {
            double width  = box.width;
            double height = width / aspect;
            if (height > box.height)
            {
                height = box.height;
                width  = height * aspect;
            }
            return Rect{box.x + (box.width - width) / 2, box.y + (box.height - height) / 2, width, height};
        }

        // Spread: the column count that shows every preview as large as possible.
        void SpreadInto(std::vector<Rect>& out, const std::vector<std::size_t>& which,
                        const std::vector<GeometryItem>& items, double width, double height, double spacing)
        {
            const std::size_t n = which.size();
            if (n == 0 || width <= 0 || height <= 0)
            {
                return;
            }
            std::size_t bestColumns = 1;
            double bestScore        = -1;
            for (std::size_t k = 1; k <= n; ++k)
            {
                const std::size_t rows = (n + k - 1) / k;
                const double cellW     = (width - (k - 1) * spacing) / k;
                const double cellH     = (height - (rows - 1) * spacing) / rows;
                if (cellW <= 0 || cellH <= 0)
                    continue;
                double score = 0;
                for (std::size_t index : which)
                {
                    const Rect fitted = Fit(items[index].aspect, Rect{0, 0, cellW, cellH});
                    score += fitted.width * fitted.height;
                }
                if (score > bestScore)
                {
                    bestScore   = score;
                    bestColumns = k;
                }
            }
            const std::size_t rows = (n + bestColumns - 1) / bestColumns;
            const double cellW     = (width - (bestColumns - 1) * spacing) / bestColumns;
            const double cellH     = (height - (rows - 1) * spacing) / rows;
            for (std::size_t row = 0; row < rows; ++row)
            {
                const std::size_t from  = row * bestColumns;
                const std::size_t count = std::min(bestColumns, n - from);
                const double rowWidth   = count * cellW + (count - 1) * spacing;
                double x                = (width - rowWidth) / 2;
                const double y          = row * (cellH + spacing);
                for (std::size_t k = 0; k < count; ++k)
                {
                    const std::size_t index = which[from + k];
                    out[index]              = Fit(items[index].aspect, Rect{x, y, cellW, cellH});
                    x += cellW + spacing;
                }
            }
        }

        void Spread(LayoutGeometry& g, const LayoutDefinition& layout, const GeometryInput& input, const Frame& frame)
        {
            std::vector<std::size_t> all(input.items.size());
            for (std::size_t i = 0; i < all.size(); ++i)
                all[i] = i;
            g.items.assign(input.items.size(), Rect{});
            SpreadInto(g.items, all, input.items, frame.availWidth, frame.availHeight, layout.card.spacing);
            g.contentWidth  = frame.availWidth;
            g.contentHeight = frame.availHeight;
            g.cardSpacing   = layout.card.spacing;
            Finish(g, layout, input, frame, frame.availWidth, frame.availHeight);
        }

        void Canvas(LayoutGeometry& g, const LayoutDefinition& layout, const GeometryInput& input, const Frame& frame)
        {
            const double width  = frame.availWidth;
            const double height = frame.availHeight;
            const double snap   = layout.canvasSnap;
            const auto snapTo   = [snap](double v) { return snap > 0 ? std::round(v / snap) * snap : v; };
            g.items.assign(input.items.size(), Rect{});
            std::vector<std::size_t> unplaced;
            for (std::size_t i = 0; i < input.items.size(); ++i)
            {
                const auto& saved = input.items[i].canvasPosition;
                if (!saved)
                {
                    unplaced.push_back(i);
                    continue;
                }
                double w   = std::clamp(snapTo(saved->width * width), 40.0, width);
                double h   = std::clamp(snapTo(saved->height * height), 30.0, height);
                double x   = std::clamp(snapTo(saved->x * width), 0.0, width - w);
                double y   = std::clamp(snapTo(saved->y * height), 0.0, height - h);
                g.items[i] = Rect{x, y, w, h};
            }
            // Windows without a saved spot are laid out like the Preview Wall until moved.
            SpreadInto(g.items, unplaced, input.items, width, height, layout.card.spacing);
            g.contentWidth  = width;
            g.contentHeight = height;
            g.cardSpacing   = layout.card.spacing;
            Finish(g, layout, input, frame, width, height);
        }

        void Filmstrip(LayoutGeometry& g, const LayoutDefinition& layout, const GeometryInput& input,
                       const Frame& frame)
        {
            const auto& c          = layout.card;
            const double spacing   = c.spacing;
            const double width     = frame.availWidth;
            const double height    = frame.availHeight;
            const double stripH    = std::min(c.height, height * (1.0 - layout.filmstripFeaturedFraction));
            const double scale     = c.height > 0 ? stripH / c.height : 1.0;
            const double cardW     = c.width * scale;
            const double featuredH = std::max(0.0, height - stripH - spacing);

            g.items.clear();
            const double count  = static_cast<double>(input.items.size());
            const double stripW = count > 0 ? count * cardW + (count - 1) * spacing : 0;
            double x            = stripW < width ? (width - stripW) / 2 : 0;
            for (std::size_t i = 0; i < input.items.size(); ++i)
            {
                g.items.push_back(Rect{x, featuredH + spacing, cardW, stripH});
                x += cardW + spacing;
            }
            g.scale         = scale;
            g.columns       = static_cast<int>(input.items.size());
            g.rows          = input.items.empty() ? 0 : 1;
            g.contentWidth  = std::max(width, stripW);
            g.contentHeight = height;
            g.scrolls       = stripW > width;
            g.cardSpacing   = spacing;
            Finish(g, layout, input, frame, width, height);

            if (!input.items.empty())
            {
                const int selected = std::clamp(input.selected, 0, static_cast<int>(input.items.size()) - 1);
                Rect box{g.content.x, g.content.y, width, featuredH};
                g.featured = Fit(input.items[static_cast<std::size_t>(selected)].aspect, box);
            }
        }

        // XAML's PlaneProjection looks from 999 DIPs away: how much larger a turned card's nearer
        // edge is drawn. (Cards are turned at the front card's size and scaled down after.)
        double TurnedNearer(double cardWidth, double radians)
        {
            return 999.0 / std::max(300.0, 999.0 - cardWidth / 2 * std::sin(radians));
        }

        double Smooth(double t)
        {
            t = std::clamp(t, 0.0, 1.0);
            return t * t * (3 - 2 * t);
        }

        // The selection in full size, the others smaller beside it (row) or behind it (stack).
        // The overlay's size doesn't depend on which card is selected, so it never jumps.
        void Carousel(LayoutGeometry& g, const LayoutDefinition& layout, const GeometryInput& input, const Frame& frame)
        {
            const auto& c    = layout.card;
            const auto& o    = layout.carousel;
            const bool stack = o.shape == CarouselShape::Stack;
            const int count  = static_cast<int>(input.items.size());
            // Round and round, as Alt+Tab goes; a stack always.
            const bool ring = count >= 2 && (stack || layout.behaviour.wrapAround);
            // Every place is always taken, in a row on both sides alike: with few windows some show
            // more than once. So the overlay's size stays the same too, whatever a search leaves.
            const int depth   = o.sideCards;
            const double turn = o.tilt * 3.14159265358979323846 / 180.0;

            // Places for 0 … depth, relative to the selected card's centre, before fitting, and one
            // further, where cards fade in and out behind the last one that shows.
            CarouselPath path;
            path.tilt          = o.tilt;
            path.stack         = stack;
            path.ring          = ring;
            path.count         = count;
            const int needed   = stack ? depth + 2 : 2 * depth + 2;
            path.copies        = ring ? (needed + count - 1) / count : 1;
            const auto centred = [](double x, double y, double w, double h)
            { return Rect{x - w / 2, y - h / 2, w, h}; };
            const auto outwards = [&](double x, double cardWidth, double tilt)
            { return x + cardWidth / 2 * std::cos(tilt) * TurnedNearer(c.width, tilt); };
            path.spots.push_back(centred(0, 0, c.width, c.height));
            std::vector<double> scales{1.0};
            double edge = c.width / 2; // what shows of the last one ends here (a stack: its right edge)
            double top  = -c.height / 2;
            for (int i = 1; i <= depth + 1; ++i)
            {
                const double scale  = scales.back() * o.sideScale;
                const double width  = c.width * scale;
                const double height = c.height * scale;
                double x = 0, y = 0;
                if (stack)
                {
                    const double lastEdge = edge, lastTop = top;
                    edge += c.spacing + (1 - o.overlap) * width;
                    top -= c.spacing + (1 - o.overlap) * height;
                    if (i > depth) // stays inside what the others take up: nothing is cut off
                        edge = std::min(edge, lastEdge), top = std::max(top, lastTop);
                    x = edge - width / 2;
                    y = top + height / 2;
                }
                else
                {
                    const double seen = width * std::cos(turn); // its width once turned
                    edge += c.spacing + (1 - o.overlap) * seen;
                    x = edge - seen / 2;
                    if (i > depth)
                    {
                        const Rect& last = path.spots.back();
                        x = std::min(x, outwards(last.CenterX(), last.width, turn) - (outwards(0, width, turn)));
                    }
                }
                scales.push_back(scale);
                path.spots.push_back(centred(x, y, width, height));
            }
            double right = c.width / 2, up = -c.height / 2, half = c.height / 2;
            if (stack)
            {
                right = std::max(right, edge);
                up    = std::min(up, top);
            }
            else
            {
                // Halfway, the card leaving the front and the one coming change places in depth:
                // they mustn't overlap then, or one would jump in front of the other.
                const auto middle = path.At(0.5);
                const double wide = middle.rect.width / 2 * std::cos(middle.tilt * turn / std::max(1e-9, o.tilt));
                path.pass         = std::max(0.0, wide + std::min(8.0, c.spacing / 2) - middle.rect.CenterX());
                // Cards are at their tallest on the way, not in their places: room for all of it.
                for (double d = 0; d <= depth + 1; d += 0.05)
                {
                    const auto pose   = path.At(d);
                    const double tilt = o.tilt > 0 ? pose.tilt / o.tilt * turn : 0;
                    right             = std::max(right, outwards(pose.rect.CenterX(), pose.rect.width, tilt));
                    half              = std::max(half, pose.rect.height / 2 * TurnedNearer(c.width, tilt));
                }
            }
            const double fullWidth  = stack ? c.width / 2 + right : 2 * right;
            const double fullHeight = stack ? c.height / 2 - up : 2 * half;
            const double fit        = std::max(0.05, std::min({1.0, frame.availWidth / std::max(1.0, fullWidth),
                                                               frame.availHeight / std::max(1.0, fullHeight)}));
            const double width      = fullWidth * fit;
            const double height     = fullHeight * fit;
            const double centreX    = stack ? c.width / 2 * fit : width / 2;
            const double centreY    = stack ? height - c.height / 2 * fit : height / 2;
            for (Rect& spot : path.spots)
                spot = {centreX + spot.x * fit, centreY + spot.y * fit, spot.width * fit, spot.height * fit};
            path.pass *= fit;
            g.path = path;

            const int selected = count > 0 ? std::clamp(input.selected, 0, count - 1) : 0;
            for (int i = 0; i < count; ++i)
            {
                int offset = i - selected;
                if (ring)
                {
                    offset = (offset + count) % count;
                    if (!stack && offset > count / 2)
                        offset -= count;
                }
                const int distance = std::abs(offset);
                const auto place   = static_cast<std::size_t>(std::min(distance, depth));
                Rect rect          = path.spots[place];
                if (offset < 0)
                    rect.x = 2 * centreX - rect.Right();
                g.items.push_back(rect);
                ItemPose pose;
                pose.offset  = offset;
                pose.scale   = scales[place];
                pose.tilt    = distance == 0 ? 0 : offset < 0 ? -o.tilt : o.tilt;
                pose.covered = distance > 0 && (o.overlap > 0 || stack);
                pose.hidden  = distance > depth;
                g.poses.push_back(pose);
            }
            g.scale         = fit;
            g.stackDepth    = stack ? depth + 1 : 0;
            g.columns       = count > 0 ? std::min(count, stack ? depth + 1 : 2 * depth + 1) : 0;
            g.rows          = count > 0 ? 1 : 0;
            g.contentWidth  = width;
            g.contentHeight = height;
            g.cardSpacing   = c.spacing;
            Finish(g, layout, input, frame, width, height);
        }
    }

    double CarouselPath::Nearest(double offset) const noexcept
    {
        if (!ring || count < 2)
            return offset;
        // Going round happens where nothing shows: past the end behind, or past the front of a stack.
        const double pieces = Pieces();
        const double low    = stack ? -1 : -pieces / 2;
        return offset - pieces * std::floor((offset - low) / pieces);
    }

    double CarouselPath::InFront(double offset) const noexcept
    {
        return Smooth(1 - std::abs(Nearest(offset)));
    }

    CarouselPath::Pose CarouselPath::At(double offset) const
    {
        Pose pose;
        if (spots.empty())
            return pose;
        // (Rounded, so that every card changes its place in depth in the same frame.)
        offset                = std::round(Nearest(offset) * 1e6) / 1e6;
        const int last        = static_cast<int>(spots.size()) - 1; // one past the last that shows
        const double distance = std::abs(offset);
        const int place       = static_cast<int>(std::floor(distance + 0.5));
        pose.z                = kFrontZ - 2 * std::min(place, 400);
        if (stack && offset < 0)
        {
            // The front card leaves towards you: larger, and gone. It grows from its bottom left
            // corner, which is the overlay's, so no edge of it is cut off.
            const Rect& front = spots.front();
            const double out  = std::min(1.0, distance);
            const double grow = 1 + 0.05 * out;
            pose.rect    = {front.x, front.Bottom() - front.height * grow, front.width * grow, front.height * grow};
            pose.opacity = 1 - Smooth(out / 0.9);
            pose.z       = kFrontZ + 2;
            return pose;
        }
        // A smooth curve through the places, so that cards don't change speed at each of them.
        const double at   = std::min(distance, static_cast<double>(last));
        const auto before = std::min(static_cast<std::size_t>(at), static_cast<std::size_t>(std::max(0, last - 1)));
        const double t    = last > 0 ? at - static_cast<double>(before) : 0;
        const auto curve  = [&](auto&& value, bool flatAtFront)
        {
            const auto step = [&](std::size_t i) { return value(spots[i + 1]) - value(spots[i]); };
            if (last < 1)
                return value(spots[0]);
            const auto slope = [&](std::size_t i)
            {
                if (i == 0)
                    return flatAtFront ? 0.0 : step(0);
                if (i == static_cast<std::size_t>(last))
                    return step(i - 1);
                const double a = step(i - 1), b = step(i); // harmonic mean: never overshoots
                return a * b > 0 ? 2 * a * b / (a + b) : 0.0;
            };
            const double t2 = t * t, t3 = t2 * t;
            return (2 * t3 - 3 * t2 + 1) * value(spots[before]) + (t3 - 2 * t2 + t) * slope(before) +
                   (3 * t2 - 2 * t3) * value(spots[before + 1]) + (t3 - t2) * slope(before + 1);
        };
        // In a row the front is a turning point (the other side mirrors this one); a stack goes on.
        const double w = curve([](const Rect& r) { return r.width; }, !stack);
        const double h = curve([](const Rect& r) { return r.height; }, !stack);
        // Of a stack's cards the top and right edges show: those are what moves evenly.
        double x           = stack ? curve([](const Rect& r) { return r.Right(); }, false) - w / 2
                                   : curve([](const Rect& r) { return r.CenterX(); }, false);
        const double y     = stack ? curve([](const Rect& r) { return r.y; }, false) + h / 2
                                   : curve([](const Rect& r) { return r.CenterY(); }, true);
        constexpr double k = 3.14159265358979323846;
        if (distance < 1)
            x += pass * std::pow(std::sin(k * distance), 2);
        if (offset < 0)
            x = 2 * spots.front().CenterX() - x;
        pose.rect    = {x - w / 2, y - h / 2, w, h};
        pose.tilt    = (offset < 0 ? -tilt : tilt) * std::sin(std::min(1.0, distance) * k / 2);
        pose.opacity = Smooth(last - distance);
        if (pose.opacity < 0.004)
            pose.opacity = 0; // less than one step of a colour: it can go round unseen
        return pose;
    }

    int CarouselPath::Step(int from, int to) const noexcept
    {
        int step = to - from;
        if (ring && count > 1)
        {
            step = ((step % count) + count) % count;
            if (step > count / 2)
                step -= count;
        }
        return step;
    }

    // ---- Parse / serialise --------------------------------------------------------------------

    namespace
    {
        LayoutDefinition ParseLayoutWith(const Json& json, JsonReader& read,
                                         const std::map<std::string, Json>* components = nullptr);
    }

    LayoutDefinition ParseLayout(const Json& json, std::vector<ValidationIssue>* issues,
                                 const std::map<std::string, Json>* components)
    {
        JsonReader read(issues);
        return ParseLayoutWith(json, read, components);
    }

    Json LayoutJsonSchema()
    {
        Json schema = Json::object();
        JsonReader read(nullptr, &schema);
        ParseLayoutWith(Json::object(), read);
        return schema;
    }

    namespace
    {
        LayoutDefinition ParseLayoutWith(const Json& json, JsonReader& read,
                                         const std::map<std::string, Json>* components)
        {
            LayoutDefinition layout;
            if (!json.is_object())
            {
                read.Error("", "A layout must be a JSON object");
                return layout;
            }
            int version = 1;
            read.Int(json, "version", "", version, 1, 1000);
            if (version > kLayoutFormatVersion)
            {
                read.Error("/version", "This layout is format " + std::to_string(version) +
                                           " and needs a newer version of AltTabPlus (this one reads up to " +
                                           std::to_string(kLayoutFormatVersion) + ")");
                return layout;
            }
            read.CheckKnownKeys(json, "",
                                {"$schema", "version", "name", "displayName", "basedOn", "arrangement", "placement",
                                 "card", "panel", "groupBy", "sectionHeaderHeight", "search", "behaviour", "previews",
                                 "filmstrip", "canvas", "carousel", "background"});
            read.String(json, "name", "", layout.name);
            read.String(json, "displayName", "", layout.displayName);
            read.String(json, "basedOn", "", layout.basedOn);
            read.Enum(json, "arrangement", "", layout.arrangement, kArrangements);
            read.Enum(json, "groupBy", "", layout.groupBy, kGroupBys);
            read.Number(json, "sectionHeaderHeight", "", layout.sectionHeaderHeight, 0, 200);

            if (read.RecordingSchema())
            {
                Json panel = {{"type", "object"},
                              {"additionalProperties", false},
                              {"description", "Layout format 2: where the overlay's search box, cards and text go"},
                              {"properties", {{"template", CardTemplateSchema()}}}};
                panel["properties"]["template"]["description"] =
                    "The overlay as a tree of elements around one \"content\" element (the cards)";
                read.Describe("/panel", panel);
            }
            else if (const Json* o = read.Object(json, "panel", ""))
            {
                read.CheckKnownKeys(*o, "/panel", {"template"});
                if (const auto found = o->find("template"); found != o->end())
                {
                    if (version < 2)
                        read.Warning("/panel/template", "a panel template needs \"version\": 2; read anyway");
                    std::vector<ValidationIssue> templateIssues;
                    auto panel =
                        ParseCardTemplate(*found, "/panel/template", &templateIssues, components, TemplateKind::Panel);
                    bool failed = false;
                    for (auto& issue : templateIssues)
                    {
                        if (issue.severity == ValidationIssue::Severity::Error)
                        {
                            failed = true;
                            read.Error(issue.path, issue.message);
                        }
                        else
                        {
                            read.Warning(issue.path, issue.message);
                        }
                    }
                    // A broken panel could lose the cards altogether; the v1 arrangement is safer.
                    if (!failed)
                        layout.panelTemplate = std::make_shared<const CardTemplate>(std::move(panel));
                }
            }

            if (const Json* o = read.Object(json, "placement", ""))
            {
                const std::string p = "/placement";
                auto& pl            = layout.placement;
                read.CheckKnownKeys(*o, p,
                                    {"monitor", "anchor", "maxWidth", "maxHeight", "maxColumns", "maxRows", "margin",
                                     "screenMargin", "overflow"});
                read.Enum(*o, "monitor", p, pl.monitor, kMonitors);
                read.Enum(*o, "anchor", p, pl.anchor, kAnchors);
                ReadLength(read, *o, "maxWidth", p, pl.maxWidth);
                ReadLength(read, *o, "maxHeight", p, pl.maxHeight);
                read.Int(*o, "maxColumns", p, pl.maxColumns, 1, 100);
                read.Int(*o, "maxRows", p, pl.maxRows, 1, 100);
                read.Number(*o, "margin", p, pl.margin, 0, 200);
                read.Number(*o, "screenMargin", p, pl.screenMargin, 0, 400);
                read.Enum(*o, "overflow", p, pl.overflow, kOverflows);
            }
            if (const Json* o = read.Object(json, "card", ""))
            {
                const std::string p = "/card";
                auto& card          = layout.card;
                read.CheckKnownKeys(*o, p,
                                    {"width", "height", "spacing", "padding", "elements", "iconPosition", "titleLines",
                                     "previewAspect", "template", "iconSize"});
                read.Number(*o, "iconSize", p, card.iconSize, 0, 256);
                read.Describe(p + "/iconSize",
                              Json{{"description", "App icon size in DIPs; 0 keeps the arrangement's own. Also used "
                                                   "by template icons that don't set a size."}});
                read.Number(*o, "width", p, card.width, 16, 4000);
                read.Number(*o, "height", p, card.height, 16, 4000);
                read.Number(*o, "spacing", p, card.spacing, 0, 200);
                read.Number(*o, "padding", p, card.padding, 0, 200);
                read.Enum(*o, "iconPosition", p, card.iconPosition, kIconPositions);
                read.Int(*o, "titleLines", p, card.titleLines, 0, 5);
                read.Number(*o, "previewAspect", p, card.previewAspect, 0.2, 5);
                if (read.RecordingSchema())
                {
                    Json names = Json::array();
                    for (const auto& [name, value] : kElements)
                        names.push_back(std::string(name));
                    read.Describe(p + "/elements", Json{{"type", "array"}, {"items", Json{{"enum", names}}}});
                }
                if (read.RecordingSchema())
                {
                    // v2: the card as an element tree (recursive, so its parts live in $defs).
                    read.Describe(p + "/template", CardTemplateSchema());
                    read.Describe("", Json{{"$defs", CardTemplateDefs()}});
                }
                else if (const auto found = o->find("template"); found != o->end())
                {
                    if (version < 2)
                        read.Warning(p + "/template", "a card template needs \"version\": 2; read anyway");
                    std::vector<ValidationIssue> templateIssues;
                    auto parsed = ParseCardTemplate(*found, p + "/template", &templateIssues, components);
                    if (card.iconSize > 0)
                        ApplyIconSize(parsed.root, card.iconSize);
                    layout.cardTemplate = std::make_shared<const CardTemplate>(std::move(parsed));
                    for (auto& issue : templateIssues)
                    {
                        if (issue.severity == ValidationIssue::Severity::Error)
                            read.Error(issue.path, issue.message);
                        else
                            read.Warning(issue.path, issue.message);
                    }
                }
                if (auto found = o->find("elements"); found != o->end())
                {
                    if (!found->is_array())
                    {
                        read.Error(p + "/elements", "must be a list of element names");
                    }
                    else
                    {
                        std::vector<CardElement> elements;
                        for (std::size_t i = 0; i < found->size(); ++i)
                        {
                            const std::string where = p + "/elements/" + std::to_string(i);
                            const Json& element     = (*found)[i];
                            bool matched            = false;
                            if (element.is_string())
                            {
                                for (const auto& [name, value] : kElements)
                                {
                                    if (element.get<std::string>() == name)
                                    {
                                        elements.push_back(value);
                                        matched = true;
                                    }
                                }
                            }
                            if (!matched)
                            {
                                read.Error(where, "unknown card element; use icon, title, appName, preview, badges, "
                                                  "closeButton or hintKey");
                            }
                        }
                        card.elements = std::move(elements);
                    }
                }
            }
            if (const Json* o = read.Object(json, "search", ""))
            {
                const std::string p = "/search";
                read.CheckKnownKeys(*o, p, {"mode", "position", "placeholder", "height"});
                read.Enum(*o, "mode", p, layout.search.mode, kSearchModes);
                read.Enum(*o, "position", p, layout.search.position, kSearchPositions);
                read.String(*o, "placeholder", p, layout.search.placeholder);
                read.Number(*o, "height", p, layout.search.height, 20, 200);
            }
            if (const Json* o = read.Object(json, "behaviour", ""))
            {
                const std::string p = "/behaviour";
                read.CheckKnownKeys(*o, p, {"showDelayMs", "wrapAround", "sticky"});
                read.Int(*o, "showDelayMs", p, layout.behaviour.showDelayMs, -1, 1000);
                read.Bool(*o, "wrapAround", p, layout.behaviour.wrapAround);
                read.Bool(*o, "sticky", p, layout.behaviour.sticky);
            }
            if (const Json* o = read.Object(json, "previews", ""))
            {
                const std::string p = "/previews";
                read.CheckKnownKeys(*o, p, {"quality", "maxLive"});
                read.Enum(*o, "quality", p, layout.previews.quality, kQualities);
                read.Int(*o, "maxLive", p, layout.previews.maxLive, 0, 500);
            }
            if (const Json* o = read.Object(json, "filmstrip", ""))
            {
                read.CheckKnownKeys(*o, "/filmstrip", {"featuredFraction"});
                read.Number(*o, "featuredFraction", "/filmstrip", layout.filmstripFeaturedFraction, 0.2, 0.9);
            }
            if (const Json* o = read.Object(json, "canvas", ""))
            {
                read.CheckKnownKeys(*o, "/canvas", {"snap"});
                read.Number(*o, "snap", "/canvas", layout.canvasSnap, 0, 200);
            }
            if (const Json* o = read.Object(json, "carousel", ""))
            {
                const std::string p = "/carousel";
                read.CheckKnownKeys(*o, p, {"shape", "sideCards", "sideScale", "tilt", "overlap"});
                read.Enum(*o, "shape", p, layout.carousel.shape, kCarouselShapes);
                read.Int(*o, "sideCards", p, layout.carousel.sideCards, 1, 8);
                read.Number(*o, "sideScale", p, layout.carousel.sideScale, 0.3, 1);
                read.Number(*o, "tilt", p, layout.carousel.tilt, 0, 75);
                read.Number(*o, "overlap", p, layout.carousel.overlap, 0, 0.95);
            }
            {
                BackgroundSpec background;
                if (ParseBackground(json, "background", "", read, background))
                    layout.background = std::make_shared<const BackgroundSpec>(std::move(background));
            }
            return layout;
        }
    }

    Json LayoutToJson(const LayoutDefinition& layout)
    {
        const auto length = [](const Length& l) -> Json
        {
            if (l.percent)
            {
                const double rounded = std::round(l.value * 100) / 100;
                std::string text     = std::to_string(rounded);
                text.erase(text.find_last_not_of('0') + 1);
                if (text.back() == '.')
                    text.pop_back();
                return text + "%";
            }
            return l.value;
        };
        Json elements = Json::array();
        for (auto element : layout.card.elements)
            elements.push_back(NameOf(kElements, element));

        Json json;
        json["version"]     = layout.cardTemplate ? 2 : 1;
        json["name"]        = layout.name;
        json["displayName"] = layout.displayName;
        if (!layout.basedOn.empty())
            json["basedOn"] = layout.basedOn;
        json["arrangement"] = NameOf(kArrangements, layout.arrangement);
        const auto& p       = layout.placement;
        json["placement"]   = {{"monitor", NameOf(kMonitors, p.monitor)},
                               {"anchor", NameOf(kAnchors, p.anchor)},
                               {"maxWidth", length(p.maxWidth)},
                               {"maxHeight", length(p.maxHeight)},
                               {"maxColumns", p.maxColumns},
                               {"maxRows", p.maxRows},
                               {"margin", p.margin},
                               {"screenMargin", p.screenMargin},
                               {"overflow", NameOf(kOverflows, p.overflow)}};
        const auto& c       = layout.card;
        json["card"]        = {{"width", c.width},           {"height", c.height},
                               {"spacing", c.spacing},       {"padding", c.padding},
                               {"elements", elements},       {"iconPosition", NameOf(kIconPositions, c.iconPosition)},
                               {"titleLines", c.titleLines}, {"previewAspect", c.previewAspect}};
        if (c.iconSize > 0)
            json["card"]["iconSize"] = c.iconSize;
        if (layout.background)
            json["background"] = BackgroundToJson(*layout.background);
        if (layout.cardTemplate)
            json["card"]["template"] = CardTemplateToJson(*layout.cardTemplate);
        if (layout.panelTemplate)
            json["panel"] = {{"template", CardTemplateToJson(*layout.panelTemplate)}};
        json["groupBy"]             = NameOf(kGroupBys, layout.groupBy);
        json["sectionHeaderHeight"] = layout.sectionHeaderHeight;
        json["search"]              = {{"mode", NameOf(kSearchModes, layout.search.mode)},
                                       {"position", NameOf(kSearchPositions, layout.search.position)},
                                       {"placeholder", layout.search.placeholder},
                                       {"height", layout.search.height}};
        json["behaviour"]           = {{"showDelayMs", layout.behaviour.showDelayMs},
                                       {"wrapAround", layout.behaviour.wrapAround},
                                       {"sticky", layout.behaviour.sticky}};
        json["previews"]            = {{"quality", NameOf(kQualities, layout.previews.quality)},
                                       {"maxLive", layout.previews.maxLive}};
        json["filmstrip"]           = {{"featuredFraction", layout.filmstripFeaturedFraction}};
        json["canvas"]              = {{"snap", layout.canvasSnap}};
        json["carousel"]            = {{"shape", NameOf(kCarouselShapes, layout.carousel.shape)},
                                       {"sideCards", layout.carousel.sideCards},
                                       {"sideScale", layout.carousel.sideScale},
                                       {"tilt", layout.carousel.tilt},
                                       {"overlap", layout.carousel.overlap}};
        return json;
    }

    // ---- Geometry -----------------------------------------------------------------------------

    void ApplySpacingScale(LayoutDefinition& layout, double scale) noexcept
    {
        scale = std::clamp(scale, 0.5, 2.0);
        layout.card.spacing *= scale;
        layout.placement.margin *= scale;
        layout.placement.screenMargin *= scale;
    }

    void ApplyCardScale(LayoutDefinition& layout, double scale) noexcept
    {
        scale = std::clamp(scale, 0.5, 2.0);
        layout.card.width *= scale;
        layout.card.height *= scale;
    }

    LayoutGeometry ComputeLayout(const LayoutDefinition& layout, const GeometryInput& input)
    {
        LayoutGeometry geometry;
        geometry.dpiScale = input.dpiScale;
        const Frame frame = MakeFrame(layout, input);
        switch (layout.arrangement)
        {
        case Arrangement::List:      Grid(geometry, layout, input, frame, true); break;
        case Arrangement::Grid:      Grid(geometry, layout, input, frame, false); break;
        case Arrangement::Row:       Row(geometry, layout, input, frame); break;
        case Arrangement::Wrap:      Wrap(geometry, layout, input, frame); break;
        case Arrangement::Filmstrip: Filmstrip(geometry, layout, input, frame); break;
        case Arrangement::Spread:    Spread(geometry, layout, input, frame); break;
        case Arrangement::Canvas:    Canvas(geometry, layout, input, frame); break;
        case Arrangement::Carousel:  Carousel(geometry, layout, input, frame); break;
        }
        return geometry;
    }

    std::pair<int, int> LayoutGeometry::PanelOf(int index) const
    {
        if (panels.empty())
            return {0, index};
        for (std::size_t p = 0; p < panels.size(); ++p)
        {
            const auto& entries = panels[p].entries;
            const auto found    = std::find(entries.begin(), entries.end(), index);
            if (found != entries.end())
                return {static_cast<int>(p), static_cast<int>(found - entries.begin())};
        }
        return {-1, -1};
    }

    namespace
    {
        // An item's centre in physical pixels (panels on monitors with different scales compare).
        std::pair<double, double> PhysicalCentre(const LayoutGeometry& g, int item)
        {
            const Rect& r = g.items[static_cast<std::size_t>(item)];
            return {(g.overlay.x + g.content.x + r.CenterX()) * g.dpiScale,
                    (g.overlay.y + g.content.y + r.CenterY()) * g.dpiScale};
        }

        // How far `to` is in a direction from `from` (primary) and off to the side (secondary).
        std::pair<double, double> Along(NavDirection direction, double dx, double dy)
        {
            switch (direction)
            {
            case NavDirection::Left:  return {-dx, std::abs(dy)};
            case NavDirection::Right: return {dx, std::abs(dy)};
            case NavDirection::Up:    return {-dy, std::abs(dx)};
            case NavDirection::Down:
            default:                  return {dy, std::abs(dx)};
            }
        }
    }

    int LayoutGeometry::Neighbour(int index, NavDirection direction) const
    {
        if (!panels.empty())
        {
            const auto [panel, local] = PanelOf(index);
            if (panel < 0)
                return -1;
            const LayoutGeometry& here = *panels[static_cast<std::size_t>(panel)].geometry;
            if (const int next = here.Neighbour(local, direction); next >= 0)
                return panels[static_cast<std::size_t>(panel)].entries[static_cast<std::size_t>(next)];
            // At the edge: the next monitor that way (by the overlays' centres), then its card
            // nearest to this one.
            const auto [fx, fy]     = PhysicalCentre(here, local);
            const LayoutPanel* best = nullptr;
            double bestScore        = std::numeric_limits<double>::max();
            for (std::size_t p = 0; p < panels.size(); ++p)
            {
                const auto& candidate = panels[p];
                if (static_cast<int>(p) == panel || candidate.entries.empty())
                    continue;
                const LayoutGeometry& g         = *candidate.geometry;
                const double cx                 = (g.overlay.x + g.overlay.width / 2) * g.dpiScale;
                const double cy                 = (g.overlay.y + g.overlay.height / 2) * g.dpiScale;
                const auto [primary, secondary] = Along(direction, cx - fx, cy - fy);
                if (primary <= 1.0 || primary < secondary)
                    continue; // mostly off to the side: not "that way"
                const double score = primary + 2.0 * secondary;
                if (score < bestScore)
                {
                    bestScore = score;
                    best      = &candidate;
                }
            }
            if (!best)
                return -1;
            int nearest        = -1;
            double nearestDist = std::numeric_limits<double>::max();
            for (std::size_t i = 0; i < best->geometry->items.size(); ++i)
            {
                const auto [x, y] = PhysicalCentre(*best->geometry, static_cast<int>(i));
                const double dist = (x - fx) * (x - fx) + (y - fy) * (y - fy);
                if (dist < nearestDist)
                {
                    nearestDist = dist;
                    nearest     = static_cast<int>(i);
                }
            }
            return nearest < 0 ? -1 : best->entries[static_cast<std::size_t>(nearest)];
        }
        if (index < 0 || static_cast<std::size_t>(index) >= items.size())
        {
            return -1;
        }
        if (poses.size() == items.size())
        {
            // Along the carousel: in a stack, up is further back.
            const int offset = poses[static_cast<std::size_t>(index)].offset;
            const bool row   = stackDepth == 0;
            if (row && (direction == NavDirection::Up || direction == NavDirection::Down))
                return -1;
            const int step = direction == NavDirection::Right || direction == NavDirection::Up ? 1 : -1;
            const int size = static_cast<int>(items.size());
            for (int i = 0; i < size; ++i)
            {
                const int other = poses[static_cast<std::size_t>(i)].offset;
                if (i != index && (other == offset + step || (!row && other == (offset + step + size) % size)))
                    return i;
            }
            return -1;
        }
        const Rect& from = items[static_cast<std::size_t>(index)];
        int best         = -1;
        double bestScore = std::numeric_limits<double>::max();
        for (std::size_t i = 0; i < items.size(); ++i)
        {
            if (static_cast<int>(i) == index)
                continue;
            const Rect& to  = items[i];
            const double dx = to.CenterX() - from.CenterX();
            const double dy = to.CenterY() - from.CenterY();
            double primary = 0, secondary = 0;
            switch (direction)
            {
            case NavDirection::Left:
                primary   = -dx;
                secondary = std::abs(dy);
                break;
            case NavDirection::Right:
                primary   = dx;
                secondary = std::abs(dy);
                break;
            case NavDirection::Up:
                primary   = -dy;
                secondary = std::abs(dx);
                break;
            case NavDirection::Down:
                primary   = dy;
                secondary = std::abs(dx);
                break;
            }
            if (primary <= 1.0)
                continue; // not in that direction
            // Left/right stay on the same row: the target must overlap vertically.
            if ((direction == NavDirection::Left || direction == NavDirection::Right) &&
                (to.y >= from.Bottom() || to.Bottom() <= from.y))
                continue;
            const double score = primary + 2.0 * secondary;
            if (score < bestScore)
            {
                bestScore = score;
                best      = static_cast<int>(i);
            }
        }
        return best;
    }

    LayoutGeometry ComputePanels(const LayoutDefinition& layout, const std::vector<MonitorPanelInput>& panels,
                                 std::size_t total)
    {
        if (panels.empty())
            return {};
        // Only the main panel searches: the others have no search bar.
        LayoutDefinition others = layout;
        others.search.mode      = SearchMode::Hidden;
        std::vector<LayoutPanel> computed;
        computed.reserve(panels.size());
        for (const auto& panel : panels)
        {
            const bool main = computed.empty();
            LayoutPanel out;
            out.geometry = std::make_shared<const LayoutGeometry>(ComputeLayout(main ? layout : others, panel.input));
            out.entries  = panel.entries;
            out.monitor  = panel.monitor;
            computed.push_back(std::move(out));
        }
        LayoutGeometry main = *computed.front().geometry;
        main.items.assign(total, Rect{});
        const auto& mainItems = computed.front().geometry->items;
        for (std::size_t i = 0; i < computed.front().entries.size() && i < mainItems.size(); ++i)
        {
            const int entry = computed.front().entries[i];
            if (entry >= 0 && static_cast<std::size_t>(entry) < total)
                main.items[static_cast<std::size_t>(entry)] = mainItems[i];
        }
        main.panels = std::move(computed);
        return main;
    }

    int LayoutGeometry::PageSize() const
    {
        if (!panels.empty())
            return panels.front().geometry->PageSize();
        if (items.empty())
            return 0;
        if (!poses.empty())
            return std::max(1, columns);
        if (columns <= 0 || rows <= 1)
            return static_cast<int>(items.size());
        const double pitch    = items.front().height + cardSpacing;
        const int visibleRows = std::max(1, static_cast<int>(std::floor((content.height + cardSpacing) / pitch)));
        return std::max(1, columns * visibleRows);
    }
}
