#include <gtest/gtest.h>

#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Engine/Appearance.h"
#include "AltTabPlus.Engine/OverlayModel.h"
#include "AltTabPlus.Engine/SampleData.h"

using namespace AltTabPlus::Engine;
using namespace AltTabPlus::Customization;
using namespace AltTabPlus::Input;

namespace
{
    StateSnapshot VisibleSnapshot(int windows, const char* layoutName = "grid")
    {
        StateSnapshot snapshot;
        snapshot.state = SwitcherState::Visible;
        for (int i = 0; i < windows; ++i)
        {
            SwitcherEntry entry;
            entry.window.hwnd        = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(16 * (i + 1)));
            entry.window.title       = L"Window " + std::to_wstring(i + 1);
            entry.window.processName = L"app.exe";
            snapshot.entries.push_back(entry);
        }
        snapshot.selected = 1;
        auto layout       = std::make_shared<const LayoutDefinition>(Catalog().LoadLayout(layoutName));
        snapshot.layout   = layout;
        snapshot.geometry = std::make_shared<const LayoutGeometry>(ComputeLayout(
            *layout, MakeGeometryInput(snapshot.entries, 1, RECT{0, 0, 2880, 1560}, 144, POINT{}, false)));
        return snapshot;
    }
}

TEST(OverlayModel, HiddenWhenTheSwitcherIsntVisible)
{
    StateSnapshot snapshot = VisibleSnapshot(3);
    snapshot.state         = SwitcherState::Opening;
    EXPECT_FALSE(BuildOverlayView(snapshot, nullptr).visible);
    snapshot.state    = SwitcherState::Visible;
    snapshot.geometry = nullptr;
    EXPECT_FALSE(BuildOverlayView(snapshot, nullptr).visible);
}

TEST(OverlayModel, OneCardPerEntryWithTextHintsAndSelection)
{
    const auto view = BuildOverlayView(VisibleSnapshot(12), nullptr);
    ASSERT_TRUE(view.visible);
    EXPECT_DOUBLE_EQ(view.dpiScale, 1.5);
    ASSERT_EQ(view.cards.size(), 12u);
    EXPECT_EQ(view.cards[0].title, L"Window 1");
    EXPECT_EQ(view.cards[0].appName, L"app");
    EXPECT_EQ(view.cards[0].hint, L"1");
    EXPECT_EQ(view.cards[8].hint, L"9");
    EXPECT_EQ(view.cards[9].hint, L"") << "only 1-9 have number keys";
    EXPECT_FALSE(view.cards[0].selected);
    EXPECT_TRUE(view.cards[1].selected);
    EXPECT_TRUE(view.cards[0].content.title.has_value());
    EXPECT_GT(view.cards[0].rect.width, 0);
}

TEST(OverlayModel, BadgesFollowTheWindowsState)
{
    StateSnapshot snapshot              = VisibleSnapshot(2);
    snapshot.entries[0].pinned          = true;
    snapshot.entries[0].window.hung     = true;
    snapshot.entries[1].window.state    = AltTabPlus::WindowModel::WindowState::Minimized;
    snapshot.entries[1].window.elevated = true;
    const auto view                     = BuildOverlayView(snapshot, nullptr);
    EXPECT_EQ(view.cards[0].badges, (std::vector<Badge>{Badge::Pinned, Badge::NotResponding}));
    EXPECT_EQ(view.cards[1].badges, (std::vector<Badge>{Badge::Elevated, Badge::Minimized}));
    EXPECT_NE(Describe(Badge::Pinned).glyph, L' ');
}

TEST(OverlayModel, AppAccentOnlyWhenTheThemeTintsCards)
{
    StateSnapshot snapshot   = VisibleSnapshot(1);
    auto icon                = std::make_shared<AltTabPlus::WindowModel::AppIcon>();
    icon->dominantColor      = AltTabPlus::WindowModel::Color{200, 30, 30};
    snapshot.entries[0].icon = icon;

    ThemeDocument document;
    document.perAppAccent = true;
    snapshot.theme        = std::make_shared<const ResolvedTheme>(ResolveTheme(document, true, {}));
    EXPECT_TRUE(BuildOverlayView(snapshot, nullptr).cards[0].accent.has_value());

    document.perAppAccent = false;
    snapshot.theme        = std::make_shared<const ResolvedTheme>(ResolveTheme(document, true, {}));
    EXPECT_FALSE(BuildOverlayView(snapshot, nullptr).cards[0].accent.has_value());
}

