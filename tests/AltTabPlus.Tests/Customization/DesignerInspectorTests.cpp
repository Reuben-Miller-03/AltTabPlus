#include <gtest/gtest.h>

#include <algorithm>

#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Customization/DesignerInspector.h"
#include "AltTabPlus.Customization/TemplateDesigner.h"

using namespace AltTabPlus::Customization;
using AltTabPlus::Settings::Json;

namespace
{
    std::vector<std::string> Keys(const std::vector<InspectorProperty>& properties)
    {
        std::vector<std::string> keys;
        for (const auto& p : properties)
            keys.push_back(p.key);
        return keys;
    }

    bool Has(const std::vector<InspectorProperty>& properties, const std::string& key)
    {
        const auto keys = Keys(properties);
        return std::find(keys.begin(), keys.end(), key) != keys.end();
    }

    TemplateElement Stack(StackDirection direction)
    {
        TemplateElement e = TemplateDesigner::NewElement(ElementType::Stack);
        e.direction       = direction;
        return e;
    }
}

TEST(DesignerInspector, TextShowsItsContentAndNoContainerProperties)
{
    const auto parent     = Stack(StackDirection::Vertical);
    const auto text       = TemplateDesigner::NewElement(ElementType::Text);
    const auto properties = InspectorProperties(text, &parent, TemplateKind::Card);
    for (const char* key : {"text", "fallback", "role", "lines", "trim", "width", "height", "align", "margin",
                            "style.color", "style.opacity", "visible", "id"})
        EXPECT_TRUE(Has(properties, key)) << key;
    for (const char* key : {"direction", "spacing", "padding", "anchor", "style.background", "command", "source"})
        EXPECT_FALSE(Has(properties, key)) << key;
}

TEST(DesignerInspector, AnElementInALayeredParentIsAnchoredNotAligned)
{
    const auto parent = Stack(StackDirection::Layers);
    const auto properties =
        InspectorProperties(TemplateDesigner::NewElement(ElementType::Icon), &parent, TemplateKind::Card);
    EXPECT_TRUE(Has(properties, "anchor"));
    EXPECT_FALSE(Has(properties, "align"));
}

TEST(DesignerInspector, TheRootHasNoPlaceInAParent)
{
    const auto properties = InspectorProperties(Stack(StackDirection::Vertical), nullptr, TemplateKind::Card);
    for (const char* key : {"anchor", "align", "margin"})
        EXPECT_FALSE(Has(properties, key)) << key;
    for (const char* key : {"direction", "spacing", "padding", "style.background"})
        EXPECT_TRUE(Has(properties, key)) << key;
}

TEST(DesignerInspector, LayeredContainersHaveNoSpacing)
{
    const auto properties = InspectorProperties(Stack(StackDirection::Layers), nullptr, TemplateKind::Card);
    EXPECT_TRUE(Has(properties, "direction"));
    EXPECT_FALSE(Has(properties, "spacing"));
}

TEST(DesignerInspector, PanelsHaveNoStatesOrConditions)
{
    const auto parent = Stack(StackDirection::Vertical);
    const auto panel =
        InspectorProperties(TemplateDesigner::NewElement(ElementType::Text), &parent, TemplateKind::Panel);
    EXPECT_FALSE(Has(panel, "visible"));
    EXPECT_FALSE(Has(panel, "states.hover"));
    const auto card = InspectorProperties(TemplateDesigner::NewElement(ElementType::Text), &parent, TemplateKind::Card);
    for (const char* state : {"states.hover", "states.selected", "states.pressed", "states.focused"})
        EXPECT_TRUE(Has(card, state)) << state;
}

TEST(DesignerInspector, ButtonsAndPicturesShowWhatTheyNeed)
{
    const auto parent = Stack(StackDirection::Horizontal);
    const auto button =
        InspectorProperties(TemplateDesigner::NewElement(ElementType::Button), &parent, TemplateKind::Card);
    for (const char* key : {"command", "glyph", "tooltip", "size", "style.color"})
        EXPECT_TRUE(Has(button, key)) << key;
    // The tooltip is part of a button's content, so it isn't listed twice.
    const auto keys = Keys(button);
    EXPECT_EQ(std::count(keys.begin(), keys.end(), "tooltip"), 1);
    const auto image =
        InspectorProperties(TemplateDesigner::NewElement(ElementType::Image), &parent, TemplateKind::Card);
    EXPECT_TRUE(Has(image, "source"));
    EXPECT_TRUE(Has(image, "style.cornerRadius"));
}

// Every key the inspector offers is one the loader accepts, so nothing it writes is refused for
// being unknown.
TEST(DesignerInspector, EveryKeyIsInTheElementSchema)
{
    const Json properties = CardTemplateDefs()["element"]["properties"];
    const auto parent     = Stack(StackDirection::Layers);
    for (const auto type :
         {ElementType::Text, ElementType::Icon, ElementType::Thumbnail, ElementType::Badges, ElementType::Hint,
          ElementType::Shape, ElementType::Stack, ElementType::Button, ElementType::Image})
    {
        for (const auto& p : InspectorProperties(TemplateDesigner::NewElement(type), &parent, TemplateKind::Card))
        {
            const auto dot = p.key.find('.');
            const auto top = p.key.substr(0, dot);
            EXPECT_TRUE(properties.contains(top)) << p.key;
            if (p.editor == PropertyEditor::Choice)
            {
                ASSERT_TRUE(properties[top].contains("enum")) << p.key;
                for (const auto& choice : p.choices)
                    EXPECT_NE(std::find(properties[top]["enum"].begin(), properties[top]["enum"].end(), Json(choice)),
                              properties[top]["enum"].end())
                        << p.key << " " << choice;
            }
        }
    }
}

