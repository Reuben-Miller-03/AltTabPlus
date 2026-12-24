#include "pch.h"

#include "BackgroundLayer.h"

#include <winrt/Windows.Media.Core.h>

#include <algorithm>

#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"

namespace Customization = ::AltTabPlus::Customization;
using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using namespace Microsoft::UI::Xaml::Media;

namespace winrt::AltTabPlus_UI
{
    namespace
    {
        Windows::UI::Color ToUi(Customization::Color c)
        {
            return Windows::UI::Color{c.a, c.r, c.g, c.b};
        }

        // file:///C:/path with spaces → a Uri XAML and Media Foundation can open.
        Windows::Foundation::Uri FileUri(const std::filesystem::path& file)
        {
            std::wstring text = file.wstring();
            std::replace(text.begin(), text.end(), L'\\', L'/');
            return Windows::Foundation::Uri(L"file:///" + text);
        }

        Border Fill(Customization::Color color, const Customization::Rect& area)
        {
            Border border;
            border.Width(area.width);
            border.Height(area.height);
            border.Background(SolidColorBrush(ToUi(color)));
            return border;
        }
    }

    Imaging::WriteableBitmap ToImageSource(const Customization::Bitmap& bitmap)
    {
        Imaging::WriteableBitmap out(bitmap.width, bitmap.height);
        uint8_t* pixel = out.PixelBuffer().data();
        for (const std::uint32_t argb : bitmap.pixels)
        {
            const uint32_t a = argb >> 24;
            *pixel++         = static_cast<uint8_t>((argb & 0xFF) * a / 255);
            *pixel++         = static_cast<uint8_t>(((argb >> 8) & 0xFF) * a / 255);
            *pixel++         = static_cast<uint8_t>(((argb >> 16) & 0xFF) * a / 255);
            *pixel++         = static_cast<uint8_t>(a);
        }
        out.Invalidate();
        return out;
    }

    void BackgroundLayer::Show(const std::shared_ptr<const Customization::ResolvedTheme>& theme,
                               std::string_view layoutName, const Customization::Rect& area, double dpiScale,
                               bool animate)
    {
        const Customization::ResolvedBackground* background = theme ? theme->BackgroundFor(layoutName) : nullptr;
        const bool sameSize = std::abs(area.width - m_area.width) < 0.5 && std::abs(area.height - m_area.height) < 0.5;
        if (m_built && background == m_background && sameSize && animate == m_animate && dpiScale == m_dpiScale)
        {
            // Same picture: just resume what Stop paused.
            if (animate)
            {
                for (auto& animation : m_animations)
                    animation.Play();
                if (background && background->kind == Customization::BackgroundKind::Video && !m_player &&
                    !m_videoFailed)
                    StartVideoLater(*background);
            }
            return;
        }
        Stop();
        m_host.Children().Clear();
        m_animations.clear();
        m_videoElement = nullptr;
        m_pending      = 0;
        m_videoFailed  = false;
        m_theme        = theme;
        m_background   = background;
        m_area         = Customization::Rect{0, 0, area.width, area.height};
        m_dpiScale     = dpiScale;
        m_animate      = animate;
        m_built        = true;
        m_host.Width(area.width);
        m_host.Height(area.height);
        m_host.Visibility(background ? Visibility::Visible : Visibility::Collapsed);
        if (background)
            Build(*background);
    }

    void BackgroundLayer::AddTile(const Customization::BackgroundTile& tile, FrameworkElement const& content)
    {
        Canvas clip;
        clip.Width(m_area.width);
        clip.Height(m_area.height);
        RectangleGeometry geometry;
        geometry.Rect(Windows::Foundation::Rect{static_cast<float>(tile.clip.x), static_cast<float>(tile.clip.y),
                                                static_cast<float>(tile.clip.width),
                                                static_cast<float>(tile.clip.height)});
        clip.Clip(geometry);
        content.Width(tile.image.width);
        content.Height(tile.image.height);
        Canvas::SetLeft(content, tile.image.x);
        Canvas::SetTop(content, tile.image.y);
        clip.Children().Append(content);
        m_host.Children().Append(clip);
    }

