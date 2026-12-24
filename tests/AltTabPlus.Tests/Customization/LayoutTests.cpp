#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "AltTabPlus.Customization/Layout.h"

using namespace AltTabPlus::Customization;
using AltTabPlus::Settings::ParseJson;
using Severity = ValidationIssue::Severity;

namespace
{
    struct Monitor
    {
        const char* name;
        Rect workArea; // DIPs
        double scale;
    };

    // Physical sizes divided by DPI scale, minus a 48 px taskbar.
    const std::vector<Monitor> kMonitors = {
        {"1366x768 @100%", {0, 0, 1366, 720}, 1.0},
        {"1920x1080 @125%", {0, 0, 1536, 826}, 1.25},
        {"3840x2160 @200%", {1920, 0, 1920, 1056}, 2.0},
        {"portrait 1080x1920 @100%", {0, 0, 1080, 1872}, 1.0},
    };

    LayoutDefinition Make(Arrangement arrangement)
    {
        LayoutDefinition layout;
        layout.arrangement = arrangement;
        switch (arrangement)
        {
        case Arrangement::List:
            layout.card.width        = 640;
            layout.card.height       = 44;
            layout.placement.maxRows = 12;
            break;
        case Arrangement::Row:
            layout.card.width  = 96;
            layout.card.height = 96;
            break;
        case Arrangement::Spread:
        case Arrangement::Canvas:
            layout.placement.maxWidth  = {100, true};
            layout.placement.maxHeight = {100, true};
            break;
        default: break;
        }
        return layout;
    }

    GeometryInput Input(const Monitor& monitor, int count)
    {
        GeometryInput input;
        input.workArea = monitor.workArea;
        input.dpiScale = monitor.scale;
        for (int i = 0; i < count; ++i)
        {
            GeometryItem item;
            item.aspect = (i % 3 == 0) ? 16.0 / 9.0 : (i % 3 == 1) ? 4.0 / 3.0 : 9.0 / 16.0;
            input.items.push_back(item);
        }
        input.selected = count > 0 ? 0 : -1;
        return input;
    }

    const char* Name(Arrangement a)
    {
        switch (a)
        {
        case Arrangement::List:      return "list";
        case Arrangement::Row:       return "row";
        case Arrangement::Grid:      return "grid";
        case Arrangement::Wrap:      return "wrap";
        case Arrangement::Filmstrip: return "filmstrip";
        case Arrangement::Spread:    return "spread";
        case Arrangement::Canvas:    return "canvas";
        case Arrangement::Carousel:  return "carousel";
        }
        return "?";
    }
}

// ---- Every arrangement x monitor x count ----------------------------------------------------

class LayoutInvariants : public ::testing::TestWithParam<Arrangement>
{
};

TEST_P(LayoutInvariants, HoldEverywhere)
{
    const Arrangement arrangement = GetParam();
    for (Overflow overflow : {Overflow::Scroll, Overflow::Shrink})
    {
        LayoutDefinition layout   = Make(arrangement);
        layout.placement.overflow = overflow;
        for (const auto& monitor : kMonitors)
        {
            for (int count : {0, 1, 2, 7, 30, 150})
            {
                SCOPED_TRACE(std::string(Name(arrangement)) + " / " + monitor.name + " / " + std::to_string(count) +
                             (overflow == Overflow::Shrink ? " / shrink" : " / scroll"));
                const auto g = ComputeLayout(layout, Input(monitor, count));
                ASSERT_EQ(g.items.size(), static_cast<std::size_t>(count));
                EXPECT_TRUE(monitor.workArea.Contains(g.overlay, 0.5)) << "overlay stays on the monitor";
                const Rect extent{0, 0, g.contentWidth, g.contentHeight};
                for (std::size_t i = 0; i < g.items.size(); ++i)
                {
                    const Rect& r = g.items[i];
                    ASSERT_TRUE(std::isfinite(r.x) && std::isfinite(r.y) && std::isfinite(r.width));
                    EXPECT_GT(r.width, 0);
                    EXPECT_GT(r.height, 0);
                    EXPECT_TRUE(extent.Contains(r, 0.5)) << "item " << i << " inside the content";
                    if (arrangement != Arrangement::Canvas && arrangement != Arrangement::Carousel)
                    {
                        for (std::size_t j = i + 1; j < g.items.size(); ++j)
                        {
                            ASSERT_FALSE(r.Intersects(g.items[j])) << "items " << i << " and " << j << " overlap";
                        }
                    }
                }
                if (!g.scrolls)
                {
                    EXPECT_LE(g.contentHeight, g.content.height + 0.5) << "fits without scrolling";
                    EXPECT_LE(g.contentWidth, g.content.width + 0.5);
                }
                for (int i = 0; i < count; ++i)
                {
                    for (auto direction :
                         {NavDirection::Left, NavDirection::Right, NavDirection::Up, NavDirection::Down})
                    {
                        const int next = g.Neighbour(i, direction);
                        EXPECT_TRUE(next == -1 || (next >= 0 && next < count && next != i));
                    }
                }
                EXPECT_GE(g.PageSize(), count > 0 ? 1 : 0);
            }
        }
    }
}

