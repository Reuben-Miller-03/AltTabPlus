#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"

namespace AltTabPlus::Customization
{
    using Settings::Json;
    using Settings::ValidationIssue;

    enum class Arrangement
    {
        List,      // one column of rows (Search List)
        Row,       // one horizontal strip (Compact)
        Grid,      // centred rows of equal cards (Grid)
        Wrap,      // rows of cards whose width follows each window's shape
        Filmstrip, // big preview of the selection above a strip of small cards
        Spread,    // every preview as large as possible over the monitor (Preview Wall)
        Canvas,    // saved free-form positions (Canvas)
        Carousel,  // the selection large in front, the others beside or behind it (Carousel, Cover Flow, Stack)
    };

    enum class CarouselShape
    {
        Row,   // neighbours on both sides
        Stack, // the next ones behind the selection, up and to the right
    };

    enum class MonitorRule
    {
        Foreground,
        Cursor,
        Primary,
        Each, // a mini-overlay on every monitor with windows, each showing that monitor's windows
    };
    enum class Anchor
    {
        Center,
        Top,
        Bottom,
        Left,
        Right,
        Cursor
    };
    enum class Overflow
    {
        Scroll,
        Shrink
    };
    enum class GroupBy
    {
        None,
        App,
        Monitor,
        Desktop
    };
    enum class SearchMode
    {
        Hidden,
        OnType,
        Always
    };
    enum class SearchPosition
    {
        Top,
        Bottom
    };
    enum class PreviewQuality
    {
        Live,
        Snapshot,
        Icon
    };
    enum class CardElement
    {
        Icon,
        Title,
        AppName,
        Preview,
        Badges,
        CloseButton,
        HintKey
    };
    enum class IconPosition
    {
        Left,
        Top
    };

    // A size in DIPs, or a percentage of the monitor's work area ("80%").
    struct Length
    {
        double value = 0;
        bool percent = false;
        double Resolve(double available) const noexcept { return percent ? available * value / 100.0 : value; }
    };

    struct CardTemplate;   // CardTemplate.h: layout format v2
    struct BackgroundSpec; // Background.h
    struct Typography;     // Theme.h

    // The newest layout format this build reads; newer files are refused, not misdrawn.
    inline constexpr int kLayoutFormatVersion = 2;

    // A layout as written in a JSON file. All sizes are in DIPs.
    struct LayoutDefinition
    {
        std::string name;
        std::string displayName;
        std::string basedOn;
        Arrangement arrangement = Arrangement::Grid;

        struct Placement
        {
            MonitorRule monitor = MonitorRule::Foreground;
            Anchor anchor       = Anchor::Center;
            Length maxWidth{90, true};
            Length maxHeight{80, true};
            int maxColumns      = 8;
            int maxRows         = 4;  // rows shown before scrolling/shrinking (grid, list, wrap)
            double margin       = 16; // inside the overlay, around the content
            double screenMargin = 32; // minimum gap between the overlay and the work-area edge
            Overflow overflow   = Overflow::Scroll;
        } placement;

        struct Card
        {
            double width   = 220;
            double height  = 180;
            double spacing = 12;
            double padding = 8;
            std::vector<CardElement> elements{CardElement::Icon, CardElement::Title, CardElement::Preview,
                                              CardElement::Badges, CardElement::CloseButton};
            IconPosition iconPosition = IconPosition::Top;
            int titleLines            = 1;
            double previewAspect      = 16.0 / 9.0;
            double iconSize           = 0; // app icons in DIPs (0: the arrangement's own size)
            bool Has(CardElement element) const;
        } card;

        GroupBy groupBy            = GroupBy::None;
        double sectionHeaderHeight = 28;

        struct Search
        {
            SearchMode mode         = SearchMode::OnType;
            SearchPosition position = SearchPosition::Top;
            std::string placeholder = "Type to search";
            double height           = 40;
        } search;

        struct Behaviour
        {
            int showDelayMs = -1; // -1: use the app setting
            bool wrapAround = true;
            bool sticky     = false;
        } behaviour;

        struct Previews
        {
            PreviewQuality quality = PreviewQuality::Live;
            int maxLive            = 30; // beyond this, fall back to snapshots (performance guard)
        } previews;

        // Format v2: the card as an element tree (card.template). Null: the v1 `card.elements`.
        std::shared_ptr<const CardTemplate> cardTemplate;
        // Format v2: where the search box, cards, status chip and extra text go in the overlay
        // (panel.template). Null: the v1 arrangement (search bar above or below the cards).
        std::shared_ptr<const CardTemplate> panelTemplate;

