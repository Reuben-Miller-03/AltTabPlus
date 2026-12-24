#pragma once

#include <deque>
#include <functional>
#include <string>
#include <vector>

#include "OverlayWindow.g.h"

#include <winrt/Windows.UI.Composition.h>

#include <atomic>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "AltTabPlus.Engine/EngineCore.h"
#include "BackgroundLayer.h"
#include "CardEffects.h"
#include "Loc.h"
#include "AltTabPlus.Engine/OverlayModel.h"
#include "AltTabPlus.Thumbnails/PeekWindow.h"
#include "AltTabPlus.Thumbnails/Thumbnails.h"
#include "AltTabPlus.Thumbnails/WindowSnapshots.h"

namespace winrt::AltTabPlus_UI::implementation
{
    // The switcher overlay: created once at startup and kept hidden,
    // shown without taking focus while the switcher is visible. It only renders snapshots
    // (through AltTabPlus::Engine::BuildOverlayView) and sends commands back to the engine;
    // it never touches other apps' windows. UI thread only, except RequestRender.
    // A per-monitor layout (placement.monitor "each") shows one overlay per monitor: this one
    // shows the main panel and owns the others' overlays, which it creates when first needed and
    // renders with the same snapshot.
    struct OverlayWindow : OverlayWindowT<OverlayWindow>
    {
        OverlayWindow() = default; // XAML isn't loaded yet here; see Initialize

        void Initialize(::AltTabPlus::Engine::EngineCore& engine, bool reducedMotion);
        void Shutdown();
        HWND Hwnd() const noexcept { return m_hwnd; }
        void SetReducedMotion(bool reduced);
        void SetMouseOptions(bool hoverSelect, std::chrono::milliseconds hoverDelay);

        // Time from the switcher becoming due to show (and from it opening) to the overlay's
        // first frame. The observer runs on the UI thread after each opening (benchmarks).
        struct FrameTiming
        {
            std::chrono::microseconds fromDue{0};
            std::chrono::microseconds fromOpen{0};
            std::chrono::microseconds render{0}; // building the cards for that frame
            std::size_t windows = 0;
            std::string layout; // its name
        };
        // The last 20 openings, oldest first (Settings > Diagnostics).
        std::vector<FrameTiming> RecentFrames() const { return {m_recentFrames.begin(), m_recentFrames.end()}; }
        void SetFrameObserver(std::function<void(const FrameTiming&)> observer)
        {
            m_frameObserver = std::move(observer);
        }
        void SetShowPerformance(bool show);
        // Saved pictures of windows, drawn for minimised windows (and under live thumbnails while
        // they appear). Null = icons only.
        void SetSnapshots(std::shared_ptr<::AltTabPlus::Thumbnails::WindowSnapshots> snapshots);
        // A new picture was taken: drawn if the switcher is waiting for one. Any thread.
        void PictureArrived();
        // DWM restarted or the session changed: the live thumbnails are gone; register them again
        // the next time the overlay shows.
        void DropThumbnails();

        // Safe from any thread (the engine calls it): renders the latest snapshot soon.
        void RequestRender();

        // Developer tool: saves what the overlay currently shows (its XAML content; the Mica or
        // Acrylic backdrop isn't included) as a PNG. Works while the screen is locked.
        Windows::Foundation::IAsyncOperation<bool> SaveSnapshotAsync(std::wstring path);
        // Developer tool: a carousel's movement stands still from here on (call it at rest) and goes
        // on only by AdvanceMotion, to save it frame by frame. False once everything has arrived.
        void HoldMotion() noexcept { m_motionHeld = true; }
        bool AdvanceMotion(double elapsedMs);

    private:
        // A card's current place, read by its event handlers (so a reused card can move).
        struct CardSlot
        {
            int index = 0; // in the list
            ::AltTabPlus::Customization::Rect rect;
            int piece = 0; // in m_cards: a carousel with few windows draws some twice
        };

        // A v2 element with "hover"/"pressed" styles, restyled by StyleCard under the pointer.
        struct StatefulElement
        {
            Microsoft::UI::Xaml::FrameworkElement element{nullptr};
            bool text = false;         // TextBlock: the colour is its foreground
            std::string_view fallback; // the colour (text) or background (borders) when the style has none
            double scale = 1.0;        // for corner radii
            ::AltTabPlus::Customization::ElementStyle normal;
            std::optional<::AltTabPlus::Customization::ElementStyle> hover;
            std::optional<::AltTabPlus::Customization::ElementStyle> pressed;
        };

