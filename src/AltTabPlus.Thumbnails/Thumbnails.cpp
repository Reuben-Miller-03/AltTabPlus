#include "Thumbnails.h"

#include <algorithm>
#include <cmath>
#include <set>

#pragma comment(lib, "dwmapi.lib")

namespace AltTabPlus::Thumbnails
{
    PixelRect Fit(PixelSize source, PixelRect area, double maxScale)
    {
        if (source.width <= 0 || source.height <= 0 || area.Empty())
        {
            return {area.left, area.top, area.left, area.top};
        }
        const double scale = std::min({static_cast<double>(area.Width()) / source.width,
                                       static_cast<double>(area.Height()) / source.height, maxScale});
        const int width    = std::max(1, static_cast<int>(std::lround(source.width * scale)));
        const int height   = std::max(1, static_cast<int>(std::lround(source.height * scale)));
        const int left     = area.left + (area.Width() - width) / 2;
        const int top      = area.top + (area.Height() - height) / 2;
        return {left, top, left + width, top + height};
    }

    std::optional<Placement> Clip(PixelRect destination, PixelSize source, PixelRect viewport)
    {
        if (destination.Empty() || source.width <= 0 || source.height <= 0)
        {
            return std::nullopt;
        }
        const PixelRect visible{std::max(destination.left, viewport.left), std::max(destination.top, viewport.top),
                                std::min(destination.right, viewport.right),
                                std::min(destination.bottom, viewport.bottom)};
        if (visible.Empty())
        {
            return std::nullopt;
        }
        // Map the visible part back into source pixels.
        const double sx = static_cast<double>(source.width) / destination.Width();
        const double sy = static_cast<double>(source.height) / destination.Height();
        const auto x    = [&](int px) { return static_cast<int>(std::lround((px - destination.left) * sx)); };
        const auto y    = [&](int py) { return static_cast<int>(std::lround((py - destination.top) * sy)); };
        return Placement{visible, {x(visible.left), y(visible.top), x(visible.right), y(visible.bottom)}};
    }

    // ---- Win32 ----------------------------------------------------------------------------------

    HTHUMBNAIL Win32DwmThumbnailApi::Register(HWND destination, HWND source)
    {
        HTHUMBNAIL thumbnail = nullptr;
        return SUCCEEDED(DwmRegisterThumbnail(destination, source, &thumbnail)) ? thumbnail : nullptr;
    }

    void Win32DwmThumbnailApi::Unregister(HTHUMBNAIL thumbnail)
    {
        DwmUnregisterThumbnail(thumbnail);
    }

    std::optional<PixelSize> Win32DwmThumbnailApi::SourceSize(HTHUMBNAIL thumbnail)
    {
        SIZE size{};
        if (FAILED(DwmQueryThumbnailSourceSize(thumbnail, &size)) || size.cx <= 0 || size.cy <= 0)
        {
            return std::nullopt;
        }
        return PixelSize{size.cx, size.cy};
    }

    bool Win32DwmThumbnailApi::Show(HTHUMBNAIL thumbnail, const Placement& placement)
    {
        DWM_THUMBNAIL_PROPERTIES properties{};
        properties.dwFlags       = DWM_TNP_RECTDESTINATION | DWM_TNP_RECTSOURCE | DWM_TNP_VISIBLE | DWM_TNP_OPACITY |
                                   DWM_TNP_SOURCECLIENTAREAONLY;
        const auto& d            = placement.destination;
        const auto& s            = placement.source;
        properties.rcDestination = RECT{d.left, d.top, d.right, d.bottom};
        properties.rcSource      = RECT{s.left, s.top, s.right, s.bottom};
        properties.fVisible      = TRUE;
        properties.opacity       = placement.opacity;
        properties.fSourceClientAreaOnly = FALSE;
        return SUCCEEDED(DwmUpdateThumbnailProperties(thumbnail, &properties));
    }

    // ---- Manager --------------------------------------------------------------------------------

    ThumbnailManager::ThumbnailManager(IDwmThumbnailApi& api, HWND destination) : m_api(api), m_destination(destination)
    {
    }

    ThumbnailManager::~ThumbnailManager()
    {
        Clear();
    }

    void ThumbnailManager::Clear()
    {
        for (const auto& [window, live] : m_live)
        {
            m_api.Unregister(live.thumbnail);
        }
        m_live.clear();
    }

    void ThumbnailManager::SetOpacity(std::uint8_t opacity)
    {
        if (m_opacity == opacity)
            return;
        m_opacity = opacity;
        for (auto& [window, live] : m_live)
        {
            live.placement.opacity = opacity;
            m_api.Show(live.thumbnail, live.placement);
        }
    }

    void ThumbnailManager::Update(std::span<const ThumbnailRequest> requests, std::size_t maxLive)
    {
        std::set<std::pair<HWND, int>> wanted;
        for (const auto& request : requests)
        {
            if (wanted.size() >= maxLive)
            {
                break;
            }
            // Cheap visibility test first, so cards scrolled out of view never register.
            const PixelRect& clip = request.clip;
            const PixelRect overlap{std::max(request.area.left, clip.left), std::max(request.area.top, clip.top),
                                    std::min(request.area.right, clip.right),
                                    std::min(request.area.bottom, clip.bottom)};
            if (!request.window || overlap.Empty())
            {
                continue;
            }

            const std::pair<HWND, int> key{request.window, request.slot};
            auto found = m_live.find(key);
            if (found == m_live.end())
            {
                const HTHUMBNAIL thumbnail = m_api.Register(m_destination, request.window);
                if (!thumbnail)
                {
                    continue; // e.g. the window just closed
                }
                found = m_live.emplace(key, Live{thumbnail, {}}).first;
            }
            const auto size = m_api.SourceSize(found->second.thumbnail);
            auto placement  = size ? Clip(Fit(*size, request.area), *size, clip) : std::optional<Placement>();
            if (!placement)
            {
                m_api.Unregister(found->second.thumbnail);
                m_live.erase(found);
                continue;
            }
            placement->opacity = m_opacity;
            if (!(found->second.placement == *placement))
            {
                m_api.Show(found->second.thumbnail, *placement);
                found->second.placement = *placement;
            }
            wanted.insert(key);
        }

        for (auto it = m_live.begin(); it != m_live.end();)
        {
            if (wanted.count(it->first))
            {
                ++it;
                continue;
            }
            m_api.Unregister(it->second.thumbnail);
            it = m_live.erase(it);
        }
    }
}