TEST(OverlayModel, ConfirmationBannerAndCheatSheet)
{
    CommandRegistry registry;
    RegisterBuiltInCommands(registry);
    StateSnapshot snapshot             = VisibleSnapshot(2);
    snapshot.confirmTerminateProcessId = 42;
    snapshot.confirmTerminateName      = L"app.exe";
    snapshot.showCheatSheet            = true;
    snapshot.keymap = std::make_shared<const CompiledKeymap>(CompiledKeymap::Compile(DefaultWindowsKeymap(), registry));

    const auto view = BuildOverlayView(snapshot, &registry);
    EXPECT_NE(view.banner.find(L"app.exe"), std::wstring::npos);
    ASSERT_FALSE(view.cheatSheet.empty());
    bool foundClose = false;
    for (const auto& line : view.cheatSheet)
    {
        foundClose |= line.keys == L"Ctrl+W";
    }
    EXPECT_TRUE(foundClose);
}

TEST(OverlayModel, SearchBarComesFromTheLayout)
{
    const auto view = BuildOverlayView(VisibleSnapshot(3, "search-list"), nullptr);
    ASSERT_TRUE(view.searchBar.has_value());
    EXPECT_EQ(view.searchPlaceholder, L"Search windows");
    EXPECT_FALSE(BuildOverlayView(VisibleSnapshot(3, "compact"), nullptr).searchBar.has_value());
}

TEST(OverlayModel, NoResultsKeepsRoomForTheMessage)
{
    StateSnapshot snapshot = VisibleSnapshot(0);
    snapshot.search        = L"zzz";
    snapshot.selected      = -1;
    snapshot.geometry      = std::make_shared<const LayoutGeometry>(
        ComputeLayout(*snapshot.layout, MakeGeometryInput({}, -1, RECT{0, 0, 1920, 1040}, 96, POINT{}, true)));
    const auto view = BuildOverlayView(snapshot, nullptr);
    ASSERT_TRUE(view.visible);
    EXPECT_TRUE(view.noResults);
    EXPECT_TRUE(view.cards.empty());
    EXPECT_GE(view.content.height, 64);
    EXPECT_GE(view.content.width, 360);
    EXPECT_GE(view.overlay.height, view.content.y + view.content.height);
    EXPECT_GE(view.overlay.width, view.content.x + view.content.width);
    EXPECT_NEAR(view.overlay.CenterX(), snapshot.geometry->overlay.CenterX(), 1.0) << "grows around its centre";
}

TEST(OverlayModel, MatchesAreCarriedToTheCards)
{
    StateSnapshot snapshot             = VisibleSnapshot(1);
    snapshot.search                    = L"win";
    snapshot.entries[0].titleMatches   = {{0, 3}};
    snapshot.entries[0].appNameMatches = {{1, 1}};
    const auto view                    = BuildOverlayView(snapshot, nullptr);
    EXPECT_FALSE(view.noResults);
    EXPECT_EQ(view.cards[0].titleMatches, (std::vector<AltTabPlus::Search::Range>{{0, 3}}));
    EXPECT_EQ(view.cards[0].appNameMatches, (std::vector<AltTabPlus::Search::Range>{{1, 1}}));
}

TEST(OverlayModel, LivePreviewsFollowTheLayoutAndSkipMinimisedWindows)
{
    StateSnapshot snapshot           = VisibleSnapshot(3, "grid");
    snapshot.entries[2].window.state = AltTabPlus::WindowModel::WindowState::Minimized;
    snapshot.geometry                = std::make_shared<const LayoutGeometry>(ComputeLayout(
        *snapshot.layout, MakeGeometryInput(snapshot.entries, 1, RECT{0, 0, 1920, 1040}, 96, POINT{}, false)));
    const auto grid                  = BuildOverlayView(snapshot, nullptr);
    EXPECT_TRUE(grid.cards[0].livePreview);
    EXPECT_FALSE(grid.cards[2].livePreview) << "minimised";
    EXPECT_TRUE(grid.cards[2].lastFrame) << "a minimised window may show its last picture";
    EXPECT_TRUE(grid.cards[0].lastFrame) << "under the live thumbnail";
    EXPECT_EQ(grid.cards[0].window, snapshot.entries[0].window.hwnd);
    EXPECT_EQ(grid.maxLivePreviews, 30u);
    EXPECT_FALSE(grid.featured);

    const auto list = BuildOverlayView(VisibleSnapshot(3, "search-list"), nullptr);
    EXPECT_FALSE(list.cards[0].livePreview) << "icon-only layout";
    EXPECT_FALSE(list.cards[0].lastFrame) << "icon-only layout";

    // quality "snapshot": saved pictures only, never a live thumbnail.
    auto pictures           = VisibleSnapshot(3, "grid");
    auto layout             = *pictures.layout;
    layout.previews.quality = AltTabPlus::Customization::PreviewQuality::Snapshot;
    pictures.layout         = std::make_shared<const AltTabPlus::Customization::LayoutDefinition>(layout);
    const auto still        = BuildOverlayView(pictures, nullptr);
    EXPECT_FALSE(still.cards[0].livePreview);
    EXPECT_TRUE(still.cards[0].lastFrame);
}