INSTANTIATE_TEST_SUITE_P(AllArrangements, LayoutInvariants,
                         ::testing::Values(Arrangement::List, Arrangement::Row, Arrangement::Grid, Arrangement::Wrap,
                                           Arrangement::Filmstrip, Arrangement::Spread, Arrangement::Canvas,
                                           Arrangement::Carousel),
                         [](const auto& info) { return std::string(Name(info.param)); });

// ---- Specific behaviour ---------------------------------------------------------------------

TEST(LayoutCarousel, RowGoesRoundTheSelection)
{
    LayoutDefinition layout   = Make(Arrangement::Carousel);
    layout.carousel.sideCards = 2;
    auto input                = Input(kMonitors[1], 7);
    input.selected            = 1;
    const auto g              = ComputeLayout(layout, input);
    ASSERT_EQ(g.poses.size(), 7u);
    const int offsets[] = {-1, 0, 1, 2, 3, -3, -2};
    for (std::size_t i = 0; i < 7; ++i)
    {
        EXPECT_EQ(g.poses[i].offset, offsets[i]) << i;
        EXPECT_EQ(g.poses[i].hidden, std::abs(offsets[i]) > 2) << i;
        EXPECT_FALSE(g.poses[i].covered);
    }
    EXPECT_NEAR(g.items[1].CenterX(), g.content.width / 2, 0.01) << "the selection is in the middle";
    EXPECT_NEAR(g.items[2].width, g.items[1].width * layout.carousel.sideScale, 0.01);
    for (const auto& [a, b] : {std::pair{6, 0}, {0, 1}, {1, 2}, {2, 3}})
        EXPECT_FALSE(g.items[a].Intersects(g.items[b])) << a << " and " << b;
    EXPECT_EQ(g.Neighbour(1, NavDirection::Right), 2);
    EXPECT_EQ(g.Neighbour(0, NavDirection::Left), 6) << "round the start";
    EXPECT_EQ(g.Neighbour(1, NavDirection::Up), -1);
    EXPECT_EQ(g.PageSize(), 5);
    input.selected = 5;
    EXPECT_EQ(ComputeLayout(layout, input).overlay, g.overlay) << "moving along doesn't move the overlay";

    layout.behaviour.wrapAround = false;
    input.selected              = 0;
    const auto line             = ComputeLayout(layout, input);
    EXPECT_EQ(line.poses[6].offset, 6);
    EXPECT_EQ(line.Neighbour(0, NavDirection::Left), -1);
}

TEST(LayoutCarousel, TiltTurnsBothSidesAway)
{
    LayoutDefinition layout = Make(Arrangement::Carousel);
    layout.carousel.tilt    = 60;
    layout.carousel.overlap = 0.4;
    auto input              = Input(kMonitors[1], 5);
    input.selected          = 2;
    const auto g            = ComputeLayout(layout, input);
    EXPECT_EQ(g.poses[2].tilt, 0);
    EXPECT_EQ(g.poses[1].tilt, -60);
    EXPECT_EQ(g.poses[3].tilt, 60);
    EXPECT_TRUE(g.poses[3].covered);
    EXPECT_FALSE(g.poses[2].covered);
}

TEST(LayoutCarousel, StackRecedesUpAndToTheRight)
{
    LayoutDefinition layout   = Make(Arrangement::Carousel);
    layout.carousel.shape     = CarouselShape::Stack;
    layout.carousel.sideCards = 3;
    layout.carousel.sideScale = 0.9;
    layout.carousel.overlap   = 0.9;
    auto input                = Input(kMonitors[1], 6);
    input.selected            = 4;
    const auto g              = ComputeLayout(layout, input);
    EXPECT_EQ(g.poses[4].offset, 0);
    EXPECT_EQ(g.poses[5].offset, 1);
    EXPECT_EQ(g.poses[3].offset, 5) << "the one before is at the very back";
    EXPECT_TRUE(g.poses[3].hidden);
    for (const auto& [front, back] : {std::pair{4, 5}, {5, 0}, {0, 1}})
    {
        EXPECT_LT(g.items[back].y, g.items[front].y);
        EXPECT_GT(g.items[back].Right(), g.items[front].Right());
    }
    EXPECT_EQ(g.Neighbour(4, NavDirection::Up), 5);
    EXPECT_EQ(g.Neighbour(4, NavDirection::Down), 3) << "round to the back";
    EXPECT_EQ(g.Neighbour(4, NavDirection::Left), 3);
}

