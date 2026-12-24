#include <gtest/gtest.h>

#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Customization/TemplateDesigner.h"

using namespace AltTabPlus::Customization;
using AltTabPlus::Settings::Json;
using Path = TemplateDesigner::Path;

namespace
{
    CardTemplate GridCard()
    {
        return TemplateFromV1(Catalog().LoadLayout("grid"));
    }

    CardTemplate Empty()
    {
        CardTemplate card;
        card.root.id        = "root";
        card.root.type      = ElementType::Stack;
        card.root.direction = StackDirection::Vertical;
        return card;
    }
}

// The built-in Grid card can be built from an empty template
// using only designer edits.
TEST(TemplateDesigner, BuildsTheGridCardFromEmpty)
{
    const CardTemplate grid = GridCard();
    TemplateDesigner designer(Empty(), grid);
    // Rebuild every element of the grid card in tree order, then set each one's properties.
    TemplateDesigner reference(grid);
    for (const auto& path : reference.AllPaths())
    {
        const TemplateElement* source = reference.At(path);
        if (path.empty())
            continue;
        Path parent(path.begin(), path.end() - 1);
        auto element       = TemplateDesigner::NewElement(source->type);
        element.id         = source->id;
        element.children   = {};
        const auto refused = designer.Insert(parent, path.back(), element);
        ASSERT_FALSE(refused) << source->id << ": " << *refused;
    }
    // Then every property, as the inspector would.
    for (const auto& path : reference.AllPaths())
    {
        const Json want = reference.Document()[Json::json_pointer(TemplateDesigner::Pointer(path))];
        const Json have = designer.Document()[Json::json_pointer(TemplateDesigner::Pointer(path))];
        for (const auto& [key, value] : have.items())
        {
            if (key != "children" && !want.contains(key))
                ASSERT_FALSE(designer.Set(path, key, Json(nullptr))) << key;
        }
        for (const auto& [key, value] : want.items())
        {
            if (key != "children")
                ASSERT_FALSE(designer.Set(path, key, value)) << TemplateDesigner::Pointer(path) << " " << key;
        }
    }
    EXPECT_EQ(designer.Template(), grid);
}

TEST(TemplateDesigner, EditsUndoAndRedo)
{
    TemplateDesigner designer(GridCard());
    const auto original = designer.Template();
    const auto title    = designer.Find("title");
    ASSERT_TRUE(title);
    ASSERT_FALSE(designer.Set(*title, "text", "{appName} — {title}"));
    ASSERT_FALSE(designer.Insert({}, 0, TemplateDesigner::FieldElement("desktop.name")));
    EXPECT_TRUE(designer.Find("desktop-name")) << "field ids drop the dots";
    EXPECT_TRUE(designer.Modified());
    EXPECT_TRUE(designer.Undo());
    EXPECT_FALSE(designer.Find("desktop-name"));
    EXPECT_TRUE(designer.Undo());
    EXPECT_EQ(designer.Template(), original);
    EXPECT_FALSE(designer.Undo()) << "nothing more to undo";
    EXPECT_TRUE(designer.Redo());
    EXPECT_EQ(designer.At(*designer.Find("title"))->text, "{appName} — {title}");
    // A new edit drops what could have been redone.
    ASSERT_FALSE(designer.Remove(*designer.Find("close")));
    EXPECT_FALSE(designer.CanRedo());
    EXPECT_FALSE(designer.Find("close"));
}

TEST(TemplateDesigner, RefusesWhatTheLoaderWouldRefuse)
{
    TemplateDesigner designer(GridCard());
    const auto before = designer.Template();
    const auto title  = *designer.Find("title");
    EXPECT_TRUE(designer.Set(title, "role", "huge"));
    EXPECT_TRUE(designer.Insert(title, 0, TemplateDesigner::NewElement(ElementType::Icon))) << "text isn't a stack";
    EXPECT_TRUE(designer.Insert({}, 0, TemplateDesigner::NewElement(ElementType::Search))) << "panel only";
    EXPECT_TRUE(designer.Remove({}));
    EXPECT_TRUE(designer.MoveTo({}, {}, 0));
    // The 64-element cap.
    TemplateDesigner big(Empty());
    std::optional<std::string> refused;
    for (int i = 0; i < 70 && !refused; ++i)
        refused = big.Insert({}, 0, TemplateDesigner::NewElement(ElementType::Shape));
    ASSERT_TRUE(refused);
    EXPECT_NE(refused->find("at most 64"), std::string::npos) << *refused;
    EXPECT_EQ(big.ElementCount(), kMaxTemplateElements);
    EXPECT_EQ(designer.Template(), before) << "refused edits change nothing";
    EXPECT_FALSE(designer.CanUndo());
}

