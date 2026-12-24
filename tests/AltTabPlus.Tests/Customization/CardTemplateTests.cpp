#include <gtest/gtest.h>

#include <chrono>
#include <map>
#include <string>

#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Customization/BuiltIns.h"
#include "AltTabPlus.Customization/CardContent.h"
#include "AltTabPlus.Customization/CardTemplate.h"
#include "AltTabPlus.Customization/Catalog.h"

using namespace AltTabPlus::Customization;
using AltTabPlus::Settings::Json;

namespace
{
    const PlacedElement* Find(const std::vector<PlacedElement>& placed, std::string_view id)
    {
        for (const auto& p : placed)
        {
            if (p.element->id == id)
                return &p;
        }
        return nullptr;
    }

    // v1 and its v2 template put every part in the same place (within a rounding pixel).
    void ExpectSameCard(const LayoutDefinition& layout, double width, double height, double scale)
    {
        const Typography typography;
        const auto v1     = ComputeCardContent(layout, typography, width, height, scale);
        const auto card   = TemplateFromV1(layout, typography);
        const auto placed = SolveTemplate(card, typography, width, height, scale);
        const std::vector<std::pair<std::string_view, const std::optional<Rect>*>> parts = {
            {"icon", &v1.icon},     {"title", &v1.title},       {"appName", &v1.appName}, {"preview", &v1.preview},
            {"badges", &v1.badges}, {"close", &v1.closeButton}, {"hint", &v1.hintKey}};
        for (const auto& [id, expected] : parts)
        {
            const auto* got = Find(placed, id);
            SCOPED_TRACE(layout.name + " " + std::string(id) + " at " + std::to_string(width) + "x" +
                         std::to_string(height) + " scale " + std::to_string(scale));
            ASSERT_EQ(got != nullptr, expected->has_value());
            if (!got)
                continue;
            EXPECT_NEAR(got->rect.x, (*expected)->x, 0.51);
            EXPECT_NEAR(got->rect.y, (*expected)->y, 0.51);
            EXPECT_NEAR(got->rect.width, (*expected)->width, 0.51);
            EXPECT_NEAR(got->rect.height, (*expected)->height, 0.51);
        }
    }
}

// Every built-in layout re-expressed as a v2 template draws the
// same card as its v1 form.
TEST(CardTemplate, EveryBuiltInLayoutHasAnIdenticalTemplate)
{
    const Catalog catalog;
    for (const auto& name : catalog.Names(CatalogKind::Layout))
    {
        const auto layout = catalog.LoadLayout(name);
        for (const double scale : {1.0, 0.75})
            ExpectSameCard(layout, layout.card.width * scale, layout.card.height * scale, scale);
        ExpectSameCard(layout, layout.card.width * 1.4, layout.card.height * 1.2, 1.0); // a wider card
    }
}

TEST(CardTemplate, StacksShareWhatsLeftAndCentre)
{
    const auto json = Json::parse(R"({"root": {"type": "stack", "padding": 10, "spacing": 4, "children": [
        {"id": "a", "type": "icon", "size": 20},
        {"id": "b", "type": "text", "text": "{title}", "width": "2*"},
        {"id": "c", "type": "text", "text": "{appName}", "width": "fill", "role": "appName"},
        {"id": "d", "type": "shape", "width": 30, "height": "50%", "align": "end"}]}})");
    std::vector<ValidationIssue> issues;
    const auto card = ParseCardTemplate(json, "", &issues);
    ASSERT_TRUE(issues.empty()) << issues.front().message;
    const auto placed = SolveTemplate(card, {}, 200, 60);
    const auto* a     = Find(placed, "a");
    const auto* b     = Find(placed, "b");
    const auto* c     = Find(placed, "c");
    const auto* d     = Find(placed, "d");
    ASSERT_TRUE(a && b && c && d);
    EXPECT_EQ(a->rect, (Rect{10, 20, 20, 20})) << "centred across the row";
    // 180 inside the padding, minus 20 + 30 fixed and 3 gaps of 4 = 118 to share 2:1.
    EXPECT_NEAR(b->rect.width, 118.0 * 2 / 3, 0.01);
    EXPECT_NEAR(c->rect.width, 118.0 / 3, 0.01);
    EXPECT_NEAR(b->rect.x, 34, 0.01);
    EXPECT_EQ(d->rect.width, 30);
    EXPECT_EQ(d->rect.height, 20) << "50% of the 40 inside";
    EXPECT_EQ(d->rect.Bottom(), 50) << "aligned to the end";
}