// The cards are drawn from the path, also at rest: whole places must be the resting ones.
TEST(LayoutCarousel, ThePathGoesThroughTheRestingPlaces)
{
    for (const auto shape : {CarouselShape::Row, CarouselShape::Stack})
    {
        for (const int count : {1, 2, 3, 6, 7})
        {
            LayoutDefinition layout   = Make(Arrangement::Carousel);
            layout.carousel.shape     = shape;
            layout.carousel.sideCards = 2;
            layout.carousel.tilt      = shape == CarouselShape::Row ? 50 : 0;
            auto input                = Input(kMonitors[1], count);
            input.selected            = count / 2;
            const auto g              = ComputeLayout(layout, input);
            for (int i = 0; i < count; ++i)
            {
                SCOPED_TRACE(testing::Message() << "count " << count << " item " << i);
                const auto at = g.path.At(g.poses[i].offset);
                EXPECT_EQ(at.opacity, g.poses[i].hidden ? 0.0 : 1.0);
                if (g.poses[i].hidden)
                    continue;
                EXPECT_NEAR(at.rect.x, g.items[i].x, 0.001);
                EXPECT_NEAR(at.rect.y, g.items[i].y, 0.001);
                EXPECT_NEAR(at.rect.width, g.items[i].width, 0.001);
                EXPECT_NEAR(at.tilt, g.poses[i].tilt, 0.001);
            }
        }
    }
}

namespace
{
    // A carousel like the built-in Carousel, Cover Flow and 3D Stack.
    LayoutDefinition CarouselLike(int which)
    {
        LayoutDefinition layout = Make(Arrangement::Carousel);
        auto& c                 = layout.card;
        c.width = which == 2 ? 760 : 600, c.height = which == 2 ? 500 : 410, c.spacing = which == 2 ? 10 : 20;
        layout.carousel.shape     = which == 2 ? CarouselShape::Stack : CarouselShape::Row;
        layout.carousel.sideCards = which == 2 ? 6 : which == 1 ? 4 : 3;
        layout.carousel.sideScale = which == 2 ? 0.9 : which == 1 ? 0.86 : 0.62;
        layout.carousel.tilt      = which == 1 ? 55 : 0;
        layout.carousel.overlap   = which == 2 ? 0.93 : which == 1 ? 0.4 : 0;
        return layout;
    }

    struct Drawn
    {
        CarouselPath::Pose pose;
        double left = 0, right = 0; // as turned
    };
    Drawn DrawnAt(const CarouselPath& path, int piece, double position)
    {
        Drawn d{path.At(piece - position)};
        // A turned card's outer edge comes nearer and so is drawn further out.
        const double angle = std::abs(d.pose.tilt) * 3.14159265358979 / 180, w = path.spots.front().width / 2;
        const double scale = d.pose.rect.width / path.spots.front().width, centre = d.pose.rect.CenterX();
        const double outer = scale * w * std::cos(angle) * 999 / (999 - w * std::sin(angle));
        const double inner = scale * w * std::cos(angle) * 999 / (999 + w * std::sin(angle));
        d.left             = centre - (d.pose.tilt < 0 ? outer : inner);
        d.right            = centre + (d.pose.tilt < 0 ? inner : outer);
        return d;
    }
}

// Nothing pops: whatever is drawn moves and fades in small steps, whichever way it goes, and what's
// in front of what changes only between cards that don't touch.
TEST(LayoutCarousel, NothingEverPops)
{
    for (int which = 0; which < 3; ++which)
    {
        for (const int count : {1, 2, 3, 4, 5, 6, 7, 8, 9, 12, 20})
        {
            SCOPED_TRACE(testing::Message() << "layout " << which << ", " << count << " windows");
            const auto g           = ComputeLayout(CarouselLike(which), Input(kMonitors[1], count));
            const auto& path       = g.path;
            const double front     = path.spots.front().width;
            constexpr double kStep = 0.01;
            std::vector<Drawn> before;
            for (double at = 0; at < path.Pieces() && (count > 1 || at < 1); at += kStep)
            {
                std::vector<Drawn> now;
                for (int i = 0; i < path.Pieces(); ++i)
                    now.push_back(DrawnAt(path, i, at));
                for (std::size_t i = 0; i < before.size(); ++i)
                {
                    const auto &a = before[i].pose, &b = now[i].pose;
                    ASSERT_LT(std::abs(a.opacity - b.opacity), 0.03) << "piece " << i << " at " << at;
                    if (a.opacity == 0 && b.opacity == 0)
                        continue;
                    ASSERT_LT(std::abs(a.rect.CenterX() - b.rect.CenterX()), front * 0.03) << i << " at " << at;
                    ASSERT_LT(std::abs(a.rect.CenterY() - b.rect.CenterY()), front * 0.03) << i << " at " << at;
                    ASSERT_LT(std::abs(a.rect.width - b.rect.width), front * 0.02) << i << " at " << at;
                    ASSERT_LT(std::abs(a.tilt - b.tilt), 2) << i << " at " << at;
                    for (std::size_t j = i + 1; j < before.size(); ++j)
                    {
                        if (now[j].pose.opacity == 0 || before[j].pose.opacity == 0)
                            continue;
                        const bool over = a.z > before[j].pose.z, still = b.z > now[j].pose.z;
                        const bool apart = now[i].right <= now[j].left + 1 || now[j].right <= now[i].left + 1;
                        ASSERT_TRUE(apart || b.z != now[j].pose.z) << i << " and " << j << " at " << at;
                        ASSERT_TRUE(apart || over == still) << i << " and " << j << " at " << at;
                    }
                }
                before = std::move(now);
            }
        }
    }
}