TEST(TemplateDesigner, MovesDuplicatesAndResets)
{
    TemplateDesigner designer(GridCard());
    const auto header = designer.Find("title");
    ASSERT_TRUE(header);
    // Duplicate gives fresh ids, next to the original.
    ASSERT_FALSE(designer.Duplicate(*header));
    const auto copy = designer.Find("title2");
    ASSERT_TRUE(copy);
    EXPECT_EQ(copy->back(), header->back() + 1);
    // Move the copy to the start of the root stack.
    ASSERT_FALSE(designer.MoveTo(*copy, {}, 0));
    EXPECT_EQ(*designer.Find("title2"), (Path{0}));
    EXPECT_TRUE(designer.MoveTo({0}, {0}, 0)) << "not into itself";
    // Reset an edited element to the preset; an element the preset doesn't have can't be reset.
    const auto title = *designer.Find("title");
    ASSERT_FALSE(designer.Set(title, "lines", 3));
    ASSERT_FALSE(designer.Reset(title));
    const TemplateDesigner preset(GridCard());
    EXPECT_EQ(*designer.At(title), *preset.At(*preset.Find("title")));
    EXPECT_TRUE(designer.Reset(*designer.Find("title2")));
    ASSERT_FALSE(designer.ResetAll());
    EXPECT_EQ(designer.Template(), GridCard());
    EXPECT_TRUE(designer.Undo()) << "reset all is one step";
}

// Dragging from the palette or the tree: where a drop goes, and where a moved element ends up.
TEST(TemplateDesigner, DropsGoBeforeAfterOrIntoTheTarget)
{
    using DropAt = TemplateDesigner::DropAt;
    EXPECT_EQ(TemplateDesigner::DropZone(ElementType::Stack, true, 0.1), DropAt::Into)
        << "the root only takes children";
    EXPECT_EQ(TemplateDesigner::DropZone(ElementType::Stack, false, 0.1), DropAt::Before);
    EXPECT_EQ(TemplateDesigner::DropZone(ElementType::Stack, false, 0.5), DropAt::Into);
    EXPECT_EQ(TemplateDesigner::DropZone(ElementType::Stack, false, 0.9), DropAt::After);
    EXPECT_EQ(TemplateDesigner::DropZone(ElementType::Text, false, 0.4), DropAt::Before);
    EXPECT_EQ(TemplateDesigner::DropZone(ElementType::Text, false, 0.6), DropAt::After);

    TemplateDesigner designer(Empty());
    ASSERT_FALSE(designer.Insert({}, 0, TemplateDesigner::NewElement(ElementType::Text)));
    ASSERT_FALSE(designer.Insert({}, 1, TemplateDesigner::NewElement(ElementType::Stack)));
    // root: [text, stack]
    EXPECT_EQ(designer.DropPlace({}, DropAt::Into), (std::pair{Path{}, std::size_t{2}}));
    EXPECT_FALSE(designer.DropPlace({}, DropAt::Before)) << "nothing goes beside the root";
    EXPECT_EQ(designer.DropPlace({0}, DropAt::Before), (std::pair{Path{}, std::size_t{0}}));
    EXPECT_EQ(designer.DropPlace({0}, DropAt::After), (std::pair{Path{}, std::size_t{1}}));
    EXPECT_FALSE(designer.DropPlace({0}, DropAt::Into)) << "text holds nothing";
    EXPECT_EQ(designer.DropPlace({1}, DropAt::Into), (std::pair{Path{1}, std::size_t{0}}));
    EXPECT_FALSE(designer.DropPlace({7}, DropAt::After));
}