        struct CardElements
        {
            std::wstring key; // CardKey: what it shows
            std::shared_ptr<CardSlot> slot;
            Microsoft::UI::Xaml::Controls::Border card{nullptr};
            Microsoft::UI::Xaml::Controls::Image shadow{nullptr};   // the theme's card shadow, if any
            Microsoft::UI::Xaml::FrameworkElement preview{nullptr}; // where the live thumbnail goes
            // Carousels: the card and its shadow lie on `turn`, which turns, on `mount`, which is
            // scaled and moved. Null in other layouts.
            Microsoft::UI::Xaml::Controls::Canvas mount{nullptr};
            Microsoft::UI::Xaml::Controls::Canvas turn{nullptr};
            Microsoft::UI::Xaml::Media::CompositeTransform place{nullptr};
            Microsoft::UI::Xaml::Media::PlaneProjection turned{nullptr};
            std::optional<::AltTabPlus::Customization::CarouselPath::Pose> drawn; // where it is right now
            // Where it was when the list changed: it moves (or fades) from there to its place.
            std::optional<::AltTabPlus::Customization::CarouselPath::Pose> from;
            double front = 0; // how much it's the selected one: 1 in front, 0 a place away
            std::wstring who; // the window or tab it's about, whatever it says now
            bool hasPicture    = false;
            HWND window        = nullptr;
            bool livePreview   = false;
            double insetTop    = 0; // keep the hint key and badges visible: DWM draws over XAML
            double insetBottom = 0;
            std::optional<::AltTabPlus::Customization::Color> accent;
            bool selected = false;
            bool marked   = false; // selected together with others (part of the key: a change rebuilds)
            bool hovered  = false;
            bool pressed  = false;
            std::vector<StatefulElement> stateful;
            ::AltTabPlus::Customization::ItemPose pose; // carousel layouts: where it rests
        };