TEST(CardTemplate, LayersAnchorAndHiddenElementsTakeNoRoom)
{
    const auto json = Json::parse(R"({"root": {"type": "stack", "direction": "vertical", "spacing": 8, "children": [
        {"id": "pinned", "type": "text", "text": "Pinned", "visible": {"field": "pinned", "is": "true"}},
        {"id": "preview", "type": "thumbnail", "height": "fill", "align": "stretch", "children": [
            {"id": "corner", "type": "hint", "anchor": "bottomRight", "margin": 4, "size": 16}]}]}})");
    const auto card = ParseCardTemplate(json, "", nullptr);
    const auto notPinned = [](const ElementCondition& c)
    { return EvaluateCondition(c, [](std::string_view) { return std::wstring(L"false"); }); };
    const auto placed = SolveTemplate(card, {}, 100, 80, 1.0, notPinned);
    EXPECT_FALSE(Find(placed, "pinned"));
    const auto* preview = Find(placed, "preview");
    ASSERT_TRUE(preview);
    EXPECT_EQ(preview->rect, (Rect{0, 0, 100, 80})) << "no gap for the hidden text";
    const auto* corner = Find(placed, "corner");
    ASSERT_TRUE(corner);
    EXPECT_EQ(corner->rect, (Rect{80, 60, 16, 16}));
    EXPECT_EQ(corner->depth, 2);
}

TEST(CardTemplate, FieldsFormatWithFallback)
{
    const auto value = [](std::string_view field) -> std::wstring
    {
        if (field == "appName")
            return L"Word";
        return {};
    };
    EXPECT_EQ(FormatFields("{appName} — {desktop.name}", "", value), L"Word — ");
    EXPECT_EQ(FormatFields("{desktop.name}", "No desktop", value), L"No desktop");
    EXPECT_EQ(FormatFields("Plain", "x", value), L"Plain");
    EXPECT_EQ(FieldsIn("{a} and {b.c}"), (std::vector<std::string>{"a", "b.c"}));
}

TEST(CardTemplate, ConditionsCombine)
{
    const auto json = Json::parse(R"({"all": [{"field": "state", "is": "minimized"},
                                             {"not": {"field": "hung", "is": "true"}},
                                             {"any": [{"field": "ordinal", "less": 3}, {"field": "pinned", "notEmpty": true}]}]})");
    const auto card = ParseCardTemplate(Json{{"root", {{"type", "shape"}, {"visible", json}}}}, "", nullptr);
    ASSERT_TRUE(card.root.visible);
    std::map<std::string, std::wstring> fields = {{"state", L"minimized"}, {"hung", L"false"}, {"ordinal", L"2"}};
    const auto value = [&](std::string_view f) { return fields.count(std::string(f)) ? fields[std::string(f)] : L""; };
    EXPECT_TRUE(EvaluateCondition(*card.root.visible, value));
    fields["ordinal"] = L"5";
    EXPECT_FALSE(EvaluateCondition(*card.root.visible, value));
    fields["pinned"] = L"true";
    EXPECT_TRUE(EvaluateCondition(*card.root.visible, value));
}