TEST(TemplateDesigner, MovedPathIsWhereMoveToLeavesTheElement)
{
    // root: [a, b, s: [c, d], e]
    const auto make = []
    {
        TemplateDesigner designer(Empty());
        for (const auto* id : {"a", "b", "s", "e"})
        {
            auto element =
                TemplateDesigner::NewElement(std::string(id) == "s" ? ElementType::Stack : ElementType::Text);
            element.id = id;
            EXPECT_FALSE(designer.Insert({}, 9, element));
        }
        for (const auto* id : {"c", "d"})
        {
            auto element = TemplateDesigner::NewElement(ElementType::Text);
            element.id   = id;
            EXPECT_FALSE(designer.Insert({2}, 9, element));
        }
        return designer;
    };
    struct Case
    {
        const char* id;
        Path parent;
        std::size_t index;
    };
    for (const auto& move : std::vector<Case>{{"a", {}, 3},  // later in the same parent
                                              {"e", {}, 0},  // earlier in the same parent
                                              {"a", {}, 99}, // past the end
                                              {"a", {2}, 1}, // into a later sibling (its path shifts)
                                              {"d", {}, 0},  // out to the root
                                              {"e", {2}, 0}, // into an earlier sibling
                                              {"b", {}, 2}}) // just after itself: no change
    {
        auto designer      = make();
        const Path path    = *designer.Find(move.id);
        const Path planned = designer.MovedPath(path, move.parent, move.index);
        ASSERT_FALSE(designer.MoveTo(path, move.parent, move.index)) << move.id;
        EXPECT_EQ(designer.Find(move.id), planned) << move.id << " to index " << move.index;
    }
}

TEST(TemplateDesigner, ImportsATemplateFromALayoutOrAComponentFile)
{
    const Catalog catalog; // built-ins only
    // A v1 layout gives its v2 equivalent, following "basedOn".
    auto imported = ReadTemplateFile(catalog, Json{{"basedOn", "grid"}}, TemplateKind::Card);
    ASSERT_TRUE(imported.whole) << imported.error;
    EXPECT_EQ(*imported.whole, GridCard());
    imported = ReadTemplateFile(catalog, Json{{"basedOn", "grid"}}, TemplateKind::Panel);
    ASSERT_TRUE(imported.whole) << imported.error;
    EXPECT_EQ(imported.whole->kind, TemplateKind::Panel);

    // A v2 layout gives its own template.
    const auto v2 = Json::parse(R"({ "version": 2, "basedOn": "compact",
        "card": { "template": { "root": { "type": "stack", "children": [
            { "id": "only", "type": "text", "text": "{appName}" } ] } } } })");
    imported      = ReadTemplateFile(catalog, v2, TemplateKind::Card);
    ASSERT_TRUE(imported.whole) << imported.error;
    ASSERT_EQ(imported.whole->root.children.size(), 1u);
    EXPECT_EQ(imported.whole->root.children[0].id, "only");

    // A component is one element.
    imported = ReadTemplateFile(catalog, Json::parse(R"({ "id": "badge", "type": "hint" })"), TemplateKind::Card);
    ASSERT_TRUE(imported.element) << imported.error;
    EXPECT_EQ(imported.element->type, ElementType::Hint);
    EXPECT_FALSE(imported.whole);

    // What can't be read says why.
    EXPECT_FALSE(ReadTemplateFile(catalog, Json{{"basedOn", "no-such-layout"}}, TemplateKind::Card).error.empty());
    EXPECT_FALSE(ReadTemplateFile(catalog, Json{{"colors", Json::object()}}, TemplateKind::Card).error.empty());
    EXPECT_FALSE(ReadTemplateFile(catalog, Json::array(), TemplateKind::Card).error.empty());
    imported = ReadTemplateFile(catalog, Json::parse(R"({ "type": "search" })"), TemplateKind::Card);
    EXPECT_FALSE(imported.element) << "panel slots don't go in cards";
    EXPECT_FALSE(imported.error.empty());
}

TEST(TemplateDesigner, ReplaceIsOneUndoStepOfTheSameKind)
{
    TemplateDesigner designer(Empty());
    ASSERT_FALSE(designer.Replace(GridCard()));
    EXPECT_EQ(designer.Template(), GridCard());
    EXPECT_TRUE(designer.Undo());
    EXPECT_EQ(designer.Template(), Empty());
    auto panel = PanelFromV1(Catalog().LoadLayout("grid"));
    EXPECT_TRUE(designer.Replace(panel)) << "a panel can't replace a card";
}