TEST(DesignerInspector, GroupsComeInOrderAndTheRareOnesStartClosed)
{
    const auto& groups = PropertyGroups();
    ASSERT_EQ(groups.size(), 6u);
    EXPECT_EQ(groups.front(), PropertyGroup::Content);
    EXPECT_TRUE(GroupStartsOpen(PropertyGroup::Layout));
    EXPECT_FALSE(GroupStartsOpen(PropertyGroup::States));
    EXPECT_FALSE(GroupStartsOpen(PropertyGroup::Advanced));
    // Within the list, properties follow the group order.
    const auto parent = Stack(StackDirection::Vertical);
    const auto list = InspectorProperties(TemplateDesigner::NewElement(ElementType::Text), &parent, TemplateKind::Card);
    for (std::size_t i = 1; i < list.size(); ++i)
        EXPECT_LE(static_cast<int>(list[i - 1].group), static_cast<int>(list[i].group)) << list[i].key;
}

// Overlapping elements: the card, a header row in it, and a title in the header.
namespace
{
    std::vector<CanvasItem> Nested()
    {
        return {{{}, {0, 0, 200, 100}}, {{0}, {0, 0, 200, 30}}, {{0, 1}, {40, 5, 120, 20}}, {{1}, {0, 40, 200, 60}}};
    }
}

TEST(DesignerInspector, ItemsAtListsTheInnermostFirst)
{
    const auto hits = ItemsAt(Nested(), 50, 10);
    ASSERT_EQ(hits.size(), 3u);
    EXPECT_EQ(hits[0], 2u); // the title
    EXPECT_EQ(hits[1], 1u); // the header
    EXPECT_EQ(hits[2], 0u); // the card
    EXPECT_TRUE(ItemsAt(Nested(), 500, 500).empty());
}

TEST(DesignerInspector, ClickingAgainReachesTheElementsUnderneath)
{
    const auto items = Nested();
    EXPECT_EQ(PickAt(items, 50, 10, {0}), 0u);    // header selected → the card
    EXPECT_EQ(PickAt(items, 50, 10, {}), 2u);     // card selected → wraps to the title
    EXPECT_EQ(PickAt(items, 50, 10, {0, 1}), 1u); // title selected → the header
    EXPECT_EQ(PickAt(items, 50, 10, {1, 5}), 2u); // something elsewhere selected → the innermost
    EXPECT_EQ(PickAt(items, 10, 60, {}), 3u);     // a spot with only the card and the preview
    EXPECT_FALSE(PickAt(items, 900, 900, {}).has_value());
}

TEST(DesignerInspector, SameDepthPicksTheOneDrawnOnTop)
{
    const std::vector<CanvasItem> items = {{{}, {0, 0, 100, 100}}, {{0}, {0, 0, 50, 50}}, {{1}, {0, 0, 50, 50}}};
    EXPECT_EQ(ItemsAt(items, 10, 10).front(), 2u);
}

TEST(DesignerInspector, FitZoomFitsAndClamps)
{
    EXPECT_NEAR(FitZoom(200, 100, 848, 448), 4.0, 1e-9);    // limited by both, clamped at 4
    EXPECT_NEAR(FitZoom(800, 100, 448, 1000), 0.5, 1e-9);   // (448 - 48) / 800
    EXPECT_NEAR(FitZoom(2000, 2000, 100, 100), 0.25, 1e-9); // at least the minimum
    EXPECT_NEAR(FitZoom(0, 0, 500, 500), 1.0, 1e-9);
}

TEST(TemplateDesignerSetElement, ReplacesTheElementAndIsOneUndoStep)
{
    TemplateDesigner designer(TemplateFromV1(Catalog().LoadLayout("grid")));
    const auto path = designer.Find("title");
    ASSERT_TRUE(path);
    Json element     = designer.Document()[Json::json_pointer(TemplateDesigner::Pointer(*path))];
    element["text"]  = "{appName}";
    element["lines"] = 2;
    ASSERT_FALSE(designer.SetElement(*path, element));
    EXPECT_EQ(designer.At(*path)->text, "{appName}");
    EXPECT_EQ(designer.At(*path)->lines, 2);
    ASSERT_TRUE(designer.Undo());
    EXPECT_EQ(designer.At(*path)->text, "{title}");
}

TEST(TemplateDesignerSetElement, RefusesWhatTheLoaderWouldRefuse)
{
    TemplateDesigner designer(TemplateFromV1(Catalog().LoadLayout("grid")));
    const auto path = designer.Find("title");
    ASSERT_TRUE(path);
    EXPECT_TRUE(designer.SetElement(*path, Json::array()));
    EXPECT_TRUE(designer.SetElement(*path, Json{{"text", "{title}"}})); // no type
    EXPECT_TRUE(designer.SetElement(*path, Json{{"type", "nothing"}}));
    EXPECT_FALSE(designer.CanUndo());
}

TEST(CardTemplateFormats, SizesAndEdgesRoundTrip)
{
    for (const Json& value : {Json("auto"), Json(24.0), Json("50%"), Json("fill"), Json("2*")})
    {
        const auto size = ParseElementSize(value);
        ASSERT_TRUE(size) << value.dump();
        EXPECT_EQ(ElementSizeToJson(*size), value);
    }
    EXPECT_FALSE(ParseElementSize(Json("big")));
    EXPECT_EQ(ElementEdgesToJson(*ParseElementEdges(Json(8.0))), Json(8.0));
    EXPECT_EQ(ElementEdgesToJson(*ParseElementEdges(Json::array({8, 4}))), Json::array({8.0, 4.0, 8.0, 4.0}));
    EXPECT_FALSE(ParseElementEdges(Json::array({1, 2, 3})));
}