TEST(OverlayModel, FilmstripFeaturesTheSelection)
{
    const auto view = BuildOverlayView(VisibleSnapshot(4, "filmstrip"), nullptr);
    ASSERT_TRUE(view.featured.has_value());
    EXPECT_GT(view.featured->height, view.cards[0].rect.height);
    EXPECT_EQ(view.featuredWindow, view.cards[1].window) << "the selection";
    EXPECT_TRUE(view.featuredLive);
    EXPECT_TRUE(view.featuredLastFrame);
}

TEST(OverlayModel, HintsAppearEvenWhenTheLayoutHasNoHintKey)
{
    StateSnapshot snapshot        = VisibleSnapshot(2, "grid"); // grid cards have no hint key element
    snapshot.entries[0].hintLabel = L"a";
    EXPECT_FALSE(BuildOverlayView(snapshot, nullptr).cards[0].content.hintKey) << "not without hints";
    snapshot.hintsShown = true;
    const auto view     = BuildOverlayView(snapshot, nullptr);
    EXPECT_TRUE(view.cards[0].content.hintKey);
    EXPECT_EQ(view.cards[0].hint, L"a");
}

TEST(OverlayModel, SectionHeadersAndOtherDesktopBadge)
{
    StateSnapshot snapshot                    = VisibleSnapshot(3);
    auto grouped                              = std::make_shared<LayoutDefinition>(*snapshot.layout);
    grouped->groupBy                          = GroupBy::Monitor;
    snapshot.layout                           = grouped;
    snapshot.entries[0].group                 = 0;
    snapshot.entries[0].groupLabel            = L"Monitor 1";
    snapshot.entries[1].group                 = 1;
    snapshot.entries[1].groupLabel            = L"Monitor 2";
    snapshot.entries[2].group                 = 1;
    snapshot.entries[2].groupLabel            = L"Monitor 2";
    snapshot.entries[2].window.onOtherDesktop = true;
    snapshot.geometry                         = std::make_shared<const LayoutGeometry>(ComputeLayout(
        *snapshot.layout, MakeGeometryInput(snapshot.entries, 1, RECT{0, 0, 1920, 1040}, 96, POINT{}, false)));
    const auto view                           = BuildOverlayView(snapshot, nullptr);
    ASSERT_EQ(view.headers.size(), 2u);
    EXPECT_EQ(view.headers[0].label, L"Monitor 1");
    EXPECT_EQ(view.headers[1].label, L"Monitor 2");
    EXPECT_LT(view.headers[1].rect.y, view.cards[1].rect.y) << "a header sits above its section";
    EXPECT_EQ(view.cards[2].badges, (std::vector<Badge>{Badge::OtherDesktop}));
}

TEST(OverlayModel, TabCardsNameTheirWindowAndKeepTheIcon)
{
    StateSnapshot snapshot = VisibleSnapshot(2, "preview-wall");
    auto& tab              = snapshot.entries[1];
    tab.kind               = EntryKind::Tab;
    tab.tabId              = L"42.1";
    tab.windowTitle        = L"Window 1";
    tab.window.title       = L"Inbox";
    tab.window.hwnd        = snapshot.entries[0].window.hwnd;
    const auto view        = BuildOverlayView(snapshot, nullptr);
    ASSERT_EQ(view.cards.size(), 2u);
    EXPECT_EQ(view.cards[1].title, L"Inbox");
    EXPECT_EQ(view.cards[1].appName, L"Window 1") << "which window the tab is in";
    EXPECT_EQ(view.cards[1].badges, (std::vector<Badge>{Badge::Tab}));
    EXPECT_FALSE(view.cards[1].livePreview) << "the window would show its current tab, not this one";
    EXPECT_FALSE(view.cards[1].lastFrame) << "nor its picture";
    EXPECT_EQ(view.cards[0].appName, L"app");
}

TEST(OverlayModel, GroupedWindowsShowTheirTabCount)
{
    StateSnapshot snapshot       = VisibleSnapshot(2);
    snapshot.entries[0].tabCount = 5;
    snapshot.entries[1].tabCount = 1;
    const auto view              = BuildOverlayView(snapshot, nullptr);
    EXPECT_EQ(view.cards[0].appName, L"app · 5 tabs");
    EXPECT_EQ(view.cards[1].appName, L"app") << "one tab is just the window";
}

