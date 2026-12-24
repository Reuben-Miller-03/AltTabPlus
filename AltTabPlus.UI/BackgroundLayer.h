#pragma once

#include <chrono>
#include <memory>
#include <string>

#include <winrt/Windows.Media.Playback.h>

#include "AltTabPlus.Customization/Background.h"
#include "AltTabPlus.Customization/Theme.h"

namespace winrt::AltTabPlus_UI
{
    // A picture as an XAML image source (straight ARGB in, premultiplied BGRA out).
    Microsoft::UI::Xaml::Media::Imaging::WriteableBitmap ToImageSource(
        const ::AltTabPlus::Customization::Bitmap& bitmap);

    // The background layer drawn into one Canvas behind the cards: the
    // picture, animation, video or gradient placed by Customization::PlaceBackground, then its
    // tint and scrim. Pictures are decoded by XAML (or come pre-blurred from the engine); a video
    // gets a MediaPlayer only while shown, which Stop closes so its decoder is released when the
    // switcher hides (idle CPU budget). UI thread only.
    class BackgroundLayer
    {
    public:
        explicit BackgroundLayer(Microsoft::UI::Xaml::Controls::Canvas host) : m_host(std::move(host)) {}
        BackgroundLayer(const BackgroundLayer&)            = delete;
        BackgroundLayer& operator=(const BackgroundLayer&) = delete;
        ~BackgroundLayer() { Stop(); }

        // Draws `theme`'s background for `layoutName` over `area` (DIPs). `animate`: videos play
        // and animations run; otherwise their still shows. Cheap when nothing changed.
        void Show(const std::shared_ptr<const ::AltTabPlus::Customization::ResolvedTheme>& theme,
                  std::string_view layoutName, const ::AltTabPlus::Customization::Rect& area, double dpiScale,
                  bool animate);
        // The switcher hid: stops animations and closes the video player.
        void Stop();
        // Drops decoded pictures (the idle trim); the next Show loads them again.
        void Release();
        // A picture is still decoding (snapshots wait for it).
        bool Loading() const noexcept { return m_pending > 0; }
        bool Playing() const noexcept { return static_cast<bool>(m_player); }

    private:
        void Build(const ::AltTabPlus::Customization::ResolvedBackground& background);
        void StartVideoLater(const ::AltTabPlus::Customization::ResolvedBackground& background);
        void StartVideo(const ::AltTabPlus::Customization::ResolvedBackground& background);
        // A canvas the size of the area, clipped to one tile, holding `content` at the tile's place.
        void AddTile(const ::AltTabPlus::Customization::BackgroundTile& tile,
                     Microsoft::UI::Xaml::FrameworkElement const& content);

        Microsoft::UI::Xaml::Controls::Canvas m_host;
        std::shared_ptr<const ::AltTabPlus::Customization::ResolvedTheme> m_theme; // keeps m_background alive
        const ::AltTabPlus::Customization::ResolvedBackground* m_background = nullptr;
        ::AltTabPlus::Customization::Rect m_area;
        double m_dpiScale = 1;
        bool m_built      = false;
        bool m_animate    = false;
        int m_pending     = 0;
        std::vector<Microsoft::UI::Xaml::Media::Imaging::BitmapImage> m_animations; // to start and stop
        Microsoft::UI::Xaml::Controls::MediaPlayerElement m_videoElement{nullptr};
        Windows::Media::Playback::MediaPlayer m_player{nullptr};
        Microsoft::UI::Dispatching::DispatcherQueueTimer m_startTimer{nullptr};
        winrt::event_token m_startToken{};
        std::uint64_t m_generation    = 0;     // bumped by Stop, so a deferred start knows it is stale
        bool m_videoFailed            = false; // no codec: the still stays
        std::shared_ptr<bool> m_alive = std::make_shared<bool>(true); // for callbacks from media threads
    };
}