        void Render();
        // Draws this overlay's panel of `latest` (hides when it has none).
        void RenderSnapshot(const ::AltTabPlus::Engine::SnapshotPtr& latest);
        // Main overlay: creates the other panels' overlays as needed and renders them.
        void RenderPanels(const ::AltTabPlus::Engine::SnapshotPtr& latest);
        template <class F> void ForEachPanel(F&& f);
        // A card's index in the whole list (what commands name), from its index here.
        int EntryIndex(int index) const noexcept;
        // `layout`: the name of the layout in use, which can bring its own background.
        void ApplyTheme(const std::shared_ptr<const ::AltTabPlus::Customization::ResolvedTheme>& theme,
                        std::string_view layout);
        void ApplyBackdrop();
        void SetSeeThrough(bool seeThrough);
        void AttachBackdrop(bool attach);
        Windows::UI::Composition::Compositor SystemCompositor();
        Windows::UI::Composition::Compositor m_systemCompositor{nullptr};
        Windows::System::DispatcherQueueController m_systemQueue{nullptr};
        void ShowBackground(const ::AltTabPlus::Engine::StateSnapshot& snapshot,
                            const ::AltTabPlus::Engine::OverlayView& view);
        std::unique_ptr<BackgroundLayer> m_backgroundLayer;
        bool m_stillBackground = false; // snapshots: the still, never a video (it can't be captured)
        CardEffects m_effects;
        bool m_backdropAttached = false;
        void Rebuild(const ::AltTabPlus::Engine::OverlayView& view);
        Microsoft::UI::Xaml::Controls::Border BuildCard(const ::AltTabPlus::Engine::CardView& card);
        CardElements MakeCard(const ::AltTabPlus::Engine::CardView& card, const ::AltTabPlus::Engine::OverlayView& view,
                              std::wstring key);
        std::wstring CardKey(const ::AltTabPlus::Engine::CardView& card,
                             const ::AltTabPlus::Engine::OverlayView& view) const;
        Microsoft::UI::Xaml::FrameworkElement DrawElements(
            const ::AltTabPlus::Engine::CardView& view,
            Microsoft::UI::Xaml::Controls::UIElementCollection const& children, const std::shared_ptr<CardSlot>& slot);
        std::shared_ptr<CardSlot> m_pendingSlot; // set by BuildCard, like m_pendingPreview
        std::vector<StatefulElement> m_pendingStateful;
        Microsoft::UI::Xaml::Media::SolidColorBrush ElementBrush(const std::string& spec, std::string_view fallback);
        void UpdateSelection(const ::AltTabPlus::Engine::OverlayView& view);
        void SelectEffects(const ::AltTabPlus::Engine::OverlayView& view,
                           const std::optional<::AltTabPlus::Customization::Rect>& from);
        // Screen readers: the overlay never takes focus, so it tells them what's selected.
        void Announce(const ::AltTabPlus::Engine::OverlayView& view);
        void UpdateChrome(const ::AltTabPlus::Engine::OverlayView& view);
        void ScrollIntoView(const ::AltTabPlus::Engine::OverlayView& view);
        void Place(const ::AltTabPlus::Engine::OverlayView& view);
        // Shown cloaked as soon as the switcher starts opening, and revealed when it's due and its
        // first frame is drawn. A quick switch hides it again without it ever being seen.
        void ShowOverlay();
        void RevealWhenDrawn(const ::AltTabPlus::Engine::StateSnapshot& snapshot);
        void Reveal();
        void Cloak(bool cloak);
        void HideOverlay();
        bool AnimatesOpening() const;
        void PrepareOpenAnimation();
        void PlayOpenAnimation();
        // The live previews' part of the animation, or (`settled`) them coming in over the pictures
        // once a carousel's cards have arrived.
        void StartFade(bool settled = false);
        void PlaceContent(const ::AltTabPlus::Engine::OverlayView& view);
        void StopFade();
        void UpdateThumbnails();
        void ShowContextMenu(int index, Microsoft::UI::Xaml::UIElement const& target,
                             Windows::Foundation::Point position);
        void AttachMouse(Microsoft::UI::Xaml::Controls::Border const& card, std::shared_ptr<CardSlot> slot);
        void StyleCard(CardElements& card);

        Microsoft::UI::Xaml::Media::SolidColorBrush Brush(std::string_view token);
        Microsoft::UI::Xaml::Media::SolidColorBrush Brush(::AltTabPlus::Customization::Color color) const;
        Microsoft::UI::Xaml::Media::ImageSource IconSource(
            const std::shared_ptr<const ::AltTabPlus::WindowModel::AppIcon>& icon, double size);
        std::shared_ptr<const ::AltTabPlus::Thumbnails::SnapshotImage> LastFrameOf(HWND window, bool allowed) const;
        Microsoft::UI::Xaml::Media::ImageSource LastFrameSource(
            const std::shared_ptr<const ::AltTabPlus::Thumbnails::SnapshotImage>& image);
        // Draws the window's saved picture in the area (fitted like its live thumbnail, rounded like
        // one). False when there's no picture: the caller draws the icon instead.
        bool AddLastFrame(Microsoft::UI::Xaml::Controls::UIElementCollection const& children, HWND window, bool allowed,
                          const ::AltTabPlus::Customization::Rect& area, double radius);
        Microsoft::UI::Xaml::Controls::TextBlock Text(const std::wstring& text,
                                                      const ::AltTabPlus::Customization::TextStyle& style,
                                                      std::string_view colorToken, double scale);
        Microsoft::UI::Xaml::Controls::FontIcon Glyph(wchar_t glyph, double size, std::string_view colorToken);
        Microsoft::UI::Xaml::Controls::TextBlock Highlighted(const std::wstring& text,
                                                             const std::vector<::AltTabPlus::Search::Range>& matches,
                                                             const ::AltTabPlus::Customization::TextStyle& style,
                                                             std::string_view colorToken, double scale);
        void UpdateSearchBar(const ::AltTabPlus::Engine::OverlayView& view);
        void EnterTextMode(const ::AltTabPlus::Engine::OverlayView& view);
        void LeaveTextMode();
        void OnSearchKeyDown(Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args);
        static std::vector<std::uintptr_t> Signature(const ::AltTabPlus::Engine::StateSnapshot& snapshot);