namespace
{
    // The snapshot with its layout's card replaced by a v2 element template.
    StateSnapshot WithTemplate(StateSnapshot snapshot, const CardTemplate& card)
    {
        auto layout         = *snapshot.layout;
        layout.cardTemplate = std::make_shared<const CardTemplate>(card);
        snapshot.layout     = std::make_shared<const LayoutDefinition>(layout);
        return snapshot;
    }
}

// A built-in layout re-expressed as a v2 template gives the overlay the same
// parts in the same places, so thumbnails, insets and hit-testing don't change.
TEST(OverlayModel, V2TemplatesOfBuiltInLayoutsGiveTheSameParts)
{
    const Catalog catalog;
    for (const auto& name : catalog.Names(CatalogKind::Layout))
    {
        SCOPED_TRACE(name);
        const auto v1Snapshot = VisibleSnapshot(4, name.c_str());
        const auto v1         = BuildOverlayView(v1Snapshot, nullptr);
        const auto v2         = BuildOverlayView(WithTemplate(v1Snapshot, TemplateFromV1(*v1Snapshot.layout)), nullptr);
        ASSERT_EQ(v1.cards.size(), v2.cards.size());
        for (std::size_t i = 0; i < v1.cards.size(); ++i)
        {
            const auto& a = v1.cards[i].content;
            const auto& b = v2.cards[i].content;
            for (const auto& [x, y] : {std::pair{&a.icon, &b.icon}, std::pair{&a.title, &b.title},
                                       std::pair{&a.appName, &b.appName}, std::pair{&a.preview, &b.preview},
                                       std::pair{&a.badges, &b.badges}, std::pair{&a.closeButton, &b.closeButton}})
            {
                ASSERT_EQ(x->has_value(), y->has_value());
                if (*x)
                {
                    EXPECT_NEAR((*x)->x, (*y)->x, 0.51);
                    EXPECT_NEAR((*x)->y, (*y)->y, 0.51);
                    EXPECT_NEAR((*x)->width, (*y)->width, 0.51);
                    EXPECT_NEAR((*x)->height, (*y)->height, 0.51);
                }
            }
            EXPECT_EQ(v1.cards[i].livePreview, v2.cards[i].livePreview);
            EXPECT_FALSE(v2.cards[i].elements.empty());
            EXPECT_TRUE(v1.cards[i].elements.empty()) << "v1 cards draw from content";
        }
    }
}

namespace
{
    // What the overlay is told to draw, at the precision it draws it (it snaps to whole DIPs).
    void ExpectSameRect(const Rect& a, const Rect& b, const char* what)
    {
        EXPECT_NEAR(a.x, b.x, 0.51) << what;
        EXPECT_NEAR(a.y, b.y, 0.51) << what;
        EXPECT_NEAR(a.width, b.width, 0.51) << what;
        EXPECT_NEAR(a.height, b.height, 0.51) << what;
    }

    void ExpectSameRect(const std::optional<Rect>& a, const std::optional<Rect>& b, const char* what)
    {
        ASSERT_EQ(a.has_value(), b.has_value()) << what;
        if (a)
            ExpectSameRect(*a, *b, what);
    }

    SystemColors HighContrastBlack()
    {
        SystemColors system;
        system.highContrast       = true;
        system.highContrastColors = {
            {"window", {0, 0, 0, 255}},         {"windowText", {255, 255, 255, 255}},
            {"highlight", {26, 235, 255, 255}}, {"highlightText", {0, 0, 0, 255}},
            {"buttonFace", {0, 0, 0, 255}},     {"buttonText", {255, 255, 255, 255}},
            {"grayText", {63, 242, 63, 255}},   {"hotlight", {255, 255, 0, 255}},
        };
        return system;
    }

    StateSnapshot SampleSnapshot(const LayoutDefinition& layout, std::shared_ptr<const ResolvedTheme> theme,
                                 SampleSet set, int dpi)
    {
        StateSnapshot snapshot;
        snapshot.state    = SwitcherState::Visible;
        snapshot.entries  = SampleEntries(set);
        snapshot.selected = snapshot.entries.size() > 1 ? 1 : 0;
        snapshot.openedAt = SampleNow();
        snapshot.theme    = theme;
        snapshot.layout   = std::make_shared<const LayoutDefinition>(layout);
        auto input        = MakeGeometryInput(snapshot.entries, snapshot.selected,
                                              RECT{0, 0, 1920 * dpi / 96, 1040 * dpi / 96}, dpi, POINT{}, false);
        input.typography  = &theme->typography;
        snapshot.geometry = std::make_shared<const LayoutGeometry>(ComputeLayout(layout, input));
        return snapshot;
    }
}

