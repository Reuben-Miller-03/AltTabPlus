#include <Windows.h>

#include <objbase.h>

#include <gtest/gtest.h>

#include <atomic>
#include <map>
#include <mutex>

#include "AltTabPlus.Thumbnails/WindowSnapshots.h"

using namespace AltTabPlus::Thumbnails;

namespace
{
    HWND Fake(std::uintptr_t n)
    {
        return reinterpret_cast<HWND>(n);
    }

    std::shared_ptr<const SnapshotImage> Picture(int width, int height, std::uint8_t shade = 0)
    {
        auto image    = std::make_shared<SnapshotImage>();
        image->width  = width;
        image->height = height;
        image->bgra.assign(static_cast<std::size_t>(width) * height * 4, shade);
        return image;
    }

    // Hands out a picture whose shade is how many captures it has made; windows in `fail` fail.
    class FakeCapturer final : public ISnapshotCapturer
    {
    public:
        std::shared_ptr<const SnapshotImage> Capture(HWND window, int maxEdge, SnapshotImage* full) override
        {
            std::lock_guard lock(mutex);
            ++calls[window];
            lastMaxEdge = maxEdge;
            if (full)
                *full = *Picture(8, 4);
            if (fail.contains(window))
                return nullptr;
            return Picture(4, 2, static_cast<std::uint8_t>(++total));
        }
        std::mutex mutex;
        std::map<HWND, int> calls;
        std::map<HWND, bool> fail;
        int total       = 0;
        int lastMaxEdge = 0;
    };
}

TEST(SnapshotDownscale, AveragesBlocksAndKeepsTheAspectRatio)
{
    // 4×2 picture: left half black, right half white, in rows with padding.
    const int pitch = 4 * 4 + 8;
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(pitch) * 2, 7);
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 4; ++x)
            for (int c = 0; c < 4; ++c)
                pixels[static_cast<std::size_t>(y) * pitch + x * 4 + c] = x < 2 ? 0 : 255;
    const auto half = Downscale(pixels.data(), 4, 2, pitch, 2);
    ASSERT_EQ(half.width, 2);
    ASSERT_EQ(half.height, 1);
    EXPECT_EQ(half.bgra[0], 0);
    EXPECT_EQ(half.bgra[4], 255);
    EXPECT_EQ(half.sourceWidth, 4);
    EXPECT_EQ(half.sourceHeight, 2);

    const auto same = Downscale(pixels.data(), 4, 2, pitch, 100);
    EXPECT_EQ(same.width, 4) << "never enlarges";
    EXPECT_EQ(same.height, 2);
    EXPECT_EQ(same.bgra.size(), 4u * 2 * 4);

    const auto tall = Downscale(pixels.data(), 4, 2, pitch, 1);
    EXPECT_EQ(tall.width, 1);
    EXPECT_EQ(tall.height, 1) << "at least one pixel each way";
    EXPECT_EQ(tall.bgra[0], 128);

    EXPECT_TRUE(Downscale(nullptr, 4, 2, pitch, 2).bgra.empty());
    EXPECT_TRUE(Downscale(pixels.data(), 0, 2, pitch, 2).bgra.empty());
}

TEST(SnapshotAlpha, KeepsRoundedCornersButRescuesAppsWithoutAlpha)
{
    // 10 pixels, one transparent corner: a real window shape, left alone.
    SnapshotImage shaped;
    shaped.bgra.assign(10 * 4, 200);
    shaped.bgra[3] = 0;
    MakeOpaqueIfAlphaIsMissing(shaped);
    EXPECT_EQ(shaped.bgra[3], 0);

    // Alpha 0 almost everywhere: an app that doesn't fill alpha; made opaque.
    SnapshotImage missing;
    missing.bgra.assign(10 * 4, 90);
    for (std::size_t i = 3; i < missing.bgra.size(); i += 4)
        missing.bgra[i] = 0;
    MakeOpaqueIfAlphaIsMissing(missing);
    for (std::size_t i = 3; i < missing.bgra.size(); i += 4)
        EXPECT_EQ(missing.bgra[i], 255);
    EXPECT_EQ(missing.bgra[0], 90) << "colours kept";

    SnapshotImage empty;
    MakeOpaqueIfAlphaIsMissing(empty);
    EXPECT_TRUE(empty.bgra.empty());
}