// Cards never reach past the overlay's content, which would cut them off, also halfway.
TEST(LayoutCarousel, CardsStayInsideOnTheWay)
{
    for (int which = 0; which < 3; ++which)
    {
        for (const int count : {2, 5, 12})
        {
            const auto g = ComputeLayout(CarouselLike(which), Input(kMonitors[1], count));
            for (double at = 0; at < 1; at += 0.02)
            {
                for (int i = 0; i < g.path.Pieces(); ++i)
                {
                    const auto d = DrawnAt(g.path, i, at);
                    if (d.pose.opacity == 0)
                        continue;
                    SCOPED_TRACE(testing::Message() << which << ": " << i << " of " << count << " at " << at);
                    EXPECT_GE(d.left, -1);
                    EXPECT_LE(d.right, g.contentWidth + 1);
                    EXPECT_GE(d.pose.rect.y, -1);
                    EXPECT_LE(d.pose.rect.Bottom(), g.contentHeight + 1);
                }
            }
        }
    }
}

TEST(LayoutCarousel, FewWindowsStillFillBothSides)
{
    for (const int which : {0, 1})
    {
        const int side = CarouselLike(which).carousel.sideCards;
        for (const int count : {2, 3, 4, 6, 9})
        {
            const auto g = ComputeLayout(CarouselLike(which), Input(kMonitors[1], count));
            int left = 0, right = 0;
            for (int i = 0; i < g.path.Pieces(); ++i)
            {
                const auto pose = g.path.At(i);
                if (pose.opacity > 0 && i != 0)
                    ++(pose.rect.CenterX() < g.path.spots.front().CenterX() ? left : right);
            }
            EXPECT_EQ(left, side) << count;
            EXPECT_EQ(right, side) << count;
        }
    }
    for (const int count : {2, 3, 6, 7, 9})
    {
        const auto stack = ComputeLayout(CarouselLike(2), Input(kMonitors[1], count)).path;
        int seen         = 0;
        for (int i = 0; i < stack.Pieces(); ++i)
            seen += stack.At(i).opacity > 0;
        EXPECT_EQ(seen, 7) << count;
    }
    EXPECT_EQ(ComputeLayout(CarouselLike(1), Input(kMonitors[1], 1)).path.Pieces(), 1) << "one window is just that";
}

// Searching or closing a window never resizes the overlay under the cards.
TEST(LayoutCarousel, TheSizeDoesNotDependOnTheNumberOfWindows)
{
    for (int which = 0; which < 3; ++which)
    {
        const auto many = ComputeLayout(CarouselLike(which), Input(kMonitors[1], 12));
        for (const int count : {1, 2, 5})
            EXPECT_EQ(ComputeLayout(CarouselLike(which), Input(kMonitors[1], count)).overlay, many.overlay) << count;
    }
}

TEST(LayoutCarousel, StepsGoTheShortWayRound)
{
    CarouselPath path;
    path.count = 6;
    path.ring  = true;
    EXPECT_EQ(path.Step(0, 1), 1);
    EXPECT_EQ(path.Step(5, 0), 1);
    EXPECT_EQ(path.Step(0, 5), -1);
    path.count = 2;
    EXPECT_EQ(path.Step(1, 0), 1) << "Tab goes on forwards";
    path.ring = false;
    EXPECT_EQ(path.Step(1, 0), -1);
}

TEST(LayoutCarousel, ReadsAndWritesItsOptions)
{
    std::vector<ValidationIssue> issues;
    const auto layout = ParseLayout(
        Json::parse(
            R"({"version": 1, "name": "x", "arrangement": "carousel", "carousel": {"shape": "stack", "sideCards": 4, "tilt": 30, "overlap": 0.5, "sideScale": 0.8}})"),
        &issues);
    EXPECT_TRUE(issues.empty());
    const auto again = ParseLayout(LayoutToJson(layout));
    EXPECT_EQ(again.arrangement, Arrangement::Carousel);
    EXPECT_EQ(again.carousel.shape, CarouselShape::Stack);
    EXPECT_EQ(again.carousel.sideCards, 4);
    EXPECT_DOUBLE_EQ(again.carousel.tilt, 30);
    EXPECT_DOUBLE_EQ(again.carousel.overlap, 0.5);
}

TEST(LayoutGrid, CentresRowsAndTheLastRow)
{
    LayoutDefinition layout     = Make(Arrangement::Grid);
    layout.placement.maxColumns = 4;
    const auto g                = ComputeLayout(layout, Input(kMonitors[1], 7));
    EXPECT_EQ(g.columns, 4);
    EXPECT_EQ(g.rows, 2);
    EXPECT_DOUBLE_EQ(g.items[0].y, g.items[3].y);
    EXPECT_GT(g.items[4].y, g.items[0].y);
    const double rowCentre  = (g.items[0].x + g.items[3].Right()) / 2;
    const double lastCentre = (g.items[4].x + g.items[6].Right()) / 2;
    EXPECT_NEAR(rowCentre, lastCentre, 0.01) << "last row centred under the first";
    EXPECT_FALSE(g.scrolls);
}