        // The layout's own background layer (null: the theme's). `"kind": "none"` hides the theme's.
        std::shared_ptr<const BackgroundSpec> background;
        double filmstripFeaturedFraction = 0.68; // share of the height for the big preview
        double canvasSnap                = 16;   // grid that dragged canvas cards snap to (0 = off)

        struct Carousel
        {
            CarouselShape shape = CarouselShape::Row;
            int sideCards       = 3;    // on each side (row) or behind the selection (stack)
            double sideScale    = 0.78; // each card's size, of the one before it
            double tilt         = 0;    // degrees the cards beside or behind the selection turn away
            double overlap      = 0;    // share of a card covered by the one in front of it
        } carousel;
    };

    // `components` (name → element JSON) are what `{"use": "name"}` in a v2 template refers to.
    LayoutDefinition ParseLayout(const Json& json, std::vector<ValidationIssue>* issues = nullptr,
                                 const std::map<std::string, Json>* components = nullptr);
    Json LayoutToJson(const LayoutDefinition& layout);
    // JSON Schema of layout files, generated from ParseLayout.
    Json LayoutJsonSchema();

    // ---- Geometry -----------------------------------------------------------------------------

    struct Rect
    {
        double x = 0, y = 0, width = 0, height = 0;
        double Right() const noexcept { return x + width; }
        double Bottom() const noexcept { return y + height; }
        double CenterX() const noexcept { return x + width / 2; }
        double CenterY() const noexcept { return y + height / 2; }
        bool Intersects(const Rect& other, double epsilon = 0.01) const noexcept;
        bool Contains(const Rect& other, double epsilon = 0.01) const noexcept;
        bool operator==(const Rect&) const = default;
    };

    struct GeometryItem
    {
        double aspect = 16.0 / 9.0;         // the window's width / height
        int group     = 0;                  // section, when grouping (items must be sorted by group)
        std::optional<Rect> canvasPosition; // saved spot, as fractions (0..1) of the content area
    };

    struct GeometryInput
    {
        Rect workArea;         // the monitor's work area, in DIPs
        double dpiScale = 1.0; // physical pixels per DIP (for ToPhysical)
        std::vector<GeometryItem> items;
        int selected   = -1;                    // filmstrip shows it large
        double cursorX = 0, cursorY = 0;        // for Anchor::Cursor, in DIPs
        bool searchVisible           = false;   // SearchMode::OnType shows the bar only once typing starts
        const Typography* typography = nullptr; // text sizes for panel templates (null: defaults)
    };

    enum class NavDirection
    {
        Left,
        Right,
        Up,
        Down
    };

    struct SectionHeader
    {
        int group = 0;
        Rect rect; // in content coordinates
    };

    // Carousel layouts: how a card stands, besides its place and size (its item rectangle).
    struct ItemPose
    {
        int offset   = 0;     // places from the selection: negative before it, positive after it
        double scale = 1.0;   // of the selected card's size, already in the rectangle
        double tilt  = 0;     // degrees about the vertical axis; positive turns the right edge away
        bool covered = false; // part of it is behind another card
        bool hidden  = false; // too far from the selection to show
        bool operator==(const ItemPose&) const = default;
    };

    // Carousel layouts: where a card is while the cards glide, for any distance from the selection
    // and not just whole ones. Each card is drawn once, at the front card's size, and only moved,
    // scaled and turned from then on. Whole distances give the resting places (LayoutGeometry::items).
    struct CarouselPath
    {
        struct Pose
        {
            Rect rect; // content coordinates
            double tilt                        = 0;
            double opacity                     = 1;
            int z                              = 0; // higher is in front
            bool operator==(const Pose&) const = default;
        };
        std::vector<Rect> spots; // for 0, 1, 2 ... places after the selection, one more than shows
        double tilt = 0;
        double pass = 0; // how much further out two cards swing as they change places at the front
        bool stack  = false;
        bool ring   = false; // the last card is followed by the first
        int count   = 0;
        // How many times each card is drawn. A ring needs a card for every place that shows and
        // one to come next at each end, so that none has to leave one end and turn up at the other.
        int copies = 1;

