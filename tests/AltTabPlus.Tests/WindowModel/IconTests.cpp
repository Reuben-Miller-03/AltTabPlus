#include <gtest/gtest.h>

#include <Windows.h>

#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "AltTabPlus.WindowModel/Icons.h"

using namespace AltTabPlus::WindowModel;

namespace
{
    constexpr std::uint32_t Argb(std::uint32_t a, std::uint32_t r, std::uint32_t g, std::uint32_t b)
    {
        return (a << 24) | (r << 16) | (g << 8) | b;
    }

    IconImage Solid(std::uint32_t pixel, int size = 16)
    {
        IconImage image;
        image.width  = size;
        image.height = size;
        image.pixels.assign(static_cast<std::size_t>(size) * size, pixel);
        return image;
    }

    bool Near(int a, int b, int tolerance = 12)
    {
        return std::abs(a - b) <= tolerance;
    }
}

// ---- DominantColor ------------------------------------------------------------------------

TEST(DominantColor, SolidColourIsItself)
{
    const auto red = DominantColor(Solid(Argb(255, 220, 30, 40)));
    ASSERT_TRUE(red.has_value());
    EXPECT_TRUE(Near(red->r, 220) && Near(red->g, 30) && Near(red->b, 40));
}

TEST(DominantColor, LargestVividAreaWins)
{
    IconImage image = Solid(Argb(255, 30, 90, 230)); // blue
    for (std::size_t i = 0; i < image.pixels.size() / 4; ++i)
    {
        image.pixels[i] = Argb(255, 230, 40, 30); // a quarter red
    }
    const auto colour = DominantColor(image);
    ASSERT_TRUE(colour.has_value());
    EXPECT_GT(colour->b, colour->r) << "blue covers more of the icon";
}

TEST(DominantColor, SaturatedBeatsDullOfSameArea)
{
    IconImage image = Solid(Argb(255, 150, 120, 110)); // dull brownish (low saturation)
    for (std::size_t i = 0; i < image.pixels.size() / 2; ++i)
    {
        image.pixels[i] = Argb(255, 0, 200, 80); // vivid green
    }
    const auto colour = DominantColor(image);
    ASSERT_TRUE(colour.has_value());
    EXPECT_GT(colour->g, colour->r);
}

TEST(DominantColor, GreyBlackWhiteAndTransparentHaveNone)
{
    EXPECT_FALSE(DominantColor(Solid(Argb(255, 128, 128, 128))).has_value());
    EXPECT_FALSE(DominantColor(Solid(Argb(255, 0, 0, 0))).has_value());
    EXPECT_FALSE(DominantColor(Solid(Argb(255, 255, 255, 255))).has_value());
    EXPECT_FALSE(DominantColor(Solid(Argb(0, 255, 0, 0))).has_value()) << "fully transparent";
    EXPECT_FALSE(DominantColor(IconImage{}).has_value());
}

TEST(DominantColor, AFewStrayPixelsDontCount)
{
    IconImage image = Solid(Argb(255, 200, 200, 200));
    image.pixels[0] = Argb(255, 255, 0, 0);
    EXPECT_FALSE(DominantColor(image).has_value());
}

// ---- IconCache ----------------------------------------------------------------------------

TEST(IconCache, GetPutAndEvictLeastRecentlyUsed)
{
    IconCache cache(2);
    auto a = std::make_shared<AppIcon>();
    auto b = std::make_shared<AppIcon>();
    auto c = std::make_shared<AppIcon>();
    EXPECT_EQ(cache.Get(L"a"), nullptr);
    cache.Put(L"a", a);
    cache.Put(L"b", b);
    EXPECT_EQ(cache.Get(L"a"), a); // a is now most recent
    cache.Put(L"c", c);            // evicts b
    EXPECT_EQ(cache.Size(), 2u);
    EXPECT_EQ(cache.Get(L"b"), nullptr);
    EXPECT_EQ(cache.Get(L"a"), a);
    EXPECT_EQ(cache.Get(L"c"), c);
}

TEST(IconCache, PutReplacesExistingKey)
{
    IconCache cache(4);
    auto first  = std::make_shared<AppIcon>();
    auto second = std::make_shared<AppIcon>();
    cache.Put(L"k", first);
    cache.Put(L"k", second);
    EXPECT_EQ(cache.Size(), 1u);
    EXPECT_EQ(cache.Get(L"k"), second);
    cache.Clear();
    EXPECT_EQ(cache.Size(), 0u);
}

// ---- Win32 conversion ---------------------------------------------------------------------

