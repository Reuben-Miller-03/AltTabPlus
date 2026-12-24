#pragma once

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "AltTabPlus.Customization/CardContent.h"
#include "AltTabPlus.Customization/CardTemplate.h"
#include "AltTabPlus.Input/Commands.h"
#include "StateSnapshot.h"

namespace AltTabPlus::Engine
{
    enum class Badge
    {
        Pinned,
        Elevated,      // runs as administrator
        NotResponding, // hung
        Minimized,
        OtherDesktop, // on another virtual desktop (shown when windows from all desktops are listed)
        Tab,          // a tab of another app's window
        // What a search result is when it isn't a window.
        Command,
        App,
        Desktop,
        Closed,
        Topmost, // the window is always on top
        Marked,  // selected together with others
        Set,     // part of a window set: its windows come forward together
        Playing, // the app is playing sound
        Muted,   // the app is muted
    };

    // A Segoe Fluent Icons glyph and a description (for tooltips and screen readers).
    struct BadgeInfo
    {
        wchar_t glyph;
        const char* id;             // of the description, for Tr
        const wchar_t* description; // in English
    };
    BadgeInfo Describe(Badge badge) noexcept;
    std::wstring BadgeText(const BadgeInfo& info); // the description in the user's language

    // One element of a layout v2 card, placed and filled in: fields are
    // formatted, conditions evaluated and the card's state style applied, so the UI only draws.
    struct ElementView
    {
        Customization::ElementType type = Customization::ElementType::Shape;
        Customization::Rect rect; // card coordinates
        std::wstring text;        // Text: the formatted text
        std::string role = "title";
        bool isTitle     = false; // bound to exactly {title} / {appName}: search matches highlight it
        bool isAppName   = false;
        int lines        = 1;
        bool trimMiddle  = false;
        std::string color;      // theme token or "#RRGGBB" ("" = the role's default)
        std::string background; // "" = none
        double opacity = 1.0;
        std::optional<double> cornerRadius;
        std::string command;         // Button
        wchar_t glyph = 0;           // Button
        std::filesystem::path image; // Image: the picture file
        std::wstring tooltip;
        // The template's "hover" and "pressed" states, merged over this element's style; the UI
        // applies them under the pointer without rebuilding the card (style only, never geometry).
        std::optional<Customization::ElementStyle> hover;
        std::optional<Customization::ElementStyle> pressed;
    };

    // One card, ready to draw: content coordinates and text only, no logic left for the UI.
    struct CardView
    {
        int index = 0;
        Customization::Rect rect; // in content coordinates (the scrollable area)
        Customization::CardContent content;
        std::wstring title;
        std::wstring appName;
        std::wstring hint; // "1"…"9" for the number-key shortcuts, else empty
        std::vector<Badge> badges;
        bool selected = false;
        bool marked   = false; // selected together with others (it also has the badge)
        bool focused  = false; // selected, and the selection was last moved with the keyboard
        std::shared_ptr<const WindowModel::AppIcon> icon;
        wchar_t noIconGlyph = L'\uE737';          // drawn when there's no icon: a window, or a monitor for desktops
        std::optional<WindowModel::Color> accent; // the app's icon colour, when the theme tints cards
        std::vector<Search::Range> titleMatches;  // characters to highlight
        std::vector<Search::Range> appNameMatches;
        HWND window = nullptr;
        // Show a live DWM thumbnail in the preview area (the layout wants live previews and the
        // window isn't minimised: Windows doesn't draw minimised windows).
        bool livePreview = false;
        // The same, wherever the card is in a carousel: only the front card is shown live there.
        bool liveInFront = false;
        // The preview area may show the window's last saved picture (Thumbnails::WindowSnapshots)
        // under the live thumbnail, or instead of it when there's none (minimised, over the live
        // limit, quality "snapshot"). False for tabs and icon-only layouts: they keep the icon.
        bool lastFrame = false;
        // Layout v2: the card's elements in drawing order (parents first). Empty for v1 layouts,
        // which use `content`. `content` is filled from the elements too (preview, icon, …), so
        // thumbnails and insets work the same way for both.
        std::vector<ElementView> elements;
        Customization::ItemPose pose; // carousel layouts (OverlayView::carousel)
        std::wstring accessibleName;  // v2: the template's accessibleName, formatted
    };

    // A field of the v2 bindings catalogue (Customization::TemplateFields) for one entry, as text
    // ("" when empty). `ordinal` is the entry's 1-based place in the list; `now` is what
    // lastActivatedAgo counts from (the switcher's opening; the epoch means the current time).
    std::wstring FieldValue(const SwitcherEntry& entry, std::string_view field, int ordinal,
                            std::chrono::steady_clock::time_point now = {});
    // A field of the panel catalogue (Customization::PanelFields) for a snapshot.
    std::wstring PanelFieldValue(const StateSnapshot& snapshot, std::string_view field);