// Every built-in layout re-expressed as v2 (card and panel
// templates) gives the overlay the same picture as v1 with every built-in theme in light, dark and
// high contrast, at 100, 150 and 200 %. The overlay draws only what this view holds (positions,
// text, which parts exist), so equal views draw equal pixels; colours come from the same theme
// tokens in both (checked by OverlayModel.V2...Colours below and by hand with --snapshot).
TEST(OverlayModel, BuiltInV2TemplatesMatchV1InEveryThemeModeAndScale)
{
    const Catalog catalog;
    int compared = 0;
    for (const auto& layoutName : catalog.Names(CatalogKind::Layout))
    {
        const auto v1Layout = catalog.LoadLayout(layoutName);
        for (const auto& themeName : catalog.Names(CatalogKind::Theme))
        {
            const auto document = catalog.LoadTheme(themeName);
            for (int mode = 0; mode < 3; ++mode)
            {
                const auto theme =
                    std::make_shared<const ResolvedTheme>(mode == 2 ? ResolveTheme(document, true, HighContrastBlack())
                                                                    : ResolveTheme(document, mode == 1, {}));
                auto v2Layout = v1Layout;
                v2Layout.cardTemplate =
                    std::make_shared<const CardTemplate>(TemplateFromV1(v1Layout, theme->typography));
                v2Layout.panelTemplate = std::make_shared<const CardTemplate>(PanelFromV1(v1Layout));
                for (const int dpi : {96, 144, 192})
                {
                    for (const auto set : {SampleSet::Typical, SampleSet::LongTitles, SampleSet::States})
                    {
                        SCOPED_TRACE(layoutName + " / " + themeName + " / mode " + std::to_string(mode) + " / " +
                                     std::to_string(dpi) + " dpi / set " + std::to_string(static_cast<int>(set)));
                        const auto a = BuildOverlayView(SampleSnapshot(v1Layout, theme, set, dpi), nullptr);
                        const auto b = BuildOverlayView(SampleSnapshot(v2Layout, theme, set, dpi), nullptr);
                        ASSERT_TRUE(a.visible && b.visible);
                        EXPECT_DOUBLE_EQ(a.dpiScale, b.dpiScale);
                        ExpectSameRect(a.overlay, b.overlay, "overlay");
                        ExpectSameRect(a.content, b.content, "content");
                        ExpectSameRect(a.searchBar, b.searchBar, "search bar");
                        ExpectSameRect(a.featured, b.featured, "featured");
                        ASSERT_EQ(a.cards.size(), b.cards.size());
                        for (std::size_t i = 0; i < a.cards.size(); ++i)
                        {
                            const auto& x = a.cards[i];
                            const auto& y = b.cards[i];
                            ExpectSameRect(x.rect, y.rect, "card");
                            ExpectSameRect(x.content.icon, y.content.icon, "icon");
                            ExpectSameRect(x.content.title, y.content.title, "title");
                            ExpectSameRect(x.content.appName, y.content.appName, "app name");
                            ExpectSameRect(x.content.preview, y.content.preview, "preview");
                            ExpectSameRect(x.content.badges, y.content.badges, "badges");
                            ExpectSameRect(x.content.closeButton, y.content.closeButton, "close button");
                            ExpectSameRect(x.content.hintKey, y.content.hintKey, "hint key");
                            EXPECT_EQ(x.livePreview, y.livePreview);
                            EXPECT_EQ(x.selected, y.selected);
                            // The same words: v1 draws title/appName, v2 the elements bound to them.
                            for (const auto& element : y.elements)
                            {
                                if (element.isTitle)
                                    EXPECT_EQ(element.text, x.title);
                                if (element.isAppName)
                                    EXPECT_EQ(element.text, x.appName);
                            }
                        }
                        ++compared;
                        if (::testing::Test::HasFatalFailure())
                            return;
                    }
                }
            }
        }
    }
    EXPECT_GT(compared, 100);
}

