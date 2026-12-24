#include <gtest/gtest.h>

#include <Windows.h>
#include <dwmapi.h>

#include <cstdint>
#include <cstdlib>
#include <vector>

#include "AltTabPlus.Engine/WindowActions.h"

using namespace AltTabPlus::Engine;

namespace
{
    bool Inside(const RECT& inner, const RECT& outer)
    {
        return inner.left >= outer.left && inner.top >= outer.top && inner.right <= outer.right &&
               inner.bottom <= outer.bottom;
    }

    // Laptop on the left, big monitor in the middle, portrait monitor on the right.
    const RECT kLaptop   = {0, 0, 1920, 1040};
    const RECT kBig      = {1920, 0, 4480, 1400};
    const RECT kPortrait = {4480, -200, 5560, 1720};
}

TEST(MonitorOrder, LeftToRightThenTopToBottom)
{
    const std::vector<RECT> monitors = {kPortrait, kLaptop, kBig};
    EXPECT_EQ(MonitorOrder(monitors), (std::vector<std::size_t>{1, 2, 0}));

    const std::vector<RECT> stacked = {{0, 1080, 1920, 2160}, {0, 0, 1920, 1080}};
    EXPECT_EQ(MonitorOrder(stacked), (std::vector<std::size_t>{1, 0}));
}

TEST(AdjacentMonitor, WrapsAround)
{
    const std::vector<RECT> monitors = {kPortrait, kLaptop, kBig}; // order: laptop(1), big(2), portrait(0)
    EXPECT_EQ(AdjacentMonitor(monitors, 1, MonitorDirection::Next), 2u);
    EXPECT_EQ(AdjacentMonitor(monitors, 2, MonitorDirection::Next), 0u);
    EXPECT_EQ(AdjacentMonitor(monitors, 0, MonitorDirection::Next), 1u) << "wraps";
    EXPECT_EQ(AdjacentMonitor(monitors, 1, MonitorDirection::Previous), 0u) << "wraps backwards";
    EXPECT_FALSE(AdjacentMonitor({kLaptop}, 0, MonitorDirection::Next).has_value());
    EXPECT_FALSE(AdjacentMonitor(monitors, 9, MonitorDirection::Next).has_value());
}

TEST(MoveRectToWorkArea, KeepsSizeAndRelativePosition)
{
    const RECT window = {100, 100, 900, 700}; // 800x600, upper-left area of the laptop
    const RECT moved  = MoveRectToWorkArea(window, kLaptop, kBig);
    EXPECT_EQ(moved.right - moved.left, 800);
    EXPECT_EQ(moved.bottom - moved.top, 600);
    EXPECT_TRUE(Inside(moved, kBig));
    EXPECT_LT(moved.left - kBig.left, (kBig.right - kBig.left) / 2) << "still in the left half";
}

TEST(MoveRectToWorkArea, CentredStaysCentred)
{
    const RECT window  = {460, 220, 1460, 820}; // centred on the laptop
    const RECT moved   = MoveRectToWorkArea(window, kLaptop, kBig);
    const LONG centreX = (moved.left + moved.right) / 2;
    EXPECT_NEAR(centreX, (kBig.left + kBig.right) / 2, 2);
}

TEST(MoveRectToWorkArea, ShrinksToFitSmallerMonitor)
{
    const RECT window = {1920, 0, 4480, 1400}; // fills the big monitor
    const RECT moved  = MoveRectToWorkArea(window, kBig, kLaptop);
    EXPECT_EQ(moved.right - moved.left, 1920);
    EXPECT_EQ(moved.bottom - moved.top, 1040);
    EXPECT_TRUE(Inside(moved, kLaptop));
}

TEST(MoveRectToWorkArea, WindowHanginOffTheEdgeEndsUpInside)
{
    const RECT window = {1700, 900, 2300, 1300}; // partly off the laptop's bottom-right
    const RECT moved  = MoveRectToWorkArea(window, kLaptop, kPortrait);
    EXPECT_TRUE(Inside(moved, kPortrait));
}

