#pragma once

#include <Windows.h>

#include <dwmapi.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <map>
#include <utility>

namespace AltTabPlus::Thumbnails
{
    // A rectangle in physical pixels (left/top inclusive, right/bottom exclusive).
    struct PixelRect
    {
        int left = 0, top = 0, right = 0, bottom = 0;
        int Width() const noexcept { return right - left; }
        int Height() const noexcept { return bottom - top; }
        bool Empty() const noexcept { return right <= left || bottom <= top; }
        bool operator==(const PixelRect&) const = default;
    };

    struct PixelSize
    {
        int width = 0, height = 0;
        bool operator==(const PixelSize&) const = default;
    };

    // Where a thumbnail goes in the overlay and which part of the window it shows.
    struct Placement
    {
        PixelRect destination; // in the overlay window's client area
        PixelRect source;      // in the source window, in its pixels
        std::uint8_t opacity                    = 255;
        bool operator==(const Placement&) const = default;
    };

    // The largest rectangle with the source's aspect ratio that fits in `area`, centred
    // (letterboxed). It never grows the source beyond `maxScale` (1 = never upscale, so small
    // windows stay sharp).
    PixelRect Fit(PixelSize source, PixelRect area, double maxScale = 1.0);

    // `destination` showing the whole source, cut down to what's inside `viewport` (the visible
    // part of a scrolling list), with the source cropped to match. Nothing if it's all hidden.
    std::optional<Placement> Clip(PixelRect destination, PixelSize source, PixelRect viewport);

    // The DWM calls, behind an interface so the manager is unit-tested.
    class IDwmThumbnailApi
    {
    public:
        virtual ~IDwmThumbnailApi()                                         = default;
        virtual HTHUMBNAIL Register(HWND destination, HWND source)          = 0; // nullptr on failure
        virtual void Unregister(HTHUMBNAIL thumbnail)                       = 0;
        virtual std::optional<PixelSize> SourceSize(HTHUMBNAIL thumbnail)   = 0;
        virtual bool Show(HTHUMBNAIL thumbnail, const Placement& placement) = 0;
    };

    class Win32DwmThumbnailApi final : public IDwmThumbnailApi
    {
    public:
        HTHUMBNAIL Register(HWND destination, HWND source) override;
        void Unregister(HTHUMBNAIL thumbnail) override;
        std::optional<PixelSize> SourceSize(HTHUMBNAIL thumbnail) override;
        bool Show(HTHUMBNAIL thumbnail, const Placement& placement) override;
    };

    struct ThumbnailRequest
    {
        HWND window = nullptr;
        int slot    = 0; // a second preview of the same window (e.g. the filmstrip's big one) uses 1
        PixelRect area;  // the preview area, in the overlay's client pixels
        PixelRect clip;  // what's visible of it (a scrolling list's viewport, or the whole overlay)
    };

    // Live window previews drawn by DWM into the overlay. Each Update
    // gives the full set wanted: windows are registered lazily the first time they're visible,
    // moved when their area changes, and unregistered when they leave the set or scroll out of
    // view. At most `maxLive` are live at once (the layout's performance guard); the rest are
    // left to the UI's fallback (the app icon). DWM draws thumbnails on top of the overlay's
    // XAML, so callers keep the areas free of anything that must show through. UI thread only.
    class ThumbnailManager
    {
    public:
        ThumbnailManager(IDwmThumbnailApi& api, HWND destination);
        ~ThumbnailManager();

        ThumbnailManager(const ThumbnailManager&)            = delete;
        ThumbnailManager& operator=(const ThumbnailManager&) = delete;

        void Update(std::span<const ThumbnailRequest> requests, std::size_t maxLive);
        void Clear();
        // Of every thumbnail, now and until it's set again: they fade in with the overlay, which
        // can't do it for them (DWM draws them).
        void SetOpacity(std::uint8_t opacity);

        bool IsLive(HWND window, int slot = 0) const { return m_live.count({window, slot}) != 0; }
        std::size_t LiveCount() const noexcept { return m_live.size(); }

    private:
        struct Live
        {
            HTHUMBNAIL thumbnail = nullptr;
            Placement placement;
        };

        IDwmThumbnailApi& m_api;
        HWND m_destination;
        std::map<std::pair<HWND, int>, Live> m_live;
        std::uint8_t m_opacity = 255;
    };
}