TEST(OverlayModel, V2ElementsAreFilledConditionedAndStyledForTheSelection)
{
    const auto card                          = ParseCardTemplate(Json::parse(R"({
            "accessibleName": "{title} on desktop {desktop.number}",
            "root": { "type": "stack", "direction": "vertical", "children": [
                { "id": "t", "type": "text", "text": "{title}" },
                { "id": "d", "type": "text", "text": "{desktop.name}", "fallback": "No desktop",
                  "tooltip": "Window {ordinal}" },
                { "id": "m", "type": "text", "text": "Minimised",
                  "visible": { "field": "state", "is": "minimized" } },
                { "id": "s", "type": "shape", "height": 2, "style": { "background": "cardBorder" },
                  "states": { "selected": { "background": "selectedOutline", "opacity": 0.5 },
                              "hover": { "background": "cardHover" }, "pressed": { "opacity": 0.8 } } }
            ] }
        })"),
                                                                 "", nullptr);
    auto snapshot                            = VisibleSnapshot(2);
    snapshot.entries[0].window.desktopNumber = 2;
    snapshot.entries[1].window.state         = AltTabPlus::WindowModel::WindowState::Minimized;
    const auto view                          = BuildOverlayView(WithTemplate(snapshot, card), nullptr);
    ASSERT_EQ(view.cards.size(), 2u);

    const auto& first = view.cards[0];
    ASSERT_EQ(first.elements.size(), 3u) << "the condition hides 'Minimised' on a normal window";
    EXPECT_EQ(first.elements[0].text, L"Window 1");
    EXPECT_TRUE(first.elements[0].isTitle);
    EXPECT_EQ(first.elements[1].text, L"No desktop");
    EXPECT_EQ(first.elements[1].tooltip, L"Window 1");
    EXPECT_EQ(first.elements[2].background, "cardBorder");
    EXPECT_DOUBLE_EQ(first.elements[2].opacity, 1.0);
    EXPECT_EQ(first.accessibleName, L"Window 1 on desktop 2");
    EXPECT_TRUE(first.content.title.has_value()) << "search highlights and insets still find the title";

    const auto& second = view.cards[1]; // selected and minimised
    ASSERT_EQ(second.elements.size(), 4u);
    EXPECT_EQ(second.elements[2].text, L"Minimised");
    EXPECT_EQ(second.elements[3].background, "selectedOutline");
    EXPECT_DOUBLE_EQ(second.elements[3].opacity, 0.5);
    // Hover and pressed are merged over the element's style for its state, for the UI to apply.
    EXPECT_FALSE(first.elements[0].hover.has_value());
    ASSERT_TRUE(first.elements[2].hover && first.elements[2].pressed);
    EXPECT_EQ(first.elements[2].hover->background, "cardHover");
    EXPECT_EQ(first.elements[2].pressed->background, "cardBorder");
    EXPECT_DOUBLE_EQ(*first.elements[2].pressed->opacity, 0.8);
    ASSERT_TRUE(second.elements[3].pressed);
    EXPECT_EQ(second.elements[3].pressed->background, "selectedOutline") << "pressed on top of selected";
    EXPECT_EQ(second.accessibleName, L"Window 2 on desktop ");
    EXPECT_GT(second.elements[1].rect.y, second.elements[0].rect.y) << "a vertical stack";
}

TEST(OverlayModel, V2FocusedStateIsForAKeyboardSelectionOnly)
{
    const auto card = ParseCardTemplate(Json::parse(R"({
            "root": { "type": "shape", "style": { "background": "cardBorder" },
                      "states": { "selected": { "background": "cardSelected" },
                                  "focused": { "background": "selectedOutline", "opacity": 0.9 } } }
        })"),
                                        "", nullptr);
    auto snapshot   = VisibleSnapshot(2);
    ASSERT_EQ(snapshot.selected, 1);
    auto view = BuildOverlayView(WithTemplate(snapshot, card), nullptr);
    ASSERT_EQ(view.cards.size(), 2u);
    EXPECT_FALSE(view.cards[0].focused);
    EXPECT_EQ(view.cards[0].elements[0].background, "cardBorder");
    EXPECT_TRUE(view.cards[1].focused);
    EXPECT_EQ(view.cards[1].elements[0].background, "selectedOutline") << "focused goes over selected";
    EXPECT_DOUBLE_EQ(view.cards[1].elements[0].opacity, 0.9);

    snapshot.pointerSelection = true; // the mouse picked it
    view                      = BuildOverlayView(WithTemplate(snapshot, card), nullptr);
    EXPECT_FALSE(view.cards[1].focused);
    EXPECT_EQ(view.cards[1].elements[0].background, "cardSelected");
}

TEST(OverlayModel, FieldValuesCoverTheCatalogue)
{
    SwitcherEntry entry;
    entry.window.title       = L"Doc";
    entry.window.processName = L"edit.exe";
    entry.window.processId   = 42;
    entry.window.elevated    = true;
    entry.pinned             = true;
    EXPECT_EQ(FieldValue(entry, "title", 3), L"Doc");
    EXPECT_EQ(FieldValue(entry, "pid", 3), L"42");
    EXPECT_EQ(FieldValue(entry, "elevated", 3), L"true");
    EXPECT_EQ(FieldValue(entry, "hung", 3), L"false");
    EXPECT_EQ(FieldValue(entry, "pinned", 3), L"true");
    EXPECT_EQ(FieldValue(entry, "ordinal", 3), L"3");
    EXPECT_EQ(FieldValue(entry, "state", 3), L"normal");
    EXPECT_EQ(FieldValue(entry, "tab.title", 3), L"") << "not a tab";
    EXPECT_EQ(FieldValue(entry, "no.such.field", 3), L"");
    for (const auto field : TemplateFields())
        (void)FieldValue(entry, field, 1); // every catalogued field is answered without asserting
}