TEST(LayoutGrid, OverlayIsCentredOnTheWorkArea)
{
    const auto g = ComputeLayout(Make(Arrangement::Grid), Input(kMonitors[2], 5));
    EXPECT_NEAR(g.overlay.CenterX(), kMonitors[2].workArea.CenterX(), 0.5);
    EXPECT_NEAR(g.overlay.CenterY(), kMonitors[2].workArea.CenterY(), 0.5);
}

TEST(LayoutGrid, ScrollsBeyondMaxRows)
{
    LayoutDefinition layout  = Make(Arrangement::Grid);
    layout.placement.maxRows = 2;
    const auto g             = ComputeLayout(layout, Input(kMonitors[1], 40));
    EXPECT_TRUE(g.scrolls);
    EXPECT_GT(g.contentHeight, g.content.height);
    EXPECT_NEAR(g.content.height, 2 * layout.card.height + layout.card.spacing, 0.01);
    EXPECT_EQ(g.PageSize(), g.columns * 2);
}

TEST(LayoutGrid, ShrinksToFitWhenAsked)
{
    LayoutDefinition layout     = Make(Arrangement::Grid);
    layout.placement.overflow   = Overflow::Shrink;
    layout.placement.maxColumns = 12;
    const auto g                = ComputeLayout(layout, Input(kMonitors[0], 40));
    EXPECT_LT(g.scale, 1.0);
    EXPECT_FALSE(g.scrolls);
    EXPECT_NEAR(g.items[0].width, layout.card.width * g.scale, 0.01);
}

TEST(LayoutGrid, GroupsStartNewRowsUnderHeaders)
{
    LayoutDefinition layout = Make(Arrangement::Grid);
    layout.groupBy          = GroupBy::App;
    GeometryInput input     = Input(kMonitors[1], 5);
    for (int i = 0; i < 5; ++i)
        input.items[i].group = i < 2 ? 0 : 1; // 2 then 3
    const auto g = ComputeLayout(layout, input);
    ASSERT_EQ(g.headers.size(), 2u);
    EXPECT_EQ(g.headers[1].group, 1);
    EXPECT_GT(g.items[2].y, g.items[1].y) << "second group starts a new row";
    EXPECT_GE(g.items[2].y, g.headers[1].rect.Bottom() - 0.01);
}

TEST(LayoutGrid, NavigationMovesBetweenRows)
{
    LayoutDefinition layout     = Make(Arrangement::Grid);
    layout.placement.maxColumns = 4;
    const auto g                = ComputeLayout(layout, Input(kMonitors[1], 8)); // 4 + 4
    EXPECT_EQ(g.Neighbour(1, NavDirection::Down), 5);
    EXPECT_EQ(g.Neighbour(5, NavDirection::Up), 1);
    EXPECT_EQ(g.Neighbour(1, NavDirection::Right), 2);
    EXPECT_EQ(g.Neighbour(0, NavDirection::Left), -1);
    EXPECT_EQ(g.Neighbour(3, NavDirection::Right), -1) << "no wrapping onto the next row";
    EXPECT_EQ(g.Neighbour(5, NavDirection::Down), -1);
}

TEST(LayoutList, IsOneColumn)
{
    const auto g = ComputeLayout(Make(Arrangement::List), Input(kMonitors[1], 6));
    EXPECT_EQ(g.columns, 1);
    for (std::size_t i = 1; i < g.items.size(); ++i)
        EXPECT_GT(g.items[i].y, g.items[i - 1].y);
    EXPECT_EQ(g.Neighbour(2, NavDirection::Down), 3);
}

TEST(LayoutRow, ShrinksOrScrollsHorizontally)
{
    LayoutDefinition layout = Make(Arrangement::Row);
    const auto scroll       = ComputeLayout(layout, Input(kMonitors[0], 40));
    EXPECT_TRUE(scroll.scrolls);
    EXPECT_GT(scroll.contentWidth, scroll.content.width);
    layout.placement.overflow = Overflow::Shrink;
    const auto shrink         = ComputeLayout(layout, Input(kMonitors[0], 12));
    EXPECT_LT(shrink.scale, 1.0);
    EXPECT_FALSE(shrink.scrolls);
}

TEST(LayoutWrap, WidthsFollowWindowShapes)
{
    const auto g = ComputeLayout(Make(Arrangement::Wrap), Input(kMonitors[1], 3)); // 16:9, 4:3, 9:16
    EXPECT_GT(g.items[0].width, g.items[1].width);
    EXPECT_GT(g.items[1].width, g.items[2].width);
}

TEST(LayoutSpread, FourWideWindowsMakeTwoByTwo)
{
    GeometryInput input = Input(kMonitors[1], 4);
    for (auto& item : input.items)
        item.aspect = 16.0 / 9.0;
    const auto g = ComputeLayout(Make(Arrangement::Spread), input);
    EXPECT_NEAR(g.items[0].y, g.items[1].y, 0.5);
    EXPECT_GT(g.items[2].y, g.items[0].y);
    for (const auto& item : g.items)
        EXPECT_NEAR(item.width / item.height, 16.0 / 9.0, 0.01) << "aspect kept";
}