TEST(Win32WindowActions, RefusesToEndProtectedOrOwnProcesses)
{
    Win32WindowActions actions;
    EXPECT_FALSE(actions.TerminateProcess(0));
    EXPECT_FALSE(actions.TerminateProcess(4));
    EXPECT_FALSE(actions.TerminateProcess(GetCurrentProcessId()));
}

TEST(Win32WindowActions, MissingWindowsFailCleanly)
{
    Win32WindowActions actions;
    const HWND gone = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(0x7FFFFFF0));
    EXPECT_FALSE(actions.Minimize(gone));
    EXPECT_FALSE(actions.ToggleMaximize(gone));
    EXPECT_FALSE(actions.MoveToMonitor(gone, MonitorDirection::Next));
}

// ---- Placement -----------------------------------------------------------

namespace
{
    bool Same(const RECT& a, const RECT& b)
    {
        return EqualRect(&a, &b) != FALSE;
    }
    // Work areas: a 100 % laptop with the taskbar at the bottom, a 150 % 4K monitor above it with
    // the taskbar on the left, a 125 % portrait monitor to the left at negative coordinates.
    const RECT kLaptopWork   = {0, 0, 1920, 1032};
    const RECT k4kWork       = {-200 + 72, -2160, -200 + 3840, -2160 + 2160};
    const RECT kPortraitWork = {-1440, -700, 0, 1860 - 60};
}

TEST(SnapRect, HalvesTileTheWorkAreaExactly)
{
    for (const RECT& work : {kLaptopWork, k4kWork, kPortraitWork, RECT{0, 0, 1921, 1081}})
    {
        const RECT left  = SnapRect(SnapTarget::LeftHalf, work);
        const RECT right = SnapRect(SnapTarget::RightHalf, work);
        EXPECT_EQ(left.left, work.left);
        EXPECT_EQ(left.right, right.left) << "no gap, no overlap";
        EXPECT_EQ(right.right, work.right);
        EXPECT_EQ(left.top, work.top);
        EXPECT_EQ(left.bottom, work.bottom);
        const RECT top    = SnapRect(SnapTarget::TopHalf, work);
        const RECT bottom = SnapRect(SnapTarget::BottomHalf, work);
        EXPECT_EQ(top.bottom, bottom.top);
        EXPECT_EQ(top.top, work.top);
        EXPECT_EQ(bottom.bottom, work.bottom);
    }
}

TEST(SnapRect, QuartersMeetInTheMiddle)
{
    const RECT work = {-1440, -700, 0, 1800};
    const RECT tl   = SnapRect(SnapTarget::TopLeft, work);
    const RECT tr   = SnapRect(SnapTarget::TopRight, work);
    const RECT bl   = SnapRect(SnapTarget::BottomLeft, work);
    const RECT br   = SnapRect(SnapTarget::BottomRight, work);
    EXPECT_TRUE(Same(tl, RECT{-1440, -700, -720, 550}));
    EXPECT_TRUE(Same(br, RECT{-720, 550, 0, 1800}));
    EXPECT_EQ(tr.left, tl.right);
    EXPECT_EQ(bl.top, tl.bottom);
    for (const RECT& quarter : {tl, tr, bl, br})
        EXPECT_TRUE(Inside(quarter, work));
}

TEST(CentreRect, CentresAndShrinksToFit)
{
    EXPECT_TRUE(Same(CentreRect(RECT{5, 5, 805, 605}, kLaptopWork), RECT{560, 216, 1360, 816}));
    const RECT huge = CentreRect(RECT{0, 0, 5000, 3000}, kPortraitWork);
    EXPECT_TRUE(Same(huge, kPortraitWork));
    const RECT onNegative = CentreRect(RECT{0, 0, 400, 300}, k4kWork);
    EXPECT_TRUE(Inside(onNegative, k4kWork));
    EXPECT_EQ((onNegative.left + onNegative.right) / 2, (k4kWork.left + k4kWork.right) / 2);
}