TEST(OverlayModel, MonitorNameAndLastActivatedAgo)
{
    using namespace std::chrono_literals;
    SwitcherEntry entry;
    entry.window.monitorName = L"DELL U2720Q";
    EXPECT_EQ(FieldValue(entry, "monitor.name", 1), L"DELL U2720Q");
    EXPECT_EQ(FieldValue(entry, "lastActivatedAgo", 1), L"") << "never activated while tracked";

    const auto now           = std::chrono::steady_clock::now();
    entry.window.activatedAt = now - 20s;
    EXPECT_EQ(FieldValue(entry, "lastActivatedAgo", 1, now), L"just now");
    entry.window.activatedAt = now - 7min;
    EXPECT_EQ(FieldValue(entry, "lastActivatedAgo", 1, now), L"7 min");
    entry.window.activatedAt = now - 125min;
    EXPECT_EQ(FieldValue(entry, "lastActivatedAgo", 1, now), L"2 h");
    EXPECT_EQ(AgoText(50h), L"2 d");
    EXPECT_EQ(AgoText(-5s), L"just now");
}

TEST(OverlayModel, PanelTemplateTextAndSlots)
{
    std::vector<ValidationIssue> issues;
    const auto panel = ParseCardTemplate(Json::parse(R"({"root": {"type": "stack", "direction": "vertical",
        "padding": 12, "children": [
            { "type": "text", "text": "{count} of {total} · {selection.title}" },
            { "type": "content" },
            { "type": "status", "align": "end" },
            { "type": "noResults" }
        ]}})"),
                                         "", &issues, nullptr, TemplateKind::Panel);
    ASSERT_TRUE(issues.empty());
    auto snapshot         = VisibleSnapshot(3);
    snapshot.totalEntries = 9;
    auto layout           = *snapshot.layout;
    layout.panelTemplate  = std::make_shared<const CardTemplate>(panel);
    snapshot.layout       = std::make_shared<const LayoutDefinition>(layout);
    snapshot.geometry     = std::make_shared<const LayoutGeometry>(
        ComputeLayout(layout, MakeGeometryInput(snapshot.entries, 1, RECT{0, 0, 2880, 1560}, 144, POINT{}, false)));
    const auto view = BuildOverlayView(snapshot, nullptr);
    ASSERT_EQ(view.panelElements.size(), 1u) << "slots are the overlay's own controls, not elements";
    EXPECT_EQ(view.panelElements[0].text, L"3 of 9 · Window 2");
    ASSERT_TRUE(view.status && view.noResultsRect);
    EXPECT_GT(view.content.y, view.panelElements[0].rect.Bottom() - 0.01);
    EXPECT_GT(view.status->y, view.content.Bottom() - 0.01);
    EXPECT_EQ(PanelFieldValue(snapshot, "layout.name"), L"Grid");
    EXPECT_EQ(PanelFieldValue(snapshot, "query"), L"");
}