TEST(LayoutFilmstrip, FeaturesTheSelection)
{
    GeometryInput input = Input(kMonitors[1], 5);
    input.selected      = 2; // 9:16 portrait
    const auto g        = ComputeLayout(Make(Arrangement::Filmstrip), input);
    ASSERT_TRUE(g.featured.has_value());
    EXPECT_NEAR(g.featured->width / g.featured->height, 9.0 / 16.0, 0.01);
    EXPECT_LT(g.featured->Bottom(), g.content.y + g.items[0].y + 0.5) << "above the strip";
}

TEST(LayoutCanvas, UsesSavedPositionsSnappedToTheGrid)
{
    LayoutDefinition layout       = Make(Arrangement::Canvas);
    GeometryInput input           = Input(kMonitors[1], 3);
    input.items[0].canvasPosition = Rect{0.101, 0.205, 0.25, 0.3};
    const auto g                  = ComputeLayout(layout, input);
    EXPECT_DOUBLE_EQ(std::fmod(g.items[0].x, layout.canvasSnap), 0.0);
    EXPECT_DOUBLE_EQ(std::fmod(g.items[0].y, layout.canvasSnap), 0.0);
    EXPECT_NEAR(g.items[0].x, 0.101 * g.content.width, layout.canvasSnap);
    EXPECT_GT(g.items[1].width, 0) << "unsaved windows are laid out automatically";
}

TEST(LayoutPlacement, AnchorsAndCursor)
{
    LayoutDefinition layout = Make(Arrangement::Grid);
    GeometryInput input     = Input(kMonitors[1], 3);
    layout.placement.anchor = Anchor::Top;
    EXPECT_NEAR(ComputeLayout(layout, input).overlay.y, layout.placement.screenMargin, 0.01);
    layout.placement.anchor = Anchor::Bottom;
    const auto bottom       = ComputeLayout(layout, input);
    EXPECT_NEAR(bottom.overlay.Bottom(), kMonitors[1].workArea.Bottom() - layout.placement.screenMargin, 0.01);
    layout.placement.anchor = Anchor::Cursor;
    input.cursorX           = 5;
    input.cursorY           = 5;
    const auto cursor       = ComputeLayout(layout, input);
    EXPECT_NEAR(cursor.overlay.x, layout.placement.screenMargin, 0.01) << "clamped inside the work area";
}

TEST(LayoutSearch, BarPositionAndVisibility)
{
    LayoutDefinition layout = Make(Arrangement::Grid);
    GeometryInput input     = Input(kMonitors[1], 3);
    EXPECT_FALSE(ComputeLayout(layout, input).searchBar.has_value()) << "on-type: hidden until typing";
    input.searchVisible = true;
    const auto top      = ComputeLayout(layout, input);
    ASSERT_TRUE(top.searchBar.has_value());
    EXPECT_LT(top.searchBar->Bottom(), top.content.y + 0.5);
    layout.search.position = SearchPosition::Bottom;
    const auto bottom      = ComputeLayout(layout, input);
    EXPECT_GT(bottom.searchBar->y, bottom.content.Bottom() - 0.5);
    layout.search.mode = SearchMode::Hidden;
    EXPECT_FALSE(ComputeLayout(layout, input).searchBar.has_value());
}

TEST(LayoutGeometry, ToPhysicalRoundsOutward)
{
    const Rect physical = ToPhysical(Rect{10.3, 20.7, 100.2, 50.1}, 1.5);
    EXPECT_DOUBLE_EQ(physical.x, 15);
    EXPECT_DOUBLE_EQ(physical.y, 31);
    EXPECT_GE(physical.Right(), (10.3 + 100.2) * 1.5);
}

// ---- Parsing --------------------------------------------------------------------------------

TEST(LayoutParse, ReadsEverySectionAndRoundTrips)
{
    const auto parsed = ParseJson(R"({
        "name": "wall", "displayName": "Preview Wall", "arrangement": "spread",
        "placement": {"anchor": "top", "maxWidth": "95%", "maxHeight": 900, "overflow": "shrink", "maxColumns": 5},
        "card": {"width": 300, "elements": ["preview", "title", "hintKey"], "iconPosition": "left"},
        "groupBy": "monitor",
        "search": {"mode": "always", "position": "bottom", "placeholder": "Find…"},
        "behaviour": {"showDelayMs": 0, "sticky": true},
        "previews": {"quality": "snapshot", "maxLive": 12},
        "filmstrip": {"featuredFraction": 0.5}, "canvas": {"snap": 8}
    })");
    ASSERT_TRUE(parsed);
    std::vector<ValidationIssue> issues;
    const auto layout = ParseLayout(*parsed.value, &issues);
    EXPECT_TRUE(issues.empty());
    EXPECT_EQ(layout.arrangement, Arrangement::Spread);
    EXPECT_EQ(layout.placement.anchor, Anchor::Top);
    EXPECT_TRUE(layout.placement.maxWidth.percent);
    EXPECT_DOUBLE_EQ(layout.placement.maxWidth.value, 95);
    EXPECT_FALSE(layout.placement.maxHeight.percent);
    EXPECT_EQ(layout.card.elements.size(), 3u);
    EXPECT_TRUE(layout.card.Has(CardElement::HintKey));
    EXPECT_FALSE(layout.card.Has(CardElement::Icon));
    EXPECT_EQ(layout.groupBy, GroupBy::Monitor);
    EXPECT_EQ(layout.search.mode, SearchMode::Always);
    EXPECT_EQ(layout.behaviour.showDelayMs, 0);
    EXPECT_EQ(layout.previews.quality, PreviewQuality::Snapshot);

    std::vector<ValidationIssue> again;
    const auto copy = ParseLayout(LayoutToJson(layout), &again);
    EXPECT_TRUE(again.empty());
    EXPECT_EQ(LayoutToJson(copy), LayoutToJson(layout));
}

