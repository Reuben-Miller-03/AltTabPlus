#pragma once

#include <Windows.h>

#include <cstddef>
#include <cstdint>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "WindowInfo.h"

namespace AltTabPlus::WindowModel
{
    // Icon pixels: rows top to bottom, each pixel 0xAARRGGBB (BGRA in memory), straight
    // (not premultiplied) alpha. No Windows handles, so it can be copied to any thread and
    // turned into a WinUI image later.
    struct IconImage
    {
        int width  = 0;
        int height = 0;
        std::vector<std::uint32_t> pixels;

        bool Empty() const noexcept { return width <= 0 || height <= 0 || pixels.empty(); }
        std::uint32_t At(int x, int y) const { return pixels[static_cast<std::size_t>(y) * width + x]; }
    };

    struct Color
    {
        std::uint8_t r                      = 0;
        std::uint8_t g                      = 0;
        std::uint8_t b                      = 0;
        bool operator==(const Color&) const = default;
    };

    // The icon's most prominent vivid colour (the per-app accent): the hue
    // with the most saturated, opaque coverage, averaged. Nothing for grey, black, white or
    // transparent icons, so the UI falls back to the theme's accent.
    std::optional<Color> DominantColor(const IconImage& icon);

    struct AppIcon
    {
        IconImage image;
        std::optional<Color> dominantColor;
    };

    // Recently used app icons, keyed by WindowInfo::IconKey() (AUMID or exe path), oldest
    // dropped beyond the capacity. Single-threaded.
    class IconCache
    {
    public:
        IconCache() = default;
        explicit IconCache(std::size_t capacity) : m_capacity(capacity) {}

        // The cached icon, or nullptr. Marks it as recently used.
        std::shared_ptr<const AppIcon> Get(const std::wstring& key);
        void Put(const std::wstring& key, std::shared_ptr<const AppIcon> icon);
        void Clear();
        std::size_t Size() const noexcept { return m_entries.size(); }

    private:
        using Order = std::list<std::wstring>;
        struct Entry
        {
            std::shared_ptr<const AppIcon> icon;
            Order::iterator position;
        };
        std::size_t m_capacity = 256;
        Order m_order; // most recent first
        std::unordered_map<std::wstring, Entry> m_entries;
    };

    // The icons waiting to be loaded, and the ones that couldn't be. A window without an icon asks
    // again whenever others finish loading, so an icon that failed must not go back in the queue
    // each time: that would never end. Failures are forgotten when the switcher closes (see
    // RetryFailed), in case the app has an icon by the next opening. Single-threaded.
    class IconQueue
    {
    public:
        // Queues the window's icon unless loading it already failed. True if it's waiting (now or
        // already). Windows without an icon key aren't queued: the result couldn't be cached.
        bool Add(const WindowInfo& window);
        // The next one to load, or nothing. Call Failed if it can't be loaded.
        std::optional<WindowInfo> Take();
        void Failed(const WindowInfo& window) { m_failed.insert(window.IconKey()); }
        void RetryFailed() { m_failed.clear(); }
        bool Empty() const noexcept { return m_waiting.empty(); }

    private:
        std::map<std::wstring, WindowInfo> m_waiting; // by icon key
        std::set<std::wstring> m_failed;
    };

    // Loads the best available icon for a window, at roughly `size` pixels square:
    //  1. the shell's icon for its AUMID (packaged apps; same as the Start menu),
    //  2. the shell's icon for its executable,
    //  3. the window's own icon (WM_GETICON with a short timeout, so hung apps can't block us),
    //  4. its window class icon.
    // Runs on the calling thread (COM is initialised as needed). Can take a few milliseconds,
    // so load lazily and cache.
    std::optional<IconImage> LoadWindowIcon(const WindowInfo& window, int size);

    // Loads an icon for an AUMID or executable path via the shell, or nothing.
    std::optional<IconImage> LoadShellIcon(const std::wstring& aumidOrPath, bool isAumid, int size);

    // Makes a shell bitmap's pixels straight alpha. The shell hands most icons out with straight
    // alpha already and some premultiplied, without saying which. Premultiplied colour is never
    // brighter than its alpha, so one pixel that is settles it. (Dividing a straight icon by its
    // alpha turns its soft edges near-white: a pale rim, as if it were cut out with scissors.)
    void StraightenAlpha(IconImage& image);

    // Converts an HICON to pixels at the given size (handles icons with and without alpha).
    std::optional<IconImage> IconToImage(HICON icon, int size);

    // Convenience: cached load. Computes the dominant colour once per app.
    std::shared_ptr<const AppIcon> GetOrLoadIcon(IconCache& cache, const WindowInfo& window, int size);
}