        bool Empty() const noexcept { return spots.empty(); }
        // What's drawn: piece i shows card i % count, at At(i - position).
        int Pieces() const noexcept { return count * copies; }
        // The same place, by the way round that shows (or is nearest to showing).
        double Nearest(double offset) const noexcept;
        // `offset`: places after the selection (negative: before it). `z` differs for any two
        // cards that overlap, and changes only halfway between places.
        Pose At(double offset) const;
        // 1 for the card in front, 0 a place away: how strongly it's drawn as the selected one.
        double InFront(double offset) const noexcept;
        static constexpr int kFrontZ = 1000; // a resting front card's z
        // How far the cards glide when the selection moves: the short way round a ring.
        int Step(int from, int to) const noexcept;
    };

    struct LayoutGeometry;

    // One overlay of a layout shown on every monitor (MonitorRule::Each).
    struct LayoutPanel
    {
        std::shared_ptr<const LayoutGeometry> geometry; // on that monitor; its items follow `entries`
        std::vector<int> entries;                       // indices into the whole list, in order
        int monitor = 0;                                // the caller's id for the monitor
    };

    // Where everything goes. The overlay is in absolute DIPs; the
    // search bar and featured preview are relative to the overlay; items and headers are in
    // content coordinates (the scrollable area, whose top-left is at `content`'s top-left).
    struct LayoutGeometry
    {
        Rect overlay;
        Rect content;            // viewport for items, relative to the overlay
        std::vector<Rect> items; // one per input item, content coordinates
        // Carousel layouts: one per item (else empty). Cards nearer the selection are in front.
        std::vector<ItemPose> poses;
        CarouselPath path; // and how they get there
        std::vector<SectionHeader> headers;
        std::optional<Rect> searchBar; // relative to the overlay
        std::optional<Rect> featured;  // filmstrip's big preview, relative to the overlay
        // Panel templates: where the status chip and the "no results" message go, relative to
        // the overlay (empty: the v1 places).
        std::optional<Rect> status;
        std::optional<Rect> noResults;
        double contentWidth  = 0; // full scrollable extent
        double contentHeight = 0;
        bool scrolls         = false;
        double scale         = 1.0; // card scale applied by Overflow::Shrink
        int columns          = 0;
        int rows             = 0;
        double cardSpacing   = 0;
        int stackDepth       = 0;   // a carousel's stack: cards shown (0: not a stack)
        double dpiScale      = 1.0; // from the input, for ToPhysical

        // MonitorRule::Each: one panel per monitor, the first the main one (it has the search bar
        // and messages; this geometry is a copy of it, with `items` for every entry and empty
        // rectangles for those on other panels). Empty for every other layout.
        std::vector<LayoutPanel> panels;
        // The panel an entry is on and its index there, or {-1, -1} (no panels: {0, index}).
        std::pair<int, int> PanelOf(int index) const;

        // The nearest item in a direction (by card centres), or -1 if there is none. With panels,
        // In a carousel: the card before or after it.
        // At a panel's edge it goes on to the nearest card of the next panel that way.
        int Neighbour(int index, NavDirection direction) const;
        // Items in one visible page (for PageUp/PageDown).
        int PageSize() const;
    };

    // A theme's shape.spacingScale applied to a layout: the gaps between cards, the margin inside
    // the overlay and the space around the overlay (clamped to the theme's 0.5–2 range).
    void ApplySpacingScale(LayoutDefinition& layout, double scale) noexcept;
    // The appearance.previewScale setting: cards (and the previews in them) at this size
    // (clamped to 0.5–2). The geometry still shrinks cards to fit the screen.
    void ApplyCardScale(LayoutDefinition& layout, double scale) noexcept;

    LayoutGeometry ComputeLayout(const LayoutDefinition& layout, const GeometryInput& input);

    // MonitorRule::Each: lays each monitor's entries out on that monitor. `panels[0]` is the main
    // one (the switcher's monitor) and is kept even when empty; only it has a search bar. `total`
    // is the number of entries.
    struct MonitorPanelInput
    {
        GeometryInput input;      // that monitor; `items` and `selected` are the panel's own
        std::vector<int> entries; // which entries, in order (one per item)
        int monitor = 0;
    };
    LayoutGeometry ComputePanels(const LayoutDefinition& layout, const std::vector<MonitorPanelInput>& panels,
                                 std::size_t total);

    // DIPs to physical pixels (for DWM thumbnail rectangles), rounded outward.
    Rect ToPhysical(const Rect& rect, double dpiScale);
}