TEST(LayoutParse, ReportsBadFieldsAndKeepsDefaults)
{
    const auto parsed = ParseJson(R"({
        "arrangement": "spiral",
        "placement": {"maxWidth": "150%", "maxColumns": 0},
        "card": {"elements": ["icon", "sparkle"], "height": -5},
        "colour": "red"
    })");
    std::vector<ValidationIssue> issues;
    const auto layout = ParseLayout(*parsed.value, &issues);
    const auto has    = [&](const char* path, Severity severity)
    {
        return std::any_of(issues.begin(), issues.end(),
                           [&](const auto& i) { return i.path == path && i.severity == severity; });
    };
    EXPECT_TRUE(has("/arrangement", Severity::Error));
    EXPECT_TRUE(has("/placement/maxWidth", Severity::Error));
    EXPECT_TRUE(has("/placement/maxColumns", Severity::Error));
    EXPECT_TRUE(has("/card/elements/1", Severity::Error));
    EXPECT_TRUE(has("/card/height", Severity::Error));
    EXPECT_TRUE(has("/colour", Severity::Warning));
    EXPECT_EQ(layout.arrangement, Arrangement::Grid);
    EXPECT_DOUBLE_EQ(layout.card.height, 180);
}

TEST(LayoutSpacing, ThemeSpacingScaleWidensTheGaps)
{
    LayoutDefinition layout     = Make(Arrangement::Grid);
    layout.placement.maxColumns = 4;
    const auto normal           = ComputeLayout(layout, Input(kMonitors[1], 4));
    ApplySpacingScale(layout, 2.0);
    EXPECT_DOUBLE_EQ(layout.card.spacing, 24);
    EXPECT_DOUBLE_EQ(layout.placement.margin, 32);
    const auto wide = ComputeLayout(layout, Input(kMonitors[1], 4));
    EXPECT_NEAR(wide.items[1].x - wide.items[0].Right(), 2 * (normal.items[1].x - normal.items[0].Right()), 0.01);
    EXPECT_GT(wide.overlay.width, normal.overlay.width);
}

TEST(LayoutSpacing, ScaleIsClampedToTheThemeRange)
{
    LayoutDefinition layout;
    ApplySpacingScale(layout, 10);
    EXPECT_DOUBLE_EQ(layout.card.spacing, 24) << "at most 2x";
    LayoutDefinition small;
    ApplySpacingScale(small, 0);
    EXPECT_DOUBLE_EQ(small.card.spacing, 6) << "at least 0.5x";
}

TEST(LayoutSpacing, CardScaleMakesCardsBiggerOrSmaller)
{
    LayoutDefinition layout = Make(Arrangement::Grid);
    const auto normal       = ComputeLayout(layout, Input(kMonitors[2], 3));
    ApplyCardScale(layout, 1.5);
    EXPECT_DOUBLE_EQ(layout.card.width, 330);
    const auto big = ComputeLayout(layout, Input(kMonitors[2], 3));
    EXPECT_NEAR(big.items[0].width, normal.items[0].width * 1.5, 0.01);
    LayoutDefinition clamped;
    ApplyCardScale(clamped, 5);
    EXPECT_DOUBLE_EQ(clamped.card.width, 440) << "at most 2x";
}

// ---- One overlay per monitor ----------------------------------------------------------------

namespace
{
    // A 1920x1080 monitor at 100% and, to its right, a 2560x1440 one at 150% (DIPs are per monitor).
    const Monitor kLeft  = {"left", {0, 0, 1920, 1032}, 1.0};
    const Monitor kRight = {"right", {1280, 0, 1706.67, 928}, 1.5};

    MonitorPanelInput Panel(const Monitor& monitor, std::vector<int> entries, int monitorId, int selected)
    {
        MonitorPanelInput panel;
        panel.input          = Input(monitor, static_cast<int>(entries.size()));
        const auto found     = std::find(entries.begin(), entries.end(), selected);
        panel.input.selected = found == entries.end() ? -1 : static_cast<int>(found - entries.begin());
        panel.entries        = std::move(entries);
        panel.monitor        = monitorId;
        return panel;
    }