TEST(CardTemplate, ComponentsAreInlinedAndCyclesRefused)
{
    std::map<std::string, Json> components = {
        {"badge-row", Json::parse(R"({"type": "badges", "anchor": "bottomLeft", "size": 14})")},
        {"loop", Json::parse(R"({"type": "stack", "children": [{"use": "loop"}]})")}};
    std::vector<ValidationIssue> issues;
    const auto card = ParseCardTemplate(
        Json::parse(R"({"root": {"type": "stack", "children": [{"use": "badge-row", "margin": 6}]}})"), "", &issues,
        &components);
    EXPECT_TRUE(issues.empty());
    ASSERT_EQ(card.root.children.size(), 1u);
    EXPECT_EQ(card.root.children[0].type, ElementType::Badges);
    EXPECT_EQ(card.root.children[0].size, 14) << "from the component";
    EXPECT_EQ(card.root.children[0].margin, (Edges{6, 6, 6, 6})) << "the use site's own keys win";
    EXPECT_EQ(card.root.children[0].use, "badge-row");

    issues.clear();
    ParseCardTemplate(Json::parse(R"({"root": {"use": "loop"}})"), "", &issues, &components);
    ASSERT_FALSE(issues.empty());
    EXPECT_NE(issues.front().message.find("uses itself"), std::string::npos);
}

TEST(CardTemplate, CapsAndBadInputAreReported)
{
    Json children = Json::array();
    for (int i = 0; i < kMaxTemplateElements + 1; ++i)
        children.push_back({{"type", "shape"}});
    std::vector<ValidationIssue> issues;
    ParseCardTemplate(Json{{"root", {{"type", "stack"}, {"children", children}}}}, "", &issues);
    EXPECT_FALSE(issues.empty()) << "too many elements";

    issues.clear();
    ParseCardTemplate(Json::parse(R"({"root": {"type": "text", "width": "wide", "text": "{nope}"}})"), "", &issues);
    ASSERT_EQ(issues.size(), 2u);
    EXPECT_EQ(issues[0].path, "/root/width");
    EXPECT_EQ(issues[1].severity, ValidationIssue::Severity::Warning) << "an unknown field stays empty";
}

TEST(CardTemplate, RoundTripsThroughJson)
{
    const Catalog catalog;
    for (const auto& name : catalog.Names(CatalogKind::Layout))
    {
        const auto card = TemplateFromV1(catalog.LoadLayout(name));
        std::vector<ValidationIssue> issues;
        const auto again = ParseCardTemplate(CardTemplateToJson(card), "", &issues);
        EXPECT_TRUE(issues.empty()) << name;
        EXPECT_EQ(again, card) << name;
    }
}

TEST(CardTemplate, LayoutsCarryTheirTemplateAndRefuseNewerFormats)
{
    auto json                = LayoutToJson(Catalog().LoadLayout("grid"));
    json["version"]          = 2;
    json["card"]["template"] = CardTemplateToJson(TemplateFromV1(Catalog().LoadLayout("grid")));
    std::vector<ValidationIssue> issues;
    const auto layout = ParseLayout(json, &issues);
    EXPECT_TRUE(issues.empty()) << (issues.empty() ? "" : issues.front().message);
    ASSERT_TRUE(layout.cardTemplate);
    EXPECT_EQ(LayoutToJson(layout)["version"], 2);
    EXPECT_TRUE(LayoutToJson(layout)["card"].contains("template"));

    json["version"] = 3;
    issues.clear();
    const auto refused = ParseLayout(json, &issues);
    ASSERT_FALSE(issues.empty());
    EXPECT_NE(issues.front().message.find("needs a newer version"), std::string::npos);
    EXPECT_FALSE(refused.cardTemplate);
}

// Budget: 500 cards with a 20-element template in < 2 ms (Release).
TEST(CardTemplate, FiveHundredCardsOfTwentyElementsAreFast)
{
    Json children = Json::array();
    for (int i = 0; i < 19; ++i)
        children.push_back({{"type", i % 2 ? "text" : "icon"}, {"text", "{title}"}});
    const auto card   = ParseCardTemplate(Json{{"root", {{"type", "stack"}, {"children", children}}}}, "", nullptr);
    const auto start  = std::chrono::steady_clock::now();
    std::size_t total = 0;
    for (int i = 0; i < 500; ++i)
        total += SolveTemplate(card, {}, 220, 180).size();
    const auto took = std::chrono::steady_clock::now() - start;
    EXPECT_EQ(total, 500u * 20);
#ifdef NDEBUG
    EXPECT_LT(took, std::chrono::milliseconds(2));
#else
    (void)took;
#endif
}