TEST(FrameInsets, InvisibleBordersRoundTrip)
{
    // A window at 150 %: 11 px invisible borders on the left, right and bottom, none on top.
    const RECT window = {100, 100, 1122, 811};
    const RECT frame  = {111, 100, 1111, 800};
    const auto insets = InsetsOf(window, frame);
    EXPECT_EQ(insets, (FrameInsets{11, 0, 11, 11}));
    EXPECT_TRUE(Same(WindowRectFor(frame, insets), window));
    // Snapped to the left half, the visible frame touches the work area's edge.
    const RECT snapped = WindowRectFor(SnapRect(SnapTarget::LeftHalf, kLaptopWork), insets);
    EXPECT_EQ(snapped.left, -11);
    EXPECT_EQ(snapped.bottom, kLaptopWork.bottom + 11);
    EXPECT_EQ(InsetsOf(frame, window), FrameInsets{}) << "never negative";
}

TEST(ScaleRectToWorkArea, KeepsRelativePositionAndSize)
{
    // The left half of the laptop becomes the left half of the 4K monitor.
    const RECT half   = SnapRect(SnapTarget::LeftHalf, kLaptopWork);
    const RECT scaled = ScaleRectToWorkArea(half, kLaptopWork, k4kWork);
    EXPECT_TRUE(Same(scaled, SnapRect(SnapTarget::LeftHalf, k4kWork)));
    // And back again.
    EXPECT_TRUE(Same(ScaleRectToWorkArea(scaled, k4kWork, kLaptopWork), half));
    // Onto a portrait monitor at negative coordinates: inside, same proportions.
    const RECT window   = {480, 258, 1440, 774};
    const RECT portrait = ScaleRectToWorkArea(window, kLaptopWork, kPortraitWork);
    EXPECT_TRUE(Inside(portrait, kPortraitWork));
    EXPECT_NEAR(static_cast<double>(portrait.right - portrait.left) / (kPortraitWork.right - kPortraitWork.left), 0.5,
                0.01);
    EXPECT_NEAR(static_cast<double>(portrait.bottom - portrait.top) / (kPortraitWork.bottom - kPortraitWork.top), 0.5,
                0.01);
}

TEST(ScaleRectToWorkArea, WindowsHangingOffTheEdgeComeBackInside)
{
    const RECT window = {1700, 900, 2300, 1300}; // partly off the laptop
    EXPECT_TRUE(Inside(ScaleRectToWorkArea(window, kLaptopWork, k4kWork), k4kWork));
}

TEST(PlacementMemory, KeepsThePlacementBeforeARunOfCommands)
{
    PlacementMemory<int> memory;
    const HWND hwnd     = reinterpret_cast<HWND>(16);
    const RECT original = {0, 0, 800, 600};
    const RECT left     = {0, 0, 960, 1032};
    const RECT right    = {960, 0, 1920, 1032};
    memory.Note(hwnd, original, 1, left);
    memory.Note(hwnd, left, 2, right); // snapped again: still the original
    auto before = memory.Take(hwnd);
    ASSERT_TRUE(before);
    EXPECT_EQ(*before, 1);
    EXPECT_FALSE(memory.Take(hwnd)) << "used up";

    memory.Note(hwnd, original, 1, left);
    memory.Note(hwnd, RECT{50, 50, 500, 500}, 3, right); // moved by hand in between: a new run
    EXPECT_EQ(*memory.Take(hwnd), 3);
}

TEST(PlacementMemory, IsBounded)
{
    PlacementMemory<int> memory;
    for (int i = 1; i <= 100; ++i)
        memory.Note(reinterpret_cast<HWND>(static_cast<std::uintptr_t>(i) * 16), RECT{}, i, RECT{0, 0, i, i});
    int kept = 0;
    for (int i = 1; i <= 100; ++i)
        kept += memory.Take(reinterpret_cast<HWND>(static_cast<std::uintptr_t>(i) * 16)) ? 1 : 0;
    EXPECT_EQ(kept, static_cast<int>(PlacementMemory<int>::kCapacity));
}