        ::AltTabPlus::Engine::EngineCore* m_engine = nullptr;
        HWND m_hwnd                                = nullptr;
        int m_panel                                = 0;                  // which monitor's panel this overlay shows
        std::vector<int> m_panelEntries;                                 // its cards' indices in the whole list
        bool m_perMonitor = false;                                       // dragging a card to another monitor moves it
        std::vector<winrt::AltTabPlus_UI::OverlayWindow> m_panelWindows; // main: the other panels
        std::chrono::milliseconds m_hoverDelay{0};
        bool m_reducedMotion = false;
        std::function<void(const FrameTiming&)> m_frameObserver;
        std::deque<FrameTiming> m_recentFrames;
        bool m_showPerformance = false;
        FrameTiming m_lastFrame;
        Microsoft::UI::Xaml::Controls::TextBlock m_perfText{nullptr};
        winrt::event_token m_renderingToken{};
        bool m_waitingForFrame = false;
        void WatchFirstFrame(std::chrono::microseconds render);
        void UpdatePerfText();
        bool m_shown      = false; // the window is there, maybe still cloaked
        bool m_revealed   = false; // and the user sees it
        bool m_revealDue  = false; // as soon as its first frame is drawn
        bool m_frameDrawn = false;
        Microsoft::UI::Dispatching::DispatcherQueueTimer m_revealTimer{nullptr};
        FrameTiming m_revealTiming;
        std::chrono::microseconds m_buildTime{0};
        std::chrono::steady_clock::time_point m_due, m_opened;
        bool m_fading      = false;
        bool m_fadeSettled = false;
        std::chrono::steady_clock::time_point m_fadeStart;
        event_token m_fadeToken{};
        std::atomic<bool> m_renderQueued{false};
        Microsoft::UI::Dispatching::DispatcherQueue m_dispatcher{nullptr};

        std::shared_ptr<const ::AltTabPlus::Customization::ResolvedTheme> m_theme;
        std::unordered_map<std::string, Microsoft::UI::Xaml::Media::SolidColorBrush> m_brushes;
        Microsoft::UI::Xaml::Media::FontFamily m_font{nullptr};
        Microsoft::UI::Xaml::Media::FontFamily m_iconFont{nullptr};
        Microsoft::UI::Composition::SystemBackdrops::MicaController m_mica{nullptr};
        Microsoft::UI::Composition::SystemBackdrops::DesktopAcrylicController m_acrylic{nullptr};
        Microsoft::UI::Composition::SystemBackdrops::SystemBackdropConfiguration m_backdropConfig{nullptr};

        std::vector<CardElements> m_cards;
        ::AltTabPlus::Engine::OverlayView m_view; // the last rendered view (thumbnails follow scrolling)
        ::AltTabPlus::Thumbnails::Win32DwmThumbnailApi m_dwm;
        std::shared_ptr<::AltTabPlus::Thumbnails::WindowSnapshots> m_snapshots;
        void WantPictures(const ::AltTabPlus::Engine::OverlayView& view);
        bool m_picturesWanted = false;               // asked for this opening
        bool m_newPictures    = false;               // since the last render
        std::atomic<bool> m_awaitingPictures{false}; // set on the UI thread, read on the Snapshots thread
        std::atomic<bool> m_pictureArrived{false};
        double m_drawingDpi = 1.0; // the view being drawn (pictures are fitted in its pixels)
        struct LastFrameBitmap
        {
            std::weak_ptr<const ::AltTabPlus::Thumbnails::SnapshotImage> image;
            Microsoft::UI::Xaml::Media::Imaging::WriteableBitmap bitmap{nullptr};
        };
        std::unordered_map<const ::AltTabPlus::Thumbnails::SnapshotImage*, LastFrameBitmap> m_lastFrames;
        std::unique_ptr<::AltTabPlus::Thumbnails::ThumbnailManager> m_thumbnails;
        // The selected window at its real place, under the switcher (main overlay only).
        std::unique_ptr<::AltTabPlus::Thumbnails::PeekWindow> m_peek;
        Microsoft::UI::Dispatching::DispatcherQueueTimer m_peekTimer{nullptr};
        HWND m_peekNext = nullptr; // what the timer will show
        void UpdatePeek(const ::AltTabPlus::Engine::StateSnapshot& snapshot);
        void ShowPeek(HWND window);
        std::vector<std::uintptr_t> m_signature; // what the built cards show (rebuilt when it changes)
        int m_selected = -1;