// The version 2 example on the docs site's layout format page loads without a single issue and
// draws every element.
TEST(CardTemplate, AuthoringGuideExampleLoads)
{
    const auto guide = AltTabPlus::Settings::ReadTextFile(
        std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path() / L"website" / L"docs" /
        L"reference" / L"file-formats" / L"layouts.mdx");
    ASSERT_TRUE(guide.has_value());
    const auto heading = guide->find("## Card templates");
    ASSERT_NE(heading, std::string::npos);
    const auto fence = guide->find("```json", heading);
    ASSERT_NE(fence, std::string::npos);
    const auto start  = guide->find('\n', fence) + 1;
    const auto end    = guide->find("```", start);
    const auto parsed = AltTabPlus::Settings::ParseJson(guide->substr(start, end - start));
    ASSERT_TRUE(parsed) << parsed.error;
    std::vector<ValidationIssue> issues;
    const auto layout = ParseLayout(*parsed.value, &issues);
    for (const auto& issue : issues)
        ADD_FAILURE() << issue.path << ": " << issue.message;
    ASSERT_TRUE(layout.cardTemplate);
    const auto placed = SolveTemplate(*layout.cardTemplate, {}, 240, 200);
    EXPECT_GE(placed.size(), 10u);
}

TEST(CardTemplate, ColoursMustBeTokensOrHex)
{
    std::vector<ValidationIssue> issues;
    const auto card = ParseCardTemplate(Json::parse(R"({"root": {"type": "shape", "style": {
        "color": "textSecondary", "background": "accent" },
        "states": { "selected": { "background": "#12345" } } }})"),
                                        "", &issues);
    ASSERT_EQ(issues.size(), 2u);
    EXPECT_NE(issues[0].message.find("\"accent\" isn't a colour token"), std::string::npos);
    EXPECT_EQ(card.root.style.color, "textSecondary");
    EXPECT_EQ(card.root.style.background, "") << "an unknown colour falls back to the default";
    EXPECT_EQ(card.root.states.at("selected").background, "");
}

TEST(CardTemplate, TypedColoursAreCheckedForContrast)
{
    const Catalog catalog;
    const auto dark = ResolveTheme(catalog.LoadTheme(std::string(kDefaultTheme)), true, SystemColors{});
    std::vector<ValidationIssue> issues;
    const auto card = ParseCardTemplate(Json::parse(R"({"root": {"type": "stack", "direction": "vertical",
        "children": [
            { "id": "dim", "type": "text", "text": "{title}", "style": { "color": "#202020" } },
            { "id": "fine", "type": "text", "text": "{title}", "style": { "color": "#FFFFFF" } },
            { "id": "token", "type": "text", "text": "{appName}", "style": { "color": "textSecondary" } },
            { "id": "box", "type": "stack", "style": { "background": "#F0F0F0" },
              "children": [ { "id": "onBox", "type": "text", "text": "{title}" } ] }
        ]}})"),
                                        "/card/template", &issues);
    ASSERT_TRUE(issues.empty());
    const auto warnings = CheckTemplateContrast(card, dark, "/card/template");
    std::vector<std::string> paths;
    for (const auto& w : warnings)
    {
        EXPECT_EQ(w.severity, ValidationIssue::Severity::Warning);
        paths.push_back(w.path);
    }
    // Dark text on a dark card, and the default (light) text on a typed light box; normal and
    // selected each.
    EXPECT_EQ(paths, (std::vector<std::string>{
                         "/card/template/root/children/0/style", "/card/template/root/children/3/children/0/style",
                         "/card/template/root/children/0/style", "/card/template/root/children/3/children/0/style"}));
    EXPECT_NE(warnings[0].message.find("\"dim\" has a contrast of"), std::string::npos);
    EXPECT_NE(warnings[2].message.find("when selected"), std::string::npos);

    // Built-in templates use tokens only, so they never warn.
    for (const auto& file : BuiltInLayouts())
    {
        const auto layout = catalog.LoadLayout(std::string(file.name));
        EXPECT_TRUE(CheckTemplateContrast(TemplateFromV1(layout), dark, "").empty()) << file.name;
    }
}

// ---- Panel templates ---------------------------------------------------------------------------