TEST(TemplateDesigner, NudgeMovesByMarginsAndResizeSetsDips)
{
    TemplateDesigner designer(Empty());
    auto stack      = TemplateDesigner::NewElement(ElementType::Stack);
    stack.id        = "layers";
    stack.direction = StackDirection::Layers;
    ASSERT_FALSE(designer.Insert({}, 0, stack));
    auto dot   = TemplateDesigner::NewElement(ElementType::Shape);
    dot.id     = "dot";
    dot.anchor = ElementAnchor::BottomRight;
    ASSERT_FALSE(designer.Insert({0}, 0, dot));
    const Path path{0, 0};
    // Bottom-right: moving left and up grows the right and bottom margins.
    ASSERT_FALSE(designer.Nudge(path, -10, -4));
    EXPECT_EQ(designer.At(path)->margin, (Edges{0, 0, 10, 4}));
    ASSERT_FALSE(designer.Nudge(path, 25, 0));
    EXPECT_EQ(designer.At(path)->margin, (Edges{0, 0, 0, 4})) << "margins stop at 0";
    // Centre anchors move by the whole step.
    ASSERT_FALSE(designer.Set(path, "anchor", "center"));
    ASSERT_FALSE(designer.Set(path, "margin", Json(nullptr)));
    ASSERT_FALSE(designer.Nudge(path, 6, 0));
    EXPECT_EQ(designer.At(path)->margin, (Edges{6, 0, 0, 0}));
    const auto placed = SolveTemplate(designer.Template(), {}, 100, 100);
    // In a stack, leading margins.
    ASSERT_FALSE(designer.Nudge({0}, 3, 7));
    EXPECT_EQ(designer.At({0})->margin, (Edges{3, 7, 0, 0}));
    ASSERT_FALSE(designer.Resize(path, 40.3, 12));
    EXPECT_EQ(designer.At(path)->width, (ElementSize{ElementSize::Kind::Dips, 40.5}));
    EXPECT_EQ(designer.At(path)->height, (ElementSize{ElementSize::Kind::Dips, 12}));
    EXPECT_FALSE(placed.empty());
}

TEST(TemplateDesigner, PanelPaletteAndFields)
{
    TemplateDesigner card(GridCard());
    TemplateDesigner panel(PanelFromV1(Catalog().LoadLayout("grid")));
    EXPECT_EQ(panel.Kind(), TemplateKind::Panel);
    const auto types = panel.PaletteTypes();
    EXPECT_NE(std::find(types.begin(), types.end(), ElementType::Search), types.end());
    EXPECT_EQ(std::find(types.begin(), types.end(), ElementType::Icon), types.end());
    EXPECT_EQ(std::find(types.begin(), types.end(), ElementType::Content), types.end()) << "there's only one";
    EXPECT_TRUE(panel.Remove(*panel.Find("content"))) << "a panel can't lose its cards";
    ASSERT_FALSE(panel.Insert(*panel.Find("frame"), 0, TemplateDesigner::FieldElement("count")));
    EXPECT_EQ(panel.At(*panel.Find("count"))->text, "{count}");
}

TEST(TemplateDesigner, SnapsToEdgesAndCentres)
{
    const Rect moving{10, 10, 20, 20};
    const std::vector<Rect> targets = {{0, 0, 100, 100}, {50, 60, 30, 10}};
    // Moving right by 18: the right edge (48) is 2 from the sibling's left edge (50).
    auto snapped = SnapMove(moving, 18, 0, targets);
    EXPECT_DOUBLE_EQ(snapped.dx, 20);
    ASSERT_FALSE(snapped.guides.empty());
    EXPECT_TRUE(snapped.guides[0].vertical);
    EXPECT_DOUBLE_EQ(snapped.guides[0].at, 50);
    // Centre on the parent's centre (50): centre 20 + 29 = 49.
    snapped = SnapMove(moving, 0, 29, targets);
    EXPECT_DOUBLE_EQ(snapped.dy, 30);
    // Far from everything: unchanged, no guides.
    snapped = SnapMove(moving, 7, 0, {{200, 200, 10, 10}});
    EXPECT_DOUBLE_EQ(snapped.dx, 7);
    EXPECT_TRUE(snapped.guides.empty());
}

