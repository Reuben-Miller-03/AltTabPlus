#include <gtest/gtest.h>

#include <map>
#include <vector>

#include "AltTabPlus.Thumbnails/Thumbnails.h"

using namespace AltTabPlus::Thumbnails;

namespace
{
    HWND Window(std::uintptr_t n)
    {
        return reinterpret_cast<HWND>(n * 16);
    }

    class FakeDwm : public IDwmThumbnailApi
    {
    public:
        std::map<HWND, PixelSize> sizes; // windows that can be thumbnailed
        std::map<HTHUMBNAIL, HWND> registered;
        std::map<HWND, Placement> shown;
        int registrations = 0;
        int updates       = 0;

        HTHUMBNAIL Register(HWND, HWND source) override
        {
            if (!sizes.count(source))
                return nullptr;
            auto thumbnail        = reinterpret_cast<HTHUMBNAIL>(static_cast<std::uintptr_t>(++registrations));
            registered[thumbnail] = source;
            return thumbnail;
        }
        void Unregister(HTHUMBNAIL thumbnail) override
        {
            shown.erase(registered.at(thumbnail));
            registered.erase(thumbnail);
        }
        std::optional<PixelSize> SourceSize(HTHUMBNAIL thumbnail) override
        {
            return sizes.at(registered.at(thumbnail));
        }
        bool Show(HTHUMBNAIL thumbnail, const Placement& placement) override
        {
            ++updates;
            shown[registered.at(thumbnail)] = placement;
            return true;
        }
    };

    const PixelRect kViewport{0, 0, 1000, 600};
}

TEST(Thumbnails, FitLetterboxesAndNeverUpscales)
{
    // A wide window in a square area: full width, centred vertically.
    EXPECT_EQ(Fit({1600, 900}, {0, 0, 400, 400}), (PixelRect{0, 87, 400, 312}));
    // A tall window: full height, centred horizontally.
    EXPECT_EQ(Fit({500, 1000}, {100, 100, 500, 300}), (PixelRect{250, 100, 350, 300}));
    // A small window stays its own size.
    EXPECT_EQ(Fit({200, 100}, {0, 0, 1000, 1000}), (PixelRect{400, 450, 600, 550}));
    EXPECT_EQ(Fit({200, 100}, {0, 0, 1000, 1000}, 2.0).Width(), 400) << "unless upscaling is allowed";
    EXPECT_TRUE(Fit({0, 0}, {0, 0, 100, 100}).Empty());
}

TEST(Thumbnails, ClipCropsTheSourceToTheViewport)
{
    // 400x200 thumbnail of an 800x400 window, its top half scrolled off.
    const auto placement = Clip({0, -100, 400, 100}, {800, 400}, {0, 0, 1000, 600});
    ASSERT_TRUE(placement);
    EXPECT_EQ(placement->destination, (PixelRect{0, 0, 400, 100}));
    EXPECT_EQ(placement->source, (PixelRect{0, 200, 800, 400}));
    EXPECT_FALSE(Clip({0, -300, 400, -100}, {800, 400}, kViewport)) << "entirely hidden";
    const auto whole = Clip({10, 10, 410, 210}, {800, 400}, kViewport);
    ASSERT_TRUE(whole);
    EXPECT_EQ(whole->source, (PixelRect{0, 0, 800, 400}));
}

TEST(Thumbnails, RegistersVisibleWindowsAndUpdatesOnlyOnChange)
{
    FakeDwm dwm;
    dwm.sizes = {{Window(1), {1600, 900}}, {Window(2), {800, 600}}};
    ThumbnailManager manager(dwm, Window(99));

    std::vector<ThumbnailRequest> requests = {{Window(1), 0, {0, 0, 320, 180}, kViewport},
                                              {Window(2), 0, {340, 0, 660, 180}, kViewport}};
    manager.Update(requests, 30);
    EXPECT_EQ(manager.LiveCount(), 2u);
    EXPECT_EQ(dwm.shown.at(Window(1)).destination, (PixelRect{0, 0, 320, 180}));
    EXPECT_EQ(dwm.updates, 2);

    manager.Update(requests, 30);
    EXPECT_EQ(dwm.updates, 2) << "nothing moved: no DWM calls";
    EXPECT_EQ(dwm.registrations, 2) << "no re-registration";

    requests[0].area = {0, 200, 320, 380};
    manager.Update(requests, 30);
    EXPECT_EQ(dwm.updates, 3);
    EXPECT_EQ(dwm.shown.at(Window(1)).destination.top, 200);
}