    double PhysicalX(const LayoutGeometry& g, const Rect& item)
    {
        return (g.overlay.x + g.content.x + item.CenterX()) * g.dpiScale;
    }
}

TEST(LayoutPanels, EachMonitorGetsItsOwnOverlay)
{
    LayoutDefinition layout = Make(Arrangement::Grid);
    layout.search.mode      = SearchMode::Always;
    // Entries 0, 2, 3 on the left (main) monitor, 1 and 4 on the right one.
    const auto g = ComputePanels(layout, {Panel(kLeft, {0, 2, 3}, 1, 0), Panel(kRight, {1, 4}, 2, 0)}, 5);
    ASSERT_EQ(g.panels.size(), 2u);
    EXPECT_EQ(g.panels[0].monitor, 1);
    EXPECT_EQ(g.panels[1].monitor, 2);
    EXPECT_EQ(g.panels[1].geometry->items.size(), 2u);
    EXPECT_TRUE(kLeft.workArea.Contains(g.panels[0].geometry->overlay, 0.5));
    EXPECT_TRUE(kRight.workArea.Contains(g.panels[1].geometry->overlay, 0.5));
    EXPECT_DOUBLE_EQ(g.panels[1].geometry->dpiScale, 1.5);
    EXPECT_TRUE(g.panels[0].geometry->searchBar.has_value());
    EXPECT_FALSE(g.panels[1].geometry->searchBar.has_value()) << "only the main panel searches";

    // The top-level geometry is the main panel's, with a place for every entry.
    ASSERT_EQ(g.items.size(), 5u);
    EXPECT_EQ(g.overlay.x, g.panels[0].geometry->overlay.x);
    EXPECT_GT(g.items[2].width, 0);
    EXPECT_EQ(g.items[1].width, 0) << "on the other monitor";
    EXPECT_EQ(g.PanelOf(4), std::make_pair(1, 1));
    EXPECT_EQ(g.PanelOf(3), std::make_pair(0, 2));
    EXPECT_EQ(g.PanelOf(9), std::make_pair(-1, -1));
    EXPECT_EQ(ComputeLayout(layout, Input(kLeft, 2)).PanelOf(1), std::make_pair(0, 1)) << "no panels";
}

TEST(LayoutPanels, ArrowsMoveWithinAMonitorThenToTheNextOne)
{
    LayoutDefinition layout = Make(Arrangement::Row);
    const auto g            = ComputePanels(layout, {Panel(kLeft, {0, 2, 3}, 1, 0), Panel(kRight, {1, 4}, 2, -1)}, 5);
    // Within the left monitor first.
    EXPECT_EQ(g.Neighbour(0, NavDirection::Right), 2);
    EXPECT_EQ(g.Neighbour(2, NavDirection::Right), 3);
    // From its last card on to the right monitor's card nearest to it (its first).
    EXPECT_EQ(g.Neighbour(3, NavDirection::Right), 1);
    EXPECT_EQ(g.Neighbour(1, NavDirection::Right), 4);
    EXPECT_EQ(g.Neighbour(4, NavDirection::Right), -1) << "no monitor further right";
    // And back: from the right monitor's first card to the left monitor's nearest (its last).
    EXPECT_EQ(g.Neighbour(1, NavDirection::Left), 3);
    EXPECT_EQ(g.Neighbour(0, NavDirection::Left), -1);
    EXPECT_EQ(g.Neighbour(0, NavDirection::Up), -1) << "no monitor above";
    EXPECT_EQ(g.Neighbour(3, NavDirection::Down), -1) << "the other monitor is beside, not below";
    EXPECT_LT(PhysicalX(g, g.items[3]), PhysicalX(*g.panels[1].geometry, g.panels[1].geometry->items[0]));
}

TEST(LayoutPanels, SkipsEmptyPanelsAndKeepsTheMainOne)
{
    LayoutDefinition layout = Make(Arrangement::Grid);
    // Everything is on the right monitor; the main (left) one only has the search bar.
    const auto g = ComputePanels(layout, {Panel(kLeft, {}, 1, -1), Panel(kRight, {0, 1}, 2, 0)}, 2);
    ASSERT_EQ(g.panels.size(), 2u);
    EXPECT_TRUE(g.panels[0].geometry->items.empty());
    EXPECT_EQ(g.Neighbour(0, NavDirection::Left), -1) << "the empty main panel has nothing to select";
    EXPECT_GE(g.PageSize(), 0);
    EXPECT_TRUE(ComputePanels(layout, {}, 0).panels.empty());
}

TEST(LayoutParse, ReadsMonitorEach)
{
    const auto parsed = ParseJson(R"({"name": "x", "arrangement": "grid", "placement": {"monitor": "each"}})");
    ASSERT_TRUE(parsed);
    std::vector<ValidationIssue> issues;
    const auto layout = ParseLayout(*parsed.value, &issues);
    EXPECT_TRUE(issues.empty());
    EXPECT_EQ(layout.placement.monitor, MonitorRule::Each);
    EXPECT_EQ(LayoutToJson(layout)["placement"]["monitor"], "each");
}