// Real windows (integration tests): the visible frame lands exactly where the
// maths says, invisible borders and all.
namespace
{
    class WindowActionsIntegration : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            m_previous = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            WNDCLASSEXW windowClass{};
            windowClass.cbSize        = sizeof(windowClass);
            windowClass.lpfnWndProc   = DefWindowProcW;
            windowClass.hInstance     = GetModuleHandleW(nullptr);
            windowClass.lpszClassName = L"AltTabPlus.PlacementTestWindow";
            RegisterClassExW(&windowClass);
            hwnd = CreateWindowExW(0, windowClass.lpszClassName, L"AltTabPlus placement test", WS_OVERLAPPEDWINDOW, 200,
                                   150, 640, 480, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
            ASSERT_NE(hwnd, nullptr);
            ShowWindow(hwnd, SW_SHOWNOACTIVATE);
            Pump();
        }
        void TearDown() override
        {
            DestroyWindow(hwnd);
            if (m_previous)
                SetThreadDpiAwarenessContext(m_previous);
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
        RECT Frame() const
        {
            RECT frame{};
            DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &frame, sizeof(frame));
            return frame;
        }
        RECT Work() const
        {
            MONITORINFO info{sizeof(MONITORINFO)};
            GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info);
            return info.rcWork;
        }
        static void ExpectNear(const RECT& a, const RECT& b)
        {
            EXPECT_LE(std::abs(a.left - b.left), 2);
            EXPECT_LE(std::abs(a.top - b.top), 2);
            EXPECT_LE(std::abs(a.right - b.right), 2);
            EXPECT_LE(std::abs(a.bottom - b.bottom), 2);
        }

        HWND hwnd = nullptr;
        Win32WindowActions actions;

    private:
        DPI_AWARENESS_CONTEXT m_previous = nullptr;
    };
}

TEST_F(WindowActionsIntegration, SnapPutsTheVisibleFrameOnTheHalf)
{
    ASSERT_TRUE(actions.Snap(hwnd, SnapTarget::LeftHalf));
    Pump();
    ExpectNear(Frame(), SnapRect(SnapTarget::LeftHalf, Work()));
    ASSERT_TRUE(actions.Snap(hwnd, SnapTarget::BottomRight));
    Pump();
    ExpectNear(Frame(), SnapRect(SnapTarget::BottomRight, Work()));
}

TEST_F(WindowActionsIntegration, RestoreGoesBackToBeforeTheFirstSnap)
{
    RECT before{};
    GetWindowRect(hwnd, &before);
    ASSERT_TRUE(actions.Snap(hwnd, SnapTarget::RightHalf));
    Pump();
    ASSERT_TRUE(actions.Centre(hwnd));
    Pump();
    ASSERT_TRUE(actions.RestorePlacement(hwnd));
    Pump();
    RECT after{};
    GetWindowRect(hwnd, &after);
    ExpectNear(after, before);
    EXPECT_FALSE(actions.RestorePlacement(hwnd)) << "nothing left to restore";
}

TEST_F(WindowActionsIntegration, SnappingAMaximisedWindowRestoresIt)
{
    ShowWindow(hwnd, SW_MAXIMIZE);
    Pump();
    ASSERT_TRUE(actions.Snap(hwnd, SnapTarget::TopHalf));
    Pump();
    EXPECT_FALSE(IsZoomed(hwnd));
    ExpectNear(Frame(), SnapRect(SnapTarget::TopHalf, Work()));
}

TEST_F(WindowActionsIntegration, AlwaysOnTopToggles)
{
    ASSERT_TRUE(actions.ToggleTopmost(hwnd));
    Pump();
    EXPECT_TRUE(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST);
    ASSERT_TRUE(actions.ToggleTopmost(hwnd));
    Pump();
    EXPECT_FALSE(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST);
}