TEST(SnapshotStore, KeepsTheMostRecentWindows)
{
    SnapshotStore store(2);
    store.Put(Fake(1), Picture(2, 2));
    store.Put(Fake(2), Picture(2, 2));
    store.Put(Fake(1), Picture(2, 2)); // 1 is newest again
    store.Put(Fake(3), Picture(2, 2)); // 2 goes
    EXPECT_TRUE(store.Get(Fake(1)));
    EXPECT_FALSE(store.Get(Fake(2)));
    EXPECT_TRUE(store.Get(Fake(3)));
    EXPECT_EQ(store.Size(), 2u);
    EXPECT_EQ(store.Bytes(), 2u * 2 * 2 * 4);

    store.Forget(Fake(1));
    EXPECT_FALSE(store.Get(Fake(1)));
    store.Put(Fake(4), nullptr);
    EXPECT_FALSE(store.Get(Fake(4))) << "no picture, no entry";
    store.Clear();
    EXPECT_EQ(store.Size(), 0u);
}

TEST(WindowSnapshots, CapturesOnTheirOwnThreadAndKeepsTheLastGoodPicture)
{
    auto capturer = std::make_unique<FakeCapturer>();
    auto& fake    = *capturer;
    WindowSnapshots snapshots(std::move(capturer), {.capacity = 8, .maxEdge = 320});
    snapshots.Request(Fake(1));
    snapshots.Flush();
    const auto first = snapshots.Get(Fake(1));
    ASSERT_TRUE(first);
    EXPECT_EQ(fake.lastMaxEdge, 320);

    // Minimised now: the capture fails, the earlier picture stays.
    {
        std::lock_guard lock(fake.mutex);
        fake.fail[Fake(1)] = true;
    }
    snapshots.Request(Fake(1));
    snapshots.Flush();
    EXPECT_EQ(snapshots.Get(Fake(1)), first);

    snapshots.Forget(Fake(1));
    EXPECT_FALSE(snapshots.Get(Fake(1)));

    snapshots.Request(Fake(2));
    snapshots.Request(nullptr);
    snapshots.Flush();
    EXPECT_TRUE(snapshots.Get(Fake(2)));
    snapshots.Clear();
    EXPECT_FALSE(snapshots.Get(Fake(2)));

    snapshots.Request(Fake(3));
    snapshots.Flush();
    snapshots.SetEnabled(false);
    EXPECT_FALSE(snapshots.Get(Fake(3))) << "turning it off drops every picture";
    snapshots.Request(Fake(4));
    snapshots.Flush();
    EXPECT_FALSE(snapshots.Get(Fake(4)));
    snapshots.SetEnabled(true);
    snapshots.Request(Fake(4));
    snapshots.Flush();
    EXPECT_TRUE(snapshots.Get(Fake(4)));
}

TEST(WindowSnapshots, SaysWhenAPictureArrivesAndTakesTheSizeAskedFor)
{
    auto capturer = std::make_unique<FakeCapturer>();
    auto& fake    = *capturer;
    WindowSnapshots snapshots(std::move(capturer), {.capacity = 8, .maxEdge = 320});
    std::atomic<int> arrived{0};
    snapshots.SetArrived([&] { ++arrived; });
    snapshots.SetMaxEdge(640);
    snapshots.Request(Fake(1));
    snapshots.Flush();
    EXPECT_EQ(fake.lastMaxEdge, 640);
    EXPECT_EQ(arrived, 1);
    {
        std::lock_guard lock(fake.mutex);
        fake.fail[Fake(2)] = true;
    }
    snapshots.Request(Fake(2));
    snapshots.Flush();
    EXPECT_EQ(arrived, 1) << "nothing new to draw";
    snapshots.SetArrived(nullptr);
    snapshots.Request(Fake(3));
    snapshots.Flush();
    EXPECT_EQ(arrived, 1);
}

TEST(WindowSnapshots, ReadsTextOnlyWhenAsked)
{
    class Reader final : public ITextReader
    {
    public:
        std::wstring Read(const SnapshotImage& image) override { return L"width " + std::to_wstring(image.width); }
    };
    WindowSnapshots snapshots(std::make_unique<FakeCapturer>(), {});
    const HWND window = reinterpret_cast<HWND>(std::uintptr_t{1});
    std::mutex mutex;
    std::vector<std::wstring> texts;
    const auto sink = [&](HWND, std::wstring text)
    {
        std::lock_guard lock(mutex);
        texts.push_back(std::move(text));
    };
    snapshots.Request(window);
    snapshots.Flush();
    EXPECT_TRUE(texts.empty());
    snapshots.SetEnabled(false); // pictures off, text on: still captured, not kept
    snapshots.SetTextReader(std::make_unique<Reader>(), sink);
    snapshots.Request(window);
    snapshots.Flush();
    EXPECT_EQ(texts, std::vector<std::wstring>{L"width 8"});
    EXPECT_FALSE(snapshots.Get(window));
    snapshots.SetTextReader(nullptr, nullptr);
    snapshots.Request(window);
    snapshots.Flush();
    EXPECT_EQ(texts.size(), 1u);
}