namespace
{
    GeometryInput PanelInput(int count, bool search)
    {
        GeometryInput input;
        input.workArea      = {0, 0, 1920, 1040};
        input.searchVisible = search;
        for (int i = 0; i < count; ++i)
            input.items.push_back({});
        return input;
    }

    void ExpectSameRect(const std::optional<Rect>& a, const std::optional<Rect>& b, const std::string& what)
    {
        ASSERT_EQ(a.has_value(), b.has_value()) << what;
        if (!a)
            return;
        EXPECT_NEAR(a->x, b->x, 0.01) << what;
        EXPECT_NEAR(a->y, b->y, 0.01) << what;
        EXPECT_NEAR(a->width, b->width, 0.01) << what;
        EXPECT_NEAR(a->height, b->height, 0.01) << what;
    }
}

// Every built-in's panel re-expressed as a template puts the
// overlay, cards and search bar in the same places.
TEST(PanelTemplate, EveryBuiltInLayoutHasAnIdenticalPanel)
{
    const Catalog catalog;
    for (const auto& file : BuiltInLayouts())
    {
        const auto v1    = catalog.LoadLayout(file.name);
        auto v2          = v1;
        v2.panelTemplate = std::make_shared<const CardTemplate>(PanelFromV1(v1));
        for (const bool search : {false, true})
        {
            for (const int count : {0, 1, 7, 60})
            {
                const auto a = ComputeLayout(v1, PanelInput(count, search));
                const auto b = ComputeLayout(v2, PanelInput(count, search));
                const std::string what =
                    std::string(file.name) + " search=" + std::to_string(search) + " count=" + std::to_string(count);
                ExpectSameRect(a.overlay, b.overlay, what + " overlay");
                ExpectSameRect(a.content, b.content, what + " content");
                ExpectSameRect(a.searchBar, b.searchBar, what + " search");
                ASSERT_EQ(a.items.size(), b.items.size());
                for (std::size_t i = 0; i < a.items.size(); ++i)
                    ExpectSameRect(a.items[i], b.items[i], what + " item");
                ExpectSameRect(a.featured, b.featured, what + " featured");
                EXPECT_TRUE(b.status.has_value());
            }
        }
    }
}

TEST(PanelTemplate, PanelsAddTextAndMoveTheSearchBox)
{
    std::vector<ValidationIssue> issues;
    const auto panel = ParseCardTemplate(Json::parse(R"({"root": {"type": "stack", "direction": "vertical",
        "padding": 12, "spacing": 8, "children": [
            { "id": "header", "type": "text", "text": "{count} of {total} windows", "role": "appName" },
            { "id": "content", "type": "content", "align": "stretch" },
            { "id": "line", "type": "shape", "height": 1, "style": { "background": "cardBorder" } },
            { "id": "search", "type": "search" },
            { "id": "none", "type": "noResults", "align": "stretch" }
        ]}})"),
                                         "/panel/template", &issues, nullptr, TemplateKind::Panel);
    ASSERT_TRUE(issues.empty()) << issues[0].message;
    auto layout          = Catalog().LoadLayout("grid");
    layout.panelTemplate = std::make_shared<const CardTemplate>(panel);
    const auto g         = ComputeLayout(layout, PanelInput(4, true));
    const auto v1        = ComputeLayout(Catalog().LoadLayout("grid"), PanelInput(4, true));
    ASSERT_TRUE(g.searchBar && g.noResults);
    EXPECT_FALSE(g.status) << "no status slot: the chip keeps its v1 place";
    const Typography typography;
    const double header = LineHeight(typography.appName);
    EXPECT_NEAR(g.content.y, 12 + header + 8, 0.01) << "the header sits above the cards";
    EXPECT_NEAR(g.content.width, v1.content.width, 0.01) << "the cards are laid out the same";
    EXPECT_GT(g.searchBar->y, g.content.Bottom()) << "search moved below the cards";
    EXPECT_NEAR(g.searchBar->width, g.overlay.width - 24, 0.01);
    EXPECT_GT(g.noResults->y, g.searchBar->Bottom());
    EXPECT_NEAR(g.overlay.height, g.noResults->Bottom() + 12, 0.01) << "the overlay grows to fit the panel";

    // Without search, the search slot takes no room.
    const auto quiet = ComputeLayout(layout, PanelInput(4, false));
    EXPECT_FALSE(quiet.searchBar);
    EXPECT_LT(quiet.overlay.height, g.overlay.height);

    // Round trip through the layout file.
    Json json       = LayoutToJson(layout);
    json["version"] = 2;
    std::vector<ValidationIssue> reread;
    const auto again = ParseLayout(json, &reread);
    ASSERT_TRUE(again.panelTemplate);
    EXPECT_EQ(*again.panelTemplate, panel);
}