TEST(SnapRects, ThirdsTileTheWorkArea)
{
    const RECT work{0, 0, 1000, 700};
    const RECT left   = SnapRect(SnapTarget::LeftThird, work);
    const RECT centre = SnapRect(SnapTarget::CentreThird, work);
    const RECT right  = SnapRect(SnapTarget::RightThird, work);
    EXPECT_EQ(left.right, centre.left);
    EXPECT_EQ(centre.right, right.left);
    EXPECT_EQ(right.right, 1000);
    EXPECT_EQ(SnapRect(SnapTarget::LeftTwoThirds, work).right, right.left);
    EXPECT_EQ(SnapRect(SnapTarget::RightTwoThirds, work).left, left.right);
}

TEST(CustomPositions, ReadsANameAndFourPercentages)
{
    const auto position = ParsePosition("Reading = 20 0 60 100");
    ASSERT_TRUE(position);
    EXPECT_EQ(position->name, "Reading");
    const RECT r = PositionRect(*position, {100, 50, 1100, 850});
    EXPECT_EQ(r.left, 300);
    EXPECT_EQ(r.top, 50);
    EXPECT_EQ(r.right, 900);
    EXPECT_EQ(r.bottom, 850);
    EXPECT_TRUE(ParsePosition("A=B = 0%, 0%, 50%, 50%")) << "commas and percent signs are fine";
    for (const char* bad : {"", "Reading", "= 0 0 50 50", "x = 0 0 50", "x = 0 0 50 50 50", "x = 60 0 50 50",
                            "x = -5 0 50 50", "x = 0 0 1 50", "x = a b c d"})
        EXPECT_FALSE(ParsePosition(bad)) << bad;
}

TEST(TileRects, CoverTheWorkAreaWithoutGapsOrOverlap)
{
    for (const RECT work : {RECT{0, 0, 1919, 1041}, RECT{-1080, 0, 0, 1879}})
    {
        for (std::size_t n = 1; n <= 12; ++n)
        {
            const auto rects = TileRects(n, work);
            ASSERT_EQ(rects.size(), n);
            long long area = 0;
            for (const RECT& r : rects)
            {
                EXPECT_GE(r.left, work.left);
                EXPECT_LE(r.right, work.right);
                EXPECT_LE(r.bottom, work.bottom);
                area += static_cast<long long>(r.right - r.left) * (r.bottom - r.top);
            }
            EXPECT_EQ(area, static_cast<long long>(work.right - work.left) * (work.bottom - work.top)) << n;
        }
    }
    EXPECT_EQ(TileRects(3, {0, 0, 900, 600})[1].left, 300) << "three columns";
    EXPECT_EQ(TileRects(2, {0, 0, 600, 900})[1].top, 450) << "rows on a portrait monitor";
    EXPECT_TRUE(TileRects(0, {0, 0, 600, 900}).empty());
}

TEST(CustomPositions, WrittenAsTheyAreRead)
{
    const auto position = ParsePosition("Reading corner = 20 0 60 100");
    ASSERT_TRUE(position.has_value());
    EXPECT_EQ(FormatPosition(*position), "Reading corner = 20 0 60 100");
    EXPECT_EQ(ParsePosition(FormatPosition(*position)), position);
}

TEST(CustomPositions, DrawnOnAGridInAnyDirection)
{
    const auto drawn = PositionFromDrag("A", 0.21, 0.02, 0.78, 1.4);
    EXPECT_EQ(FormatPosition(drawn), "A = 20 0 60 100");
    EXPECT_EQ(PositionFromDrag("A", 0.78, 1.4, 0.21, 0.02), drawn) << "from the other corner";
    EXPECT_EQ(FormatPosition(PositionFromDrag("A", 0.5, 0.5, 0.5, 0.5)), "A = 50 50 10 10") << "a click";
    const auto edge = PositionFromDrag("A", 2, 2, 3, 3);
    EXPECT_EQ(FormatPosition(edge), "A = 90 90 10 10") << "outside the monitor";
    EXPECT_TRUE(ParsePosition(FormatPosition(edge)).has_value());
}