    void BackgroundLayer::Build(const Customization::ResolvedBackground& bg)
    {
        using Kind       = Customization::BackgroundKind;
        const auto& spec = bg.spec;
        Canvas media;
        media.Width(m_area.width);
        media.Height(m_area.height);
        media.Opacity(std::clamp(spec.opacity, 0.0, 1.0));
        m_host.Children().Append(media);
        auto host = m_host;
        m_host    = media; // tiles go into the media canvas (its opacity), tint and scrim on top
        if (bg.kind == Kind::Gradient)
        {
            Border fill;
            fill.Width(m_area.width);
            fill.Height(m_area.height);
            GradientStopCollection stops;
            for (const auto& s : bg.stops)
            {
                GradientStop stop;
                stop.Color(ToUi(s.color));
                stop.Offset(s.offset);
                stops.Append(stop);
            }
            if (spec.radial)
            {
                RadialGradientBrush brush;
                brush.MappingMode(BrushMappingMode::RelativeToBoundingBox);
                brush.Center({static_cast<float>(spec.alignX), static_cast<float>(spec.alignY)});
                brush.GradientOrigin({static_cast<float>(spec.alignX), static_cast<float>(spec.alignY)});
                brush.RadiusX(0.75 * spec.scale);
                brush.RadiusY(0.75 * spec.scale);
                for (const auto& stop : stops)
                    brush.GradientStops().Append(stop);
                fill.Background(brush);
            }
            else
            {
                const auto points = Customization::LinearGradientPoints(spec.angle);
                LinearGradientBrush brush;
                brush.MappingMode(BrushMappingMode::RelativeToBoundingBox);
                brush.StartPoint({static_cast<float>(points.startX), static_cast<float>(points.startY)});
                brush.EndPoint({static_cast<float>(points.endX), static_cast<float>(points.endY)});
                brush.GradientStops(stops);
                fill.Background(brush);
            }
            media.Children().Append(fill);
        }
        else
        {
            // Pictures: the engine's still (blurred, or a video's frame), else XAML decodes the file.
            const bool video = bg.kind == Kind::Video;
            double mediaW    = bg.media.width;
            double mediaH    = bg.media.height;
            if ((mediaW <= 0 || mediaH <= 0) && bg.still)
            {
                mediaW = bg.still->width;
                mediaH = bg.still->height;
            }
            auto tiles = Customization::PlaceBackground(spec, mediaW, mediaH, m_area);
            if (video && spec.fit == Customization::BackgroundFit::Tile)
            {
                auto fill = spec;
                fill.fit  = Customization::BackgroundFit::Fill; // reported when the theme loaded
                tiles     = Customization::PlaceBackground(fill, mediaW, mediaH, m_area);
            }
            ImageSource source{nullptr};
            if (bg.still)
            {
                source = ToImageSource(*bg.still);
            }
            else if (!video)
            {
                Imaging::BitmapImage bitmap;
                bitmap.AutoPlay(bg.animated && m_animate);
                // Decode at the size it's drawn, not the file's (memory budget).
                if (!tiles.empty() && bg.media.width > 0)
                {
                    const double drawn = tiles.front().image.width * m_dpiScale;
                    if (drawn < bg.media.width)
                        bitmap.DecodePixelWidth(static_cast<int32_t>(std::ceil(drawn)));
                }
                ++m_pending;
                const std::weak_ptr<bool> alive = m_alive;
                bitmap.ImageOpened(
                    [this, alive](auto&&, auto&&)
                    {
                        if (!alive.expired())
                            m_pending = std::max(0, m_pending - 1);
                    });
                bitmap.ImageFailed(
                    [this, alive, file = bg.file](auto&&, ExceptionRoutedEventArgs const& args)
                    {
                        if (alive.expired())
                            return;
                        m_pending = std::max(0, m_pending - 1);
                        ATP_LOG_WARN("Background \"{}\" couldn't be drawn: {}",
                                     ::AltTabPlus::Common::ToUtf8(file.filename().wstring()),
                                     ::AltTabPlus::Common::ToUtf8(args.ErrorMessage()));
                    });
                bitmap.UriSource(FileUri(bg.file));
                if (bg.animated)
                    m_animations.push_back(bitmap);
                source = bitmap;
            }
            if (source)
            {
                for (const auto& tile : tiles)
                {
                    Image image;
                    image.Stretch(Stretch::Fill);
                    image.Source(source);
                    AddTile(tile, image);
                }
            }
            if (video && !tiles.empty())
            {
                m_videoElement = MediaPlayerElement();
                m_videoElement.AreTransportControlsEnabled(false);
                m_videoElement.Stretch(Stretch::Fill);
                m_videoElement.IsHitTestVisible(false);
                AddTile(tiles.front(), m_videoElement);
                if (m_animate)
                    StartVideoLater(bg);
            }
        }
        m_host = host;
        if (bg.tint.a > 0)
            m_host.Children().Append(Fill(bg.tint, m_area));
        if (bg.scrim.a > 0)
            m_host.Children().Append(Fill(bg.scrim, m_area));
    }