TEST(Thumbnails, DropsWindowsThatLeaveOrScrollAway)
{
    FakeDwm dwm;
    dwm.sizes = {{Window(1), {800, 600}}, {Window(2), {800, 600}}};
    ThumbnailManager manager(dwm, Window(99));
    manager.Update(std::vector<ThumbnailRequest>{{Window(1), 0, {0, 0, 200, 150}, kViewport},
                                                 {Window(2), 0, {0, 200, 200, 350}, kViewport}},
                   30);
    ASSERT_EQ(manager.LiveCount(), 2u);

    // Window 2 scrolled out of view, window 1 removed from the list.
    manager.Update(std::vector<ThumbnailRequest>{{Window(2), 0, {0, 700, 200, 850}, kViewport}}, 30);
    EXPECT_EQ(manager.LiveCount(), 0u);
    EXPECT_TRUE(dwm.registered.empty());
}

TEST(Thumbnails, MaxLiveIsAPerformanceGuard)
{
    FakeDwm dwm;
    std::vector<ThumbnailRequest> requests;
    for (std::uintptr_t i = 1; i <= 10; ++i)
    {
        dwm.sizes[Window(i)] = {800, 600};
        requests.push_back({Window(i), 0, {static_cast<int>(i) * 10, 0, static_cast<int>(i) * 10 + 8, 6}, kViewport});
    }
    ThumbnailManager manager(dwm, Window(99));
    manager.Update(requests, 4);
    EXPECT_EQ(manager.LiveCount(), 4u);
    EXPECT_TRUE(manager.IsLive(Window(1)));
    EXPECT_FALSE(manager.IsLive(Window(5)));
}

TEST(Thumbnails, WindowsThatCantBeThumbnailedAreSkipped)
{
    FakeDwm dwm; // knows no windows: every registration fails
    ThumbnailManager manager(dwm, Window(99));
    manager.Update(std::vector<ThumbnailRequest>{{Window(7), 0, {0, 0, 100, 100}, kViewport}}, 30);
    EXPECT_EQ(manager.LiveCount(), 0u);
}

TEST(Thumbnails, ClearAndDestructionUnregisterEverything)
{
    FakeDwm dwm;
    dwm.sizes = {{Window(1), {800, 600}}};
    {
        ThumbnailManager manager(dwm, Window(99));
        manager.Update(std::vector<ThumbnailRequest>{{Window(1), 0, {0, 0, 100, 100}, kViewport}}, 30);
        manager.Clear();
        EXPECT_TRUE(dwm.registered.empty());
        manager.Update(std::vector<ThumbnailRequest>{{Window(1), 0, {0, 0, 100, 100}, kViewport}}, 30);
    }
    EXPECT_TRUE(dwm.registered.empty());
}

TEST(Thumbnails, FadeInTogether)
{
    FakeDwm dwm;
    dwm.sizes = {{Window(1), {800, 600}}, {Window(2), {800, 600}}};
    ThumbnailManager manager(dwm, Window(99));
    const std::vector<ThumbnailRequest> one{{Window(1), 0, {0, 0, 100, 100}, kViewport}};
    const std::vector<ThumbnailRequest> both{{Window(1), 0, {0, 0, 100, 100}, kViewport},
                                             {Window(2), 0, {200, 0, 300, 100}, kViewport}};
    manager.SetOpacity(0);
    manager.Update(one, 30);
    EXPECT_EQ(dwm.shown.at(Window(1)).opacity, 0);
    manager.SetOpacity(128);
    EXPECT_EQ(dwm.shown.at(Window(1)).opacity, 128);
    manager.Update(both, 30);
    EXPECT_EQ(dwm.shown.at(Window(2)).opacity, 128) << "one that arrives meanwhile";
    manager.SetOpacity(255);
    const int updates = dwm.updates;
    manager.SetOpacity(255);
    manager.Update(both, 30);
    EXPECT_EQ(dwm.updates, updates) << "nothing changed";
}

TEST(Thumbnails, SameWindowTwiceUsesSlots)
{
    FakeDwm dwm;
    dwm.sizes = {{Window(1), {800, 600}}};
    ThumbnailManager manager(dwm, Window(99));
    manager.Update(std::vector<ThumbnailRequest>{{Window(1), 0, {0, 400, 80, 460}, kViewport},
                                                 {Window(1), 1, {0, 0, 800, 380}, kViewport}},
                   30);
    EXPECT_EQ(manager.LiveCount(), 2u);
    EXPECT_TRUE(manager.IsLive(Window(1), 0));
    EXPECT_TRUE(manager.IsLive(Window(1), 1));
}
