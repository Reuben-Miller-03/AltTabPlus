#include "Icons.h"

#include <Windows.h>
#include <KnownFolders.h>
#include <ShObjIdl.h>
#include <ShlObj.h>

#include <algorithm>
#include <array>
#include <cmath>

#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace AltTabPlus::WindowModel
{
    namespace
    {
        struct ComScope
        {
            bool initialized = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
            ~ComScope()
            {
                if (initialized)
                {
                    CoUninitialize();
                }
            }
        };

        void EnsureCom()
        {
            thread_local ComScope scope;
        }

        constexpr std::uint8_t Alpha(std::uint32_t p)
        {
            return static_cast<std::uint8_t>(p >> 24);
        }
        constexpr std::uint8_t Red(std::uint32_t p)
        {
            return static_cast<std::uint8_t>(p >> 16);
        }
        constexpr std::uint8_t Green(std::uint32_t p)
        {
            return static_cast<std::uint8_t>(p >> 8);
        }
        constexpr std::uint8_t Blue(std::uint32_t p)
        {
            return static_cast<std::uint8_t>(p);
        }

        // A 32-bit top-down DIB section we can draw into and read back.
        struct Canvas
        {
            HDC dc              = nullptr;
            HBITMAP bitmap      = nullptr;
            HGDIOBJ old         = nullptr;
            std::uint32_t* bits = nullptr;
            int size            = 0;

            explicit Canvas(int s) : size(s)
            {
                BITMAPINFO info{};
                info.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
                info.bmiHeader.biWidth       = s;
                info.bmiHeader.biHeight      = -s; // top-down
                info.bmiHeader.biPlanes      = 1;
                info.bmiHeader.biBitCount    = 32;
                info.bmiHeader.biCompression = BI_RGB;
                dc                           = CreateCompatibleDC(nullptr);
                void* raw                    = nullptr;
                bitmap                       = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &raw, nullptr, 0);
                bits                         = static_cast<std::uint32_t*>(raw);
                if (dc && bitmap)
                {
                    old = SelectObject(dc, bitmap);
                }
            }
            ~Canvas()
            {
                if (old)
                {
                    SelectObject(dc, old);
                }
                if (bitmap)
                {
                    DeleteObject(bitmap);
                }
                if (dc)
                {
                    DeleteDC(dc);
                }
            }
            bool Ok() const noexcept { return dc && bitmap && bits; }
            void Fill(std::uint32_t value) { std::fill(bits, bits + static_cast<std::size_t>(size) * size, value); }
        };

        bool AllTransparent(const IconImage& image)
        {
            return std::all_of(image.pixels.begin(), image.pixels.end(), [](std::uint32_t p) { return Alpha(p) == 0; });
        }

        // Converts a 32bpp HBITMAP, as returned by the shell, to an IconImage.
        std::optional<IconImage> BitmapToImage(HBITMAP bitmap)
        {
            BITMAP header{};
            if (!GetObjectW(bitmap, sizeof(header), &header) || header.bmWidth <= 0 || header.bmHeight <= 0)
            {
                return std::nullopt;
            }
            IconImage image;
            image.width  = header.bmWidth;
            image.height = header.bmHeight;
            image.pixels.resize(static_cast<std::size_t>(image.width) * image.height);

            BITMAPINFO info{};
            info.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth       = image.width;
            info.bmiHeader.biHeight      = -image.height;
            info.bmiHeader.biPlanes      = 1;
            info.bmiHeader.biBitCount    = 32;
            info.bmiHeader.biCompression = BI_RGB;
            HDC dc                       = GetDC(nullptr);
            const int lines =
                GetDIBits(dc, bitmap, 0, static_cast<UINT>(image.height), image.pixels.data(), &info, DIB_RGB_COLORS);
            ReleaseDC(nullptr, dc);
            if (lines != image.height)
            {
                return std::nullopt;
            }
            if (AllTransparent(image))
            {
                // A bitmap without an alpha channel: treat every pixel as opaque.
                for (auto& p : image.pixels)
                {
                    p |= 0xFF000000u;
                }
                return image;
            }
            StraightenAlpha(image);
            return image;
        }

        HICON WindowIcon(HWND hwnd)
        {
            // WM_GETICON goes to the app, so use a short timeout: a hung app must not block us.
            for (WPARAM which : {static_cast<WPARAM>(ICON_BIG), static_cast<WPARAM>(ICON_SMALL2)})
            {
                DWORD_PTR result = 0;
                if (SendMessageTimeoutW(hwnd, WM_GETICON, which, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 50, &result) &&
                    result)
                {
                    return reinterpret_cast<HICON>(result);
                }
            }
            return nullptr;
        }
    }

    void StraightenAlpha(IconImage& image)
    {
        const auto isStraight = [](std::uint32_t p)
        { return std::max({Red(p), Green(p), Blue(p)}) > Alpha(p) && Alpha(p) != 0; };
        if (std::any_of(image.pixels.begin(), image.pixels.end(), isStraight))
            return;
        for (auto& p : image.pixels)
        {
            const std::uint32_t a = Alpha(p);
            if (a != 0 && a != 255)
            {
                const auto divide = [a](std::uint32_t c) { return std::min<std::uint32_t>(255, c * 255 / a); };
                p                 = (a << 24) | (divide(Red(p)) << 16) | (divide(Green(p)) << 8) | divide(Blue(p));
            }
        }
    }

    std::optional<Color> DominantColor(const IconImage& icon)
    {
        constexpr int kBuckets = 24; // 15 degrees of hue each
        struct Bucket
        {
            double weight = 0, r = 0, g = 0, b = 0;
        };
        std::array<Bucket, kBuckets> buckets{};
        double opaque = 0;

        for (std::uint32_t pixel : icon.pixels)
        {
            const double alpha = Alpha(pixel) / 255.0;
            if (alpha < 0.5)
            {
                continue;
            }
            opaque += alpha;
            const double r = Red(pixel) / 255.0, g = Green(pixel) / 255.0, b = Blue(pixel) / 255.0;
            const double max = std::max({r, g, b}), min = std::min({r, g, b});
            const double saturation = max == 0 ? 0 : (max - min) / max;
            if (saturation < 0.25 || max < 0.2)
            {
                continue; // greys, near-black, near-white: not a colour identity
            }
            double hue         = 0;
            const double delta = max - min;
            if (max == r)
                hue = 60 * std::fmod((g - b) / delta, 6.0);
            else if (max == g)
                hue = 60 * ((b - r) / delta + 2);
            else
                hue = 60 * ((r - g) / delta + 4);
            if (hue < 0)
                hue += 360;

            Bucket& bucket      = buckets[static_cast<std::size_t>(hue / (360.0 / kBuckets)) % kBuckets];
            const double weight = saturation * max * alpha;
            bucket.weight += weight;
            bucket.r += r * weight;
            bucket.g += g * weight;
            bucket.b += b * weight;
        }

        const auto best = std::max_element(buckets.begin(), buckets.end(),
                                           [](const auto& a, const auto& b) { return a.weight < b.weight; });
        // Ignore a few stray coloured pixels in an otherwise grey icon.
        if (opaque == 0 || best->weight < opaque * 0.05)
        {
            return std::nullopt;
        }
        const auto channel = [&](double sum)
        { return static_cast<std::uint8_t>(std::clamp(std::lround(sum / best->weight * 255.0), 0L, 255L)); };
        return Color{channel(best->r), channel(best->g), channel(best->b)};
    }

    std::shared_ptr<const AppIcon> IconCache::Get(const std::wstring& key)
    {
        auto found = m_entries.find(key);
        if (found == m_entries.end())
        {
            return nullptr;
        }
        m_order.splice(m_order.begin(), m_order, found->second.position);
        return found->second.icon;
    }

    void IconCache::Put(const std::wstring& key, std::shared_ptr<const AppIcon> icon)
    {
        if (auto found = m_entries.find(key); found != m_entries.end())
        {
            found->second.icon = std::move(icon);
            m_order.splice(m_order.begin(), m_order, found->second.position);
            return;
        }
        m_order.push_front(key);
        m_entries.emplace(key, Entry{std::move(icon), m_order.begin()});
        while (m_entries.size() > m_capacity && !m_order.empty())
        {
            m_entries.erase(m_order.back());
            m_order.pop_back();
        }
    }

    void IconCache::Clear()
    {
        m_entries.clear();
        m_order.clear();
    }

    bool IconQueue::Add(const WindowInfo& window)
    {
        const std::wstring& key = window.IconKey();
        if (key.empty() || m_failed.contains(key))
        {
            return false;
        }
        m_waiting.emplace(key, window);
        return true;
    }

    std::optional<WindowInfo> IconQueue::Take()
    {
        if (m_waiting.empty())
        {
            return std::nullopt;
        }
        return std::move(m_waiting.extract(m_waiting.begin()).mapped());
    }

    std::optional<IconImage> IconToImage(HICON icon, int size)
    {
        if (!icon || size <= 0)
        {
            return std::nullopt;
        }
        // Draw on black and on white: alpha = 255 - (white - black). Works for icons with a
        // real alpha channel and for old mask-only icons alike.
        Canvas black(size), white(size);
        if (!black.Ok() || !white.Ok())
        {
            return std::nullopt;
        }
        black.Fill(0xFF000000u);
        white.Fill(0xFFFFFFFFu);
        if (!DrawIconEx(black.dc, 0, 0, icon, size, size, 0, nullptr, DI_NORMAL) ||
            !DrawIconEx(white.dc, 0, 0, icon, size, size, 0, nullptr, DI_NORMAL))
        {
            return std::nullopt;
        }
        GdiFlush();

        IconImage image;
        image.width  = size;
        image.height = size;
        image.pixels.resize(static_cast<std::size_t>(size) * size);
        for (std::size_t i = 0; i < image.pixels.size(); ++i)
        {
            const std::uint32_t onBlack = black.bits[i];
            const std::uint32_t onWhite = white.bits[i];
            const int alpha             = 255 - (static_cast<int>(Green(onWhite)) - static_cast<int>(Green(onBlack)));
            const std::uint32_t a       = static_cast<std::uint32_t>(std::clamp(alpha, 0, 255));
            if (a == 0)
            {
                image.pixels[i] = 0;
                continue;
            }
            // On black, colour = c * a / 255; recover c.
            const auto recover = [a](std::uint8_t c) { return std::min<std::uint32_t>(255, c * 255u / a); };
            image.pixels[i] =
                (a << 24) | (recover(Red(onBlack)) << 16) | (recover(Green(onBlack)) << 8) | recover(Blue(onBlack));
        }
        return image;
    }

    std::optional<IconImage> LoadShellIcon(const std::wstring& aumidOrPath, bool isAumid, int size)
    {
        if (aumidOrPath.empty())
        {
            return std::nullopt;
        }
        EnsureCom();
        IShellItemImageFactory* factory = nullptr;
        const HRESULT created = isAumid
                                    ? SHCreateItemInKnownFolder(FOLDERID_AppsFolder, KF_FLAG_DONT_VERIFY,
                                                                aumidOrPath.c_str(), IID_PPV_ARGS(&factory))
                                    : SHCreateItemFromParsingName(aumidOrPath.c_str(), nullptr, IID_PPV_ARGS(&factory));
        if (FAILED(created) || !factory)
        {
            return std::nullopt;
        }
        HBITMAP bitmap    = nullptr;
        const HRESULT got = factory->GetImage(SIZE{size, size}, SIIGBF_ICONONLY | SIIGBF_BIGGERSIZEOK, &bitmap);
        factory->Release();
        if (FAILED(got) || !bitmap)
        {
            return std::nullopt;
        }
        auto image = BitmapToImage(bitmap);
        DeleteObject(bitmap);
        return image;
    }

    std::optional<IconImage> LoadWindowIcon(const WindowInfo& window, int size)
    {
        if (!window.appUserModelId.empty())
        {
            if (auto icon = LoadShellIcon(window.appUserModelId, true, size))
            {
                return icon;
            }
        }
        if (!window.exePath.empty())
        {
            if (auto icon = LoadShellIcon(window.exePath, false, size))
            {
                return icon;
            }
        }
        if (HICON icon = WindowIcon(window.hwnd))
        {
            if (auto image = IconToImage(icon, size)) // not ours to destroy
            {
                return image;
            }
        }
        if (auto classIcon = reinterpret_cast<HICON>(GetClassLongPtrW(window.hwnd, GCLP_HICON)))
        {
            return IconToImage(classIcon, size);
        }
        return std::nullopt;
    }

    std::shared_ptr<const AppIcon> GetOrLoadIcon(IconCache& cache, const WindowInfo& window, int size)
    {
        const std::wstring& key = window.IconKey();
        if (!key.empty())
        {
            if (auto cached = cache.Get(key))
            {
                return cached;
            }
        }
        auto image = LoadWindowIcon(window, size);
        if (!image)
        {
            return nullptr;
        }
        auto icon           = std::make_shared<AppIcon>();
        icon->dominantColor = DominantColor(*image);
        icon->image         = std::move(*image);
        if (!key.empty())
        {
            cache.Put(key, icon);
        }
        return icon;
    }
}