        // The fixed parts are declared in OverlayWindow.xaml; these keep them in place as their
        // size changes (the chips' right edge, the banner's bottom edge), in overlay DIPs.
        double m_chipsRight   = 0;
        double m_bannerBottom = 0;
        void AttachChrome(); // once: events and repositioning
        void StyleChrome();  // theme brushes, fonts and corners (on every theme change)
        void StyleText(Microsoft::UI::Xaml::Controls::TextBlock const& block,
                       const ::AltTabPlus::Customization::TextStyle& style, std::string_view colorToken, double scale);
        bool m_textMode    = false; // the overlay has the focus and the text box gets the typing
        bool m_settingText = false; // updating the box from a snapshot, not from the user
        Microsoft::UI::Xaml::FrameworkElement m_pendingPreview{nullptr}; // handed from BuildCard to Rebuild

        // Mouse.
        bool m_hoverSelect = false;
        Microsoft::UI::Dispatching::DispatcherQueueTimer m_hoverTimer{nullptr};
        Microsoft::UI::Xaml::XamlRoot::Changed_revoker m_xamlRootChanged;
        Microsoft::UI::Dispatching::DispatcherQueueTimer m_trimTimer{nullptr};
        void ScheduleTrim();
        // Carousel layouts: the cards are built once, and glide along m_path when the selection
        // moves, one step per frame.
        // Nothing in a carousel pops: cards move, fade, or both, also when the list changes.
        void UpdateCarousel(const ::AltTabPlus::Engine::OverlayView& view);
        // Draws `fresh` in the place of `old`, which it covers gradually.
        void FadeOver(CardElements& fresh, CardElements& old);
        bool MovesCards() const;
        void DrawCarousel();
        void DrawPose(CardElements& elements, const ::AltTabPlus::Customization::CarouselPath::Pose& pose,
                      double front);
        void StartCarousel();
        void StepCarousel();
        void AdvanceCarousel(double elapsedMs);
        void StopCarousel();
        bool m_carousel       = false; // the cards shown have poses
        bool m_carouselMoving = false;
        bool m_motionHeld     = false; // developer tool: steps are taken by AdvanceMotion
        ::AltTabPlus::Customization::CarouselPath m_path;
        ::AltTabPlus::Customization::Glide m_glide; // which entry is in front, in between ones too
        double m_blend = 1;                         // how far cards are from where they were (`from`) to their places
        std::vector<CardElements> m_leaving;        // of windows no longer in the list, fading out
        const void* m_carouselTheme = nullptr;
        std::chrono::steady_clock::time_point m_carouselLast;
        event_token m_carouselToken{};
        int m_hoverIndex = -1;
        struct Drag // a card being moved or resized on the Canvas layout
        {
            int index      = -1;
            bool resize    = false;
            bool moved     = false;
            bool toMonitor = false; // per-monitor layouts: dropped on another monitor's overlay
            Windows::Foundation::Point start{};
            ::AltTabPlus::Customization::Rect from;
            ::AltTabPlus::Customization::Rect to;
        } m_drag;
        struct Flick // a finger moving a card up to close its window
        {
            int index    = -1;
            double start = 0, moved = 0;
        } m_flick;
        bool m_suppressTap = false; // the tap that ends a drag doesn't switch

        struct CachedIcon
        {
            std::weak_ptr<const ::AltTabPlus::WindowModel::AppIcon> icon;
            Microsoft::UI::Xaml::Media::ImageSource source{nullptr};
        };
        std::map<std::pair<const ::AltTabPlus::WindowModel::AppIcon*, int>, CachedIcon> m_icons; // and its size
        std::unordered_map<std::wstring, Microsoft::UI::Xaml::Media::Imaging::BitmapImage> m_pictures;
        Microsoft::UI::Xaml::Media::ImageSource PictureSource(const std::filesystem::path& file, double width);
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct OverlayWindow : OverlayWindowT<OverlayWindow, implementation::OverlayWindow>
    {
    };
}