TEST(IconToImage, RecoversColourAndAlpha)
{
    // 16x16 icon: left half opaque red, right half fully transparent.
    constexpr int size = 16;
    std::vector<std::uint32_t> pixels(size * size);
    for (int y = 0; y < size; ++y)
    {
        for (int x = 0; x < size; ++x)
        {
            pixels[y * size + x] = x < size / 2 ? Argb(255, 200, 20, 20) : 0;
        }
    }
    BITMAPV5HEADER header{};
    header.bV5Size        = sizeof(header);
    header.bV5Width       = size;
    header.bV5Height      = -size;
    header.bV5Planes      = 1;
    header.bV5BitCount    = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask     = 0x00FF0000;
    header.bV5GreenMask   = 0x0000FF00;
    header.bV5BlueMask    = 0x000000FF;
    header.bV5AlphaMask   = 0xFF000000;
    HDC dc                = GetDC(nullptr);
    void* bits            = nullptr;
    HBITMAP colour = CreateDIBSection(dc, reinterpret_cast<BITMAPINFO*>(&header), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, dc);
    ASSERT_NE(colour, nullptr);
    std::memcpy(bits, pixels.data(), pixels.size() * sizeof(std::uint32_t));
    HBITMAP mask = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO info{TRUE, 0, 0, mask, colour};
    HICON icon = CreateIconIndirect(&info);
    DeleteObject(colour);
    DeleteObject(mask);
    ASSERT_NE(icon, nullptr);

    const auto image = IconToImage(icon, size);
    DestroyIcon(icon);
    ASSERT_TRUE(image.has_value());
    ASSERT_EQ(image->width, size);
    const std::uint32_t left  = image->At(2, 8);
    const std::uint32_t right = image->At(13, 8);
    EXPECT_EQ(left >> 24, 255u);
    EXPECT_TRUE(Near(static_cast<int>((left >> 16) & 0xFF), 200));
    EXPECT_EQ(right >> 24, 0u) << "transparent half stays transparent";
}

TEST(LoadShellIcon, LoadsAnIconForAnExecutable)
{
    wchar_t windows[MAX_PATH];
    GetWindowsDirectoryW(windows, MAX_PATH);
    const std::wstring explorer = std::wstring(windows) + L"\\explorer.exe";
    const auto image            = LoadShellIcon(explorer, false, 32);
    ASSERT_TRUE(image.has_value());
    EXPECT_GE(image->width, 32);
    EXPECT_FALSE(image->Empty());
    bool anyOpaque = false;
    for (auto p : image->pixels)
    {
        anyOpaque |= (p >> 24) > 0;
    }
    EXPECT_TRUE(anyOpaque);
}

TEST(StraightenAlpha, LeavesAStraightIconAlone)
{
    // Opaque blue with a soft edge in the same blue: brightening the edge draws a pale rim.
    IconImage icon    = Solid(Argb(255, 20, 90, 200));
    icon.pixels[0]    = Argb(60, 20, 90, 200);
    icon.pixels[1]    = Argb(0, 0, 0, 0);
    const auto before = icon.pixels;
    StraightenAlpha(icon);
    EXPECT_EQ(icon.pixels, before);
}

TEST(StraightenAlpha, DividesAPremultipliedIcon)
{
    IconImage icon = Solid(Argb(255, 20, 90, 200));
    icon.pixels[0] = Argb(128, 10, 45, 100); // half of the same blue
    icon.pixels[1] = 0;
    StraightenAlpha(icon);
    EXPECT_EQ(icon.pixels[0] >> 24, 128u);
    EXPECT_TRUE(Near(static_cast<int>(icon.pixels[0] & 0xFF), 200, 2));
    EXPECT_EQ(icon.pixels[1], 0u);
    EXPECT_EQ(icon.pixels[2], Argb(255, 20, 90, 200));
}

TEST(LoadShellIcon, UnknownTargetsReturnNothing)
{
    EXPECT_FALSE(LoadShellIcon(L"", false, 32).has_value());
    EXPECT_FALSE(LoadShellIcon(L"Z:\\definitely\\missing.exe", false, 32).has_value());
}

// ---- IconQueue ----------------------------------------------------------------------------

namespace
{
    WindowInfo FromExe(const wchar_t* exe)
    {
        WindowInfo window;
        window.exePath = exe;
        return window;
    }
}

TEST(IconQueue, HandsOutEachIconOnce)
{
    IconQueue queue;
    EXPECT_TRUE(queue.Add(FromExe(L"C:\\a.exe")));
    EXPECT_TRUE(queue.Add(FromExe(L"C:\\a.exe"))) << "already waiting";
    EXPECT_TRUE(queue.Add(FromExe(L"C:\\b.exe")));
    EXPECT_EQ(queue.Take()->exePath, L"C:\\a.exe");
    EXPECT_EQ(queue.Take()->exePath, L"C:\\b.exe");
    EXPECT_TRUE(queue.Empty());
    EXPECT_FALSE(queue.Take().has_value());
}

// The switcher asks for every missing icon again after each load, so an icon that can't be loaded
// (an uninstalled app in the recently closed windows) used to keep the engine busy for as long as
// the switcher was open.
TEST(IconQueue, AFailedIconIsNotQueuedAgainUntilRetried)
{
    IconQueue queue;
    const auto gone = FromExe(L"C:\\nowhere\\gone.exe");
    ASSERT_TRUE(queue.Add(gone));
    queue.Failed(*queue.Take());
    EXPECT_FALSE(queue.Add(gone));
    EXPECT_TRUE(queue.Empty());
    queue.RetryFailed();
    EXPECT_TRUE(queue.Add(gone));
}

TEST(IconQueue, WindowsWithoutAKeyAreNotQueued)
{
    IconQueue queue;
    EXPECT_FALSE(queue.Add(WindowInfo{}));
    EXPECT_TRUE(queue.Empty());
}