TEST(PanelTemplate, BadPanelsAreRefused)
{
    const auto parse = [](const char* text)
    {
        std::vector<ValidationIssue> issues;
        auto json   = Json::parse(text);
        auto layout = ParseLayout(Json{{"version", 2}, {"panel", {{"template", json}}}}, &issues);
        std::string messages;
        for (const auto& issue : issues)
            messages += issue.message + "\n";
        return std::pair{layout.panelTemplate != nullptr, messages};
    };
    auto [ok, messages] = parse(R"({"root": {"type": "stack", "children": [{"type": "text", "text": "hi"}]}})");
    EXPECT_FALSE(ok) << "no content: the v1 arrangement is kept";
    EXPECT_NE(messages.find("needs a \"content\" element"), std::string::npos) << messages;

    std::tie(ok, messages) =
        parse(R"({"root": {"type": "stack", "children": [{"type": "content"}, {"type": "icon"}]}})");
    EXPECT_FALSE(ok);
    EXPECT_NE(messages.find("\"icon\" only works in card templates"), std::string::npos) << messages;

    std::tie(ok, messages) =
        parse(R"({"root": {"type": "stack", "children": [{"type": "content"}, {"type": "content"}]}})");
    EXPECT_FALSE(ok);
    EXPECT_NE(messages.find("one \"content\""), std::string::npos) << messages;

    std::tie(ok, messages) = parse(R"({"root": {"type": "stack", "children": [{"type": "content"},
        {"type": "text", "text": "{title}", "visible": {"field": "title", "notEmpty": true}}]}})");
    EXPECT_TRUE(ok) << "a condition is only a warning";
    EXPECT_NE(messages.find("\"{title}\" isn't a field"), std::string::npos) << messages;
    EXPECT_NE(messages.find("condition is ignored"), std::string::npos) << messages;

    std::vector<ValidationIssue> issues;
    ParseCardTemplate(Json::parse(R"({"root": {"type": "search"}})"), "", &issues);
    ASSERT_FALSE(issues.empty());
    EXPECT_NE(issues[0].message.find("only works in panel templates"), std::string::npos);
}

TEST(CardTemplate, PicturesAreSquaresOrFillTheirBox)
{
    const auto json = Json::parse(R"({"root": {"type": "stack", "children": [
        {"id": "logo", "type": "image", "source": "assets/logo.png", "size": 24},
        {"id": "banner", "type": "image", "source": "assets/banner.png", "width": "fill"}]}})");
    std::vector<ValidationIssue> issues;
    const auto card = ParseCardTemplate(json, "", &issues);
    ASSERT_TRUE(issues.empty()) << issues.front().message;
    const auto placed  = SolveTemplate(card, {}, 200, 40);
    const auto* logo   = Find(placed, "logo");
    const auto* banner = Find(placed, "banner");
    ASSERT_TRUE(logo && banner);
    EXPECT_EQ(logo->rect.width, 24);
    EXPECT_EQ(logo->rect.height, 24);
    EXPECT_EQ(banner->rect.width, 176);
    EXPECT_EQ(CardTemplateToJson(card)["root"]["children"][0]["source"], "assets/logo.png");

    // Panels can have pictures too; one without a file is reported.
    issues.clear();
    ParseCardTemplate(Json::parse(R"({"root": {"type": "stack", "children": [
        {"type": "content"}, {"type": "image"}]}})"),
                      "", &issues, nullptr, TemplateKind::Panel);
    ASSERT_EQ(issues.size(), 1u);
    EXPECT_NE(issues[0].message.find("source"), std::string::npos);
}