    // Creating the player costs ~15 ms, more than the first-frame budget allows, so the switcher
    // first appears with the video's still and the player starts once that frame is out.
    void BackgroundLayer::StartVideoLater(const Customization::ResolvedBackground& bg)
    {
        // A low-priority queue item can still run before the frame is composed, so wait a fixed
        // 150 ms (a few frames) instead; the still covers the gap.
        const auto generation = ++m_generation;
        if (!m_startTimer)
        {
            m_startTimer = m_host.DispatcherQueue().CreateTimer();
            m_startTimer.IsRepeating(false);
            m_startTimer.Interval(std::chrono::milliseconds(150));
        }
        m_startTimer.Stop();
        if (m_startToken.value)
            m_startTimer.Tick(std::exchange(m_startToken, {}));
        m_startToken = m_startTimer.Tick(
            [this, alive = std::weak_ptr<bool>(m_alive), generation, background = &bg](auto&&, auto&&)
            {
                // Not if the switcher closed (Stop) or the background changed meanwhile.
                if (alive.expired() || generation != m_generation || background != m_background || m_player)
                    return;
                StartVideo(*background);
            });
        m_startTimer.Start();
    }

    void BackgroundLayer::StartVideo(const Customization::ResolvedBackground& bg)
    {
        if (!m_videoElement)
            return;
        try
        {
            Windows::Media::Playback::MediaPlayer player;
            player.CommandManager().IsEnabled(false); // never in the media flyout or on media keys
            player.IsMuted(true);
            player.Volume(0);
            player.IsLoopingEnabled(bg.spec.loop);
            player.AutoPlay(true);
            player.PlaybackSession().PlaybackRate(std::clamp(bg.spec.playbackRate, 0.25, 4.0));
            auto dispatcher = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
            player.MediaFailed(
                [this, dispatcher, alive = std::weak_ptr<bool>(m_alive),
                 file = bg.file](auto&&, Windows::Media::Playback::MediaPlayerFailedEventArgs const& args)
                {
                    // A media thread: hop to the UI thread, and only if this layer still exists.
                    ATP_LOG_WARN("Background video \"{}\" can't play ({}); showing its still",
                                 ::AltTabPlus::Common::ToUtf8(file.filename().wstring()),
                                 ::AltTabPlus::Common::ToUtf8(args.ErrorMessage()));
                    dispatcher.TryEnqueue(
                        [this, alive]
                        {
                            if (alive.expired())
                                return;
                            m_videoFailed = true;
                            Stop();
                        });
                });
            player.Source(Windows::Media::Core::MediaSource::CreateFromUri(FileUri(bg.file)));
            m_videoElement.SetMediaPlayer(player);
            m_player = player;
        }
        catch (const hresult_error& error)
        {
            m_videoFailed = true;
            ATP_LOG_WARN("Background video couldn't start: {}", ::AltTabPlus::Common::ToUtf8(error.message()));
        }
    }

    namespace
    {
        fire_and_forget CloseInBackground(Windows::Media::Playback::MediaPlayer player)
        {
            co_await resume_background();
            const auto start = std::chrono::steady_clock::now();
            try
            {
                player.Source(nullptr);
                player.Close();
            }
            catch (const hresult_error&)
            {
            }
            ATP_LOG_DEBUG("Background video released in {} ms", std::chrono::duration_cast<std::chrono::milliseconds>(
                                                                    std::chrono::steady_clock::now() - start)
                                                                    .count());
        }
    }

    void BackgroundLayer::Stop()
    {
        ++m_generation; // a pending StartVideoLater does nothing
        for (auto& animation : m_animations)
            animation.Stop();
        if (!m_player)
            return;
        try
        {
            m_player.Pause();
            if (m_videoElement)
                m_videoElement.SetMediaPlayer(nullptr);
        }
        catch (const hresult_error&)
        {
        }
        // Closing releases the decoder but takes a few hundred ms, so it happens on the thread
        // pool (MediaPlayer is agile) instead of holding up the UI thread as the switcher hides.
        CloseInBackground(std::exchange(m_player, nullptr));
    }

    void BackgroundLayer::Release()
    {
        Stop();
        m_host.Children().Clear();
        m_animations.clear();
        m_videoElement = nullptr;
        m_built        = false;
        m_pending      = 0;
    }
}