TEST(TemplateDesigner, CostReadoutWarnsBeforeTheBudget)
{
    const auto grid = EstimateCost(GridCard(), 32);
    EXPECT_GT(grid.elementsPerCard, 3);
    EXPECT_FALSE(grid.overBudget) << grid.estimatedMs;
    EXPECT_FALSE(grid.overCaps);
    // 20 drawn elements per card on 32 cards is over the 33 ms budget.
    CardTemplate heavy = Empty();
    for (int i = 0; i < 20; ++i)
        heavy.root.children.push_back(TemplateDesigner::NewElement(ElementType::Shape));
    const auto cost = EstimateCost(heavy, 32);
    EXPECT_EQ(cost.elementsPerCard, 20) << "the background-less root stack isn't drawn";
    EXPECT_TRUE(cost.overBudget) << cost.estimatedMs;
    EXPECT_FALSE(EstimateCost(heavy, 4).overBudget);
}

namespace
{
    // A layered 300 × 100 card with three 20 × 20 boxes.
    CardTemplate ThreeBoxes(double a, double b, double c)
    {
        CardTemplate card;
        card.root.id = "root";
        for (const auto& [id, left] : {std::pair{"a", a}, std::pair{"b", b}, std::pair{"c", c}})
        {
            auto box        = TemplateDesigner::NewElement(ElementType::Shape);
            box.id          = id;
            box.width       = {ElementSize::Kind::Dips, 20};
            box.height      = {ElementSize::Kind::Dips, 20};
            box.margin.left = left;
            card.root.children.push_back(box);
        }
        return card;
    }

    Rect RectOf(const CardTemplate& card, std::string_view id)
    {
        for (const auto& p : SolveTemplate(card, {}, 300, 100))
        {
            if (p.element->id == id)
                return p.rect;
        }
        return {};
    }
}

TEST(TemplateDesigner, AlignsToTheParentInLayers)
{
    TemplateDesigner designer(ThreeBoxes(10, 50, 200));
    const auto b = *designer.Find("b");
    ASSERT_FALSE(designer.Align(b, TemplateDesigner::AlignTo::Right));
    EXPECT_EQ(designer.At(b)->anchor, ElementAnchor::TopRight);
    EXPECT_DOUBLE_EQ(RectOf(designer.Template(), "b").x, 280);
    ASSERT_FALSE(designer.Align(b, TemplateDesigner::AlignTo::CenterY));
    EXPECT_EQ(designer.At(b)->anchor, ElementAnchor::Right) << "keeps the horizontal side";
    EXPECT_DOUBLE_EQ(RectOf(designer.Template(), "b").y, 40);
    ASSERT_FALSE(designer.Align(b, TemplateDesigner::AlignTo::Left));
    ASSERT_FALSE(designer.Align(b, TemplateDesigner::AlignTo::Top));
    EXPECT_EQ(designer.At(b)->anchor, ElementAnchor::TopLeft);
    EXPECT_EQ(designer.Document()["root"]["children"][1].count("margin"), 0u) << "margins on both axes cleared";
    EXPECT_TRUE(designer.Align({}, TemplateDesigner::AlignTo::Left)) << "the root has no parent";
}

TEST(TemplateDesigner, AlignsAcrossAStackOnly)
{
    TemplateDesigner designer(GridCard());
    // The grid card's root is a column: across it is horizontal.
    ASSERT_EQ(designer.Template().root.direction, StackDirection::Vertical);
    const Path first{0};
    ASSERT_FALSE(designer.Align(first, TemplateDesigner::AlignTo::Right));
    EXPECT_EQ(designer.At(first)->align, ElementAlign::End);
    ASSERT_FALSE(designer.Align(first, TemplateDesigner::AlignTo::CenterX));
    EXPECT_EQ(designer.At(first)->align, ElementAlign::Center);
    const auto before = designer.Template();
    EXPECT_TRUE(designer.Align(first, TemplateDesigner::AlignTo::Top)) << "along a column the order decides";
    EXPECT_EQ(designer.Template(), before);
}

TEST(TemplateDesigner, DistributesLayeredChildrenEvenly)
{
    TemplateDesigner designer(ThreeBoxes(10, 50, 200));
    const auto placed = SolveTemplate(designer.Template(), {}, 300, 100);
    ASSERT_FALSE(designer.Distribute({}, true, placed));
    // First at 10, last at 200..220: the middle box goes halfway, at 105.
    EXPECT_DOUBLE_EQ(RectOf(designer.Template(), "a").x, 10);
    EXPECT_DOUBLE_EQ(RectOf(designer.Template(), "b").x, 105);
    EXPECT_DOUBLE_EQ(RectOf(designer.Template(), "c").x, 200);
    EXPECT_TRUE(designer.Undo()) << "one step";
    EXPECT_DOUBLE_EQ(RectOf(designer.Template(), "b").x, 50);
    EXPECT_FALSE(designer.CanUndo());

    TemplateDesigner two(ThreeBoxes(10, 50, 200));
    ASSERT_FALSE(two.Remove(*two.Find("c")));
    EXPECT_TRUE(two.Distribute({}, true, SolveTemplate(two.Template(), {}, 300, 100))) << "needs three";
}