// Windows' real text recognition on a picture drawn here.
TEST(TextReader, ReadsAPicture)
{
    constexpr int kWidth = 700, kHeight = 120;
    BITMAPINFO info{};
    info.bmiHeader.biSize     = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth    = kWidth;
    info.bmiHeader.biHeight   = -kHeight;
    info.bmiHeader.biPlanes   = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits                = nullptr;
    const HDC dc              = CreateCompatibleDC(nullptr);
    const HBITMAP bitmap      = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    const HGDIOBJ oldBitmap   = SelectObject(dc, bitmap);
    const HFONT font          = CreateFontW(-24, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0,
                                            CLEARTYPE_QUALITY, 0, L"Segoe UI");
    const HGDIOBJ oldFont     = SelectObject(dc, font);
    RECT area{0, 0, kWidth, kHeight};
    FillRect(dc, &area, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
    TextOutW(dc, 20, 30, L"Quarterly budget review", 23);
    GdiFlush();
    SnapshotImage image;
    image.width  = kWidth;
    image.height = kHeight;
    image.bgra.assign(static_cast<std::uint8_t*>(bits), static_cast<std::uint8_t*>(bits) + kWidth * kHeight * 4);
    SelectObject(dc, oldFont);
    SelectObject(dc, oldBitmap);
    DeleteObject(font);
    DeleteObject(bitmap);
    DeleteDC(dc);

    std::wstring text;
    std::thread(
        [&]
        {
            const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            text              = MakeOcrTextReader()->Read(image);
            if (SUCCEEDED(com))
                CoUninitialize();
        })
        .join();
    if (text.empty())
        GTEST_SKIP() << "no Windows language with text recognition here";
    EXPECT_NE(text.find(L"budget"), std::wstring::npos) << "read something else";
}

TEST(WindowSnapshots, ABurstOfRequestsCapturesEachWindowOnce)
{
    // A capturer that blocks until released, so requests pile up behind the first.
    class Gate final : public ISnapshotCapturer
    {
    public:
        std::shared_ptr<const SnapshotImage> Capture(HWND window, int, SnapshotImage*) override
        {
            std::unique_lock lock(mutex);
            started = true;
            changed.notify_all();
            changed.wait(lock, [this] { return open; });
            ++calls[window];
            return Picture(1, 1);
        }
        std::mutex mutex;
        std::condition_variable changed;
        bool started = false, open = false;
        std::map<HWND, int> calls;
    };
    auto capturer = std::make_unique<Gate>();
    auto& gate    = *capturer;
    WindowSnapshots snapshots(std::move(capturer), {});
    snapshots.Request(Fake(100));
    {
        std::unique_lock lock(gate.mutex);
        gate.changed.wait(lock, [&] { return gate.started; });
    }
    for (int round = 0; round < 3; ++round)
        for (std::uintptr_t w = 1; w <= 5; ++w)
            snapshots.Request(Fake(w));
    {
        std::lock_guard lock(gate.mutex);
        gate.open = true;
    }
    gate.changed.notify_all();
    snapshots.Flush();
    std::lock_guard lock(gate.mutex);
    for (std::uintptr_t w = 1; w <= 5; ++w)
        EXPECT_EQ(gate.calls[Fake(w)], 1) << w;
}

// Real capture (an integration test; needs an unlocked desktop and a GPU or WARP).
namespace
{
    LRESULT CALLBACK SolidProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        if (message == WM_PAINT)
        {
            PAINTSTRUCT paint;
            const HDC dc = BeginPaint(hwnd, &paint);
            RECT client;
            GetClientRect(hwnd, &client);
            const HBRUSH red = CreateSolidBrush(RGB(220, 30, 40));
            FillRect(dc, &client, red);
            DeleteObject(red);
            EndPaint(hwnd, &paint);
            return 0;
        }
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    class WindowSnapshotsIntegration : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            // The capturer's objects live in the multithreaded apartment; keep it up between the
            // short-lived worker threads (the app's capture thread lives as long as the app).
            ASSERT_HRESULT_SUCCEEDED(CoIncrementMTAUsage(&m_mta));
            WNDCLASSEXW windowClass{};
            windowClass.cbSize        = sizeof(windowClass);
            windowClass.lpfnWndProc   = SolidProc;
            windowClass.hInstance     = GetModuleHandleW(nullptr);
            windowClass.lpszClassName = L"AltTabPlus.SnapshotTestWindow";
            RegisterClassExW(&windowClass);
            hwnd = CreateWindowExW(0, windowClass.lpszClassName, L"AltTabPlus snapshot test", WS_OVERLAPPEDWINDOW, 220,
                                   160, 640, 400, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
            ASSERT_NE(hwnd, nullptr);
            ShowWindow(hwnd, SW_SHOWNOACTIVATE);
            UpdateWindow(hwnd);
            Pump();
        }
        void TearDown() override
        {
            DestroyWindow(hwnd);
            if (m_mta)
                CoDecrementMTAUsage(m_mta);
        }
        static void Pump()
        {
            for (int i = 0; i < 20; ++i)
            {
                MSG msg;
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
                    DispatchMessageW(&msg);
                Sleep(10);
            }
        }
        // The capture runs on another thread while this one keeps painting.
        std::shared_ptr<const SnapshotImage> CaptureWhilePumping(ISnapshotCapturer& capturer, int maxEdge)
        {
            std::shared_ptr<const SnapshotImage> image;
            std::atomic<bool> done{false};
            std::thread worker(
                [&]
                {
                    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                    image = capturer.Capture(hwnd, maxEdge, nullptr);
                    CoUninitialize();
                    done = true;
                });
            while (!done)
            {
                MSG msg;
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
                    DispatchMessageW(&msg);
                Sleep(5);
            }
            worker.join();
            return image;
        }
        HWND hwnd                 = nullptr;
        CO_MTA_USAGE_COOKIE m_mta = nullptr;
    };
}