TEST(OverlayModel, PanelSnapshotsSplitTheListByMonitor)
{
    StateSnapshot whole = VisibleSnapshot(5);
    whole.search        = L"win";
    whole.selected      = 3;
    // Entries 0, 2, 4 on the main monitor; 1 and 3 on the other.
    auto layout               = std::make_shared<LayoutDefinition>(*whole.layout);
    layout->placement.monitor = MonitorRule::Each;
    whole.layout              = layout;
    const auto items          = MakeGeometryInput(whole.entries, -1, RECT{0, 0, 1920, 1040}, 96, POINT{}, true);
    MonitorPanelInput main;
    main.input = items;
    main.input.items.resize(3);
    main.entries = {0, 2, 4};
    MonitorPanelInput other;
    other.input = MakeGeometryInput({}, -1, RECT{1920, 0, 3840, 1040}, 96, POINT{}, false);
    other.input.items.resize(2);
    other.input.selected = 1;
    other.entries        = {1, 3};
    whole.geometry       = std::make_shared<const LayoutGeometry>(ComputePanels(*layout, {main, other}, 5));
    const auto snapshot  = std::make_shared<const StateSnapshot>(whole);

    const auto first = PanelSnapshot(snapshot, 0);
    ASSERT_TRUE(first);
    EXPECT_EQ(first->entries.size(), 3u);
    EXPECT_EQ(first->selected, -1) << "the selection is on the other monitor";
    EXPECT_EQ(first->EntryIndex(1), 2);
    EXPECT_EQ(first->search, L"win");
    const auto second = PanelSnapshot(snapshot, 1);
    ASSERT_TRUE(second);
    EXPECT_EQ(second->entries.size(), 2u);
    EXPECT_EQ(second->selected, 1);
    EXPECT_EQ(second->entries[1].window.title, L"Window 4");
    EXPECT_EQ(second->EntryIndex(1), 3);
    EXPECT_TRUE(second->search.empty()) << "only the main panel shows the search";
    EXPECT_FALSE(PanelSnapshot(snapshot, 2));

    // Cards are numbered as in the whole list (the number keys pick from it).
    const auto view = BuildOverlayView(*second, nullptr);
    ASSERT_EQ(view.cards.size(), 2u);
    EXPECT_EQ(view.cards[1].hint, L"4");
    EXPECT_TRUE(view.selected == 1);
    EXPECT_FALSE(view.searchBar.has_value());
    EXPECT_GE(view.overlay.x, 1920);

    // No panels: panel 0 is the snapshot itself.
    const auto plain = std::make_shared<const StateSnapshot>(VisibleSnapshot(3));
    EXPECT_EQ(PanelSnapshot(plain, 0), plain);
    EXPECT_FALSE(PanelSnapshot(plain, 1));
}

TEST(OverlayModel, AnEmptyMainPanelIsntNoResults)
{
    StateSnapshot whole = VisibleSnapshot(2);
    whole.search        = L"win";
    auto layout         = std::make_shared<LayoutDefinition>(*whole.layout);
    layout->search.mode = SearchMode::Always;
    whole.layout        = layout;
    MonitorPanelInput main;
    main.input = MakeGeometryInput({}, -1, RECT{0, 0, 1920, 1040}, 96, POINT{}, true);
    MonitorPanelInput other;
    other.input      = MakeGeometryInput(whole.entries, 0, RECT{1920, 0, 3840, 1040}, 96, POINT{}, false);
    other.entries    = {0, 1};
    whole.geometry   = std::make_shared<const LayoutGeometry>(ComputePanels(*layout, {main, other}, 2));
    const auto first = PanelSnapshot(std::make_shared<const StateSnapshot>(whole), 0);
    ASSERT_TRUE(first);
    EXPECT_TRUE(first->entries.empty());
    EXPECT_FALSE(BuildOverlayView(*first, nullptr).noResults) << "the matches are on the other monitor";
    whole.entries.clear();
    whole.geometry = std::make_shared<const LayoutGeometry>(ComputePanels(*layout, {main}, 0));
    EXPECT_TRUE(BuildOverlayView(*PanelSnapshot(std::make_shared<const StateSnapshot>(whole), 0), nullptr).noResults);
}

TEST(OverlayModel, CanBeBuiltDuringTheShowDelay)
{
    StateSnapshot snapshot = VisibleSnapshot(3);
    snapshot.state         = SwitcherState::Opening;
    EXPECT_TRUE(BuildOverlayView(snapshot, nullptr, nullptr, true).visible);
    snapshot.state = SwitcherState::Idle;
    EXPECT_FALSE(BuildOverlayView(snapshot, nullptr, nullptr, true).visible);
}

TEST(OverlayModel, CarouselCardsAreDrawnOnceAtTheFrontCardsSize)
{
    for (const char* layout : {"carousel", "cover-flow", "stack"})
    {
        StateSnapshot snapshot           = VisibleSnapshot(5, layout);
        snapshot.entries[4].window.state = AltTabPlus::WindowModel::WindowState::Minimized;
        const auto view                  = BuildOverlayView(snapshot, nullptr);
        ASSERT_TRUE(view.carousel) << layout;
        EXPECT_FALSE(view.path.Empty()) << layout;
        EXPECT_DOUBLE_EQ(view.front.width, view.cards[1].rect.width) << layout;
        // The same content on every card, whatever size it's shown at now.
        ASSERT_TRUE(view.cards[0].content.preview && view.cards[1].content.preview) << layout;
        EXPECT_DOUBLE_EQ(view.cards[0].content.preview->width, view.cards[1].content.preview->width) << layout;
        // Any card can come to the front and be live there, but not a minimised window's.
        EXPECT_TRUE(view.cards[0].liveInFront) << layout;
        EXPECT_FALSE(view.cards[4].liveInFront) << layout;
    }
}