TEST(TemplateDesigner, DistributingAStackClearsMarginsAlongIt)
{
    CardTemplate card                = ThreeBoxes(10, 50, 200);
    card.root.direction              = StackDirection::Horizontal;
    card.root.spacing                = 8;
    card.root.children[1].margin.top = 4;
    TemplateDesigner designer(card);
    EXPECT_TRUE(designer.Distribute({}, false, {})) << "a row spreads horizontally";
    ASSERT_FALSE(designer.Distribute({}, true, {}));
    for (const auto& child : designer.Template().root.children)
    {
        EXPECT_EQ(child.margin.left, 0);
        EXPECT_EQ(child.margin.right, 0);
    }
    EXPECT_EQ(designer.Template().root.children[1].margin.top, 4) << "the other axis is kept";
    EXPECT_DOUBLE_EQ(RectOf(designer.Template(), "b").x - RectOf(designer.Template(), "a").x, 28);
}

// The Quick tab: the parts of a card, each switched on or off without knowing the tree.
TEST(TemplateDesigner, PartsCanBeHiddenAndShownAgain)
{
    TemplateDesigner designer(GridCard());
    const auto parts = designer.Parts();
    ASSERT_FALSE(parts.empty());
    EXPECT_TRUE(std::any_of(parts.begin(), parts.end(),
                            [](const auto& p) { return p.element->type == ElementType::Thumbnail; }))
        << "the preview is a part, badges on it or not";
    for (const auto& part : parts)
    {
        EXPECT_FALSE(part.path.empty()) << "the root isn't a part";
        EXPECT_NE(part.element->type, ElementType::Stack);
        EXPECT_TRUE(part.shown);
    }
    const auto close = designer.Find("close");
    ASSERT_TRUE(close.has_value());
    const int elements = designer.ElementCount();

    EXPECT_FALSE(designer.SetShown(*close, false).has_value());
    EXPECT_EQ(designer.ElementCount(), elements) << "hidden, not deleted: it keeps its place";
    ASSERT_TRUE(designer.At(*close)->visible.has_value());
    EXPECT_TRUE(TemplateDesigner::IsNever(*designer.At(*close)->visible));
    EXPECT_TRUE(designer.Modified());
    bool seenHidden = false;
    for (const auto& part : designer.Parts())
        seenHidden |= part.path == *close && !part.shown;
    EXPECT_TRUE(seenHidden) << "the Quick tab shows it switched off";

    EXPECT_FALSE(designer.SetShown(*close, false).has_value()) << "already hidden: nothing to do";
    EXPECT_FALSE(designer.SetShown(*close, true).has_value());
    EXPECT_FALSE(designer.At(*close)->visible.has_value()) << "the preset had no condition";
    EXPECT_FALSE(designer.Modified());
    EXPECT_TRUE(designer.Undo());
    ASSERT_TRUE(designer.At(*close)->visible.has_value()) << "undo hides it again";
    EXPECT_TRUE(TemplateDesigner::IsNever(*designer.At(*close)->visible));

    EXPECT_TRUE(designer.SetShown({}, false).has_value()) << "the card itself is always shown";
}

TEST(TemplateDesigner, ShowingAPartBringsBackThePresetsCondition)
{
    CardTemplate card = Empty();
    TemplateElement badge;
    badge.id   = "minimised";
    badge.type = ElementType::Badges;
    ElementCondition onlyMinimised;
    onlyMinimised.field = "state";
    onlyMinimised.test  = ElementCondition::Test::Is;
    onlyMinimised.value = "minimized";
    badge.visible       = onlyMinimised;
    card.root.children.push_back(badge);

    TemplateDesigner designer(card);
    const Path path{0};
    EXPECT_FALSE(designer.SetShown(path, false).has_value());
    EXPECT_FALSE(designer.SetShown(path, true).has_value());
    ASSERT_TRUE(designer.At(path)->visible.has_value());
    EXPECT_EQ(*designer.At(path)->visible, onlyMinimised);
}