TEST_F(WindowSnapshotsIntegration, CapturesAWindowAndShrinksIt)
{
    const auto capturer = MakeGraphicsCaptureSnapshotter();
    const auto image    = CaptureWhilePumping(*capturer, 160);
    ASSERT_TRUE(image) << "Windows.Graphics.Capture gave no frame";
    EXPECT_EQ(std::max(image->width, image->height), 160);
    EXPECT_NEAR(static_cast<double>(image->width) / image->height, 640.0 / 400.0, 0.1);
    // The middle is the client area's red.
    const auto* middle =
        &image->bgra[(static_cast<std::size_t>(image->height / 2) * image->width + image->width / 2) * 4];
    EXPECT_NEAR(middle[2], 220, 12);
    EXPECT_NEAR(middle[1], 30, 12);
    EXPECT_NEAR(middle[0], 40, 12);
    EXPECT_EQ(middle[3], 255);
}

TEST_F(WindowSnapshotsIntegration, AMinimisedWindowGivesNoPicture)
{
    ShowWindow(hwnd, SW_MINIMIZE);
    Pump();
    const auto capturer = MakeGraphicsCaptureSnapshotter();
    EXPECT_FALSE(CaptureWhilePumping(*capturer, 160));
    EXPECT_FALSE(capturer->Capture(nullptr, 160, nullptr));
}

TEST_F(WindowSnapshotsIntegration, AWarmCaptureIsQuick)
{
    auto capturer = MakeGraphicsCaptureSnapshotter();
    ASSERT_TRUE(CaptureWhilePumping(*capturer, 480)); // device creation, once
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 5; ++i)
        ASSERT_TRUE(CaptureWhilePumping(*capturer, 480));
    const auto each = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 5;
    std::printf("  warm capture: %.1f ms each\n", each);
    // Off the engine and UI threads, but a switch can come every few hundred ms.
    EXPECT_LT(each, 150.0);
}

TEST_F(WindowSnapshotsIntegration, AppsThatRefuseCaptureKeepTheirIcon)
{
    ASSERT_TRUE(SetWindowDisplayAffinity(hwnd, WDA_MONITOR));
    Pump();
    auto capturer = MakeGraphicsCaptureSnapshotter();
    EXPECT_FALSE(CaptureWhilePumping(*capturer, 160));
    SetWindowDisplayAffinity(hwnd, WDA_NONE);
}