    // "just now", "5 min", "2 h", "3 d": how long ago, short enough for a card.
    std::wstring AgoText(std::chrono::steady_clock::duration ago);

    struct CheatSheetLine
    {
        std::wstring keys;    // "Ctrl+W"
        std::wstring command; // "Close window"
    };

    // What the overlay shows for one snapshot. Built on the UI thread
    // from the snapshot alone, so the UI never needs engine state.
    struct OverlayView
    {
        bool visible = false;
        Customization::Rect overlay; // absolute DIPs on the virtual screen
        double dpiScale = 1.0;       // physical pixels per DIP on the overlay's monitor
        Customization::Rect content; // relative to the overlay
        double contentWidth  = 0;
        double contentHeight = 0;
        bool scrolls         = false;

        std::optional<Customization::Rect> searchBar; // relative to the overlay
        std::wstring searchText;
        std::wstring searchPlaceholder;
        bool canvas   = false; // cards can be dragged and resized (the Canvas layout)
        bool carousel = false; // cards have a pose, and move with the selection
        // Carousels: every card's content is laid out at this size, the front card's, and then
        // scaled to its rectangle. So moving the selection only moves cards; none is drawn again.
        Customization::Rect front;
        Customization::CarouselPath path;
        bool textInput = false; // show a real text box with the keyboard focus
        bool noResults = false; // searching, and nothing matches

        std::vector<CardView> cards;
        int selected = -1;

        // The filmstrip's big preview of the selection, relative to the overlay.
        std::optional<Customization::Rect> featured;
        HWND featuredWindow         = nullptr;
        bool featuredLive           = false;
        bool featuredLastFrame      = false; // as CardView::lastFrame, for the selection
        std::size_t maxLivePreviews = 0;     // the layout's performance guard

        struct Header
        {
            std::wstring label;
            Customization::Rect rect; // content coordinates
        };
        std::vector<Header> headers; // section titles when the layout groups windows
        bool monitorOnly = false;
        // Filters, "This monitor only" and the sort order, as removable chips.
        std::vector<SearchChip> chips;

        // Layout v2 panel template: its own text and shapes (overlay coordinates, drawing order),
        // and where the status chip and "no results" message go (empty: the v1 places).
        std::vector<ElementView> panelElements;
        std::optional<Customization::Rect> status;
        std::optional<Customization::Rect> noResultsRect;

        std::wstring banner; // e.g. the "End process?" confirmation
        std::vector<CheatSheetLine> cheatSheet;
    };

    // A per-monitor layout (MonitorRule::Each) shows one overlay per panel of the geometry: this
    // is what panel `panel` shows (its entries, selection and geometry; only the main panel, 0,
    // has the search, chips, messages and cheat sheet). Without panels, panel 0 is the snapshot
    // itself and there are no others. Null: no such panel.
    std::shared_ptr<const StateSnapshot> PanelSnapshot(const std::shared_ptr<const StateSnapshot>& snapshot, int panel);

    // `commands` names the cheat sheet's commands; pass null to leave the sheet empty.
    // `keyboardLayout` labels punctuation keys in the cheat sheet as the user's keyboard does (null:
    // by name).
    // `early`: also while the switcher is opening but not due yet, so the overlay can get ready
    // during the show delay (nobody sees it until the snapshot says so).
    OverlayView BuildOverlayView(const StateSnapshot& snapshot, const Input::CommandRegistry* commands,
                                 HKL keyboardLayout = nullptr, bool early = false);

    // Which app a window belongs to: its AUMID, else its executable path, else its process.
    // Windows of one app share it ("close app", "switch within app", canvas positions).
    // With AppIdentity::Executable the exe path comes first, so browser profiles and installed
    // web apps (each with its own AUMID) count as their browser (setting windows.appIdentity).
    std::wstring AppKey(const WindowModel::WindowInfo& window);
    enum class AppIdentity
    {
        AppId,
        Executable,
    };
    // Process-wide; any thread.
    void SetAppIdentity(AppIdentity identity) noexcept;
    AppIdentity CurrentAppIdentity() noexcept;
    // The app name to show for an entry: a rule's display name, else the app's.
    std::wstring EntryAppName(const SwitcherEntry& entry);

    // "notepad.exe" → "notepad"; falls back to the window title for unreadable processes.
    std::wstring AppDisplayName(const WindowModel::WindowInfo& window);
}
