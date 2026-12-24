#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include "AltTabPlus.WindowModel/Desktops.h"

using namespace AltTabPlus::WindowModel;

TEST(Desktops, MonitorsAreNumberedInReadingOrder)
{
    // A laptop in the middle, a monitor on each side, one above the laptop.
    const std::vector<RECT> bounds = {
        {0, 0, 1920, 1080},     // laptop
        {-2560, -200, 0, 1240}, // left
        {1920, 0, 3840, 1080},  // right
        {0, -1080, 1920, 0},    // above the laptop
    };
    EXPECT_EQ(NumberMonitors(bounds), (std::vector<int>{3, 1, 4, 2}));
    EXPECT_TRUE(NumberMonitors({}).empty());
}

TEST(Desktops, EnumeratesAtLeastOneMonitor)
{
    const auto monitors = EnumerateMonitors();
    ASSERT_FALSE(monitors.empty());
    EXPECT_EQ(std::count_if(monitors.begin(), monitors.end(), [](const auto& m) { return m.primary; }), 1);
    for (const auto& monitor : monitors)
    {
        EXPECT_GE(monitor.dpi, 96u);
        EXPECT_GT(monitor.number, 0);
        EXPECT_GT(monitor.work.right, monitor.work.left);
    }
}

TEST(Desktops, ParsesExplorersDesktopList)
{
    const GUID a{0x11111111, 0x2222, 0x3333, {1, 2, 3, 4, 5, 6, 7, 8}};
    const GUID b{0xAAAAAAAA, 0xBBBB, 0xCCCC, {8, 7, 6, 5, 4, 3, 2, 1}};
    std::vector<std::uint8_t> bytes(sizeof(GUID) * 2 + 3); // plus junk at the end
    std::memcpy(bytes.data(), &a, sizeof(GUID));
    std::memcpy(bytes.data() + sizeof(GUID), &b, sizeof(GUID));
    const auto ids = ParseDesktopIds(bytes);
    ASSERT_EQ(ids.size(), 2u);
    EXPECT_EQ(ids[0], a);
    EXPECT_EQ(ids[1], b);
    EXPECT_TRUE(ParseDesktopIds({}).empty());
}

TEST(Desktops, UnnamedDesktopsGetNumbers)
{
    EXPECT_EQ(DesktopDisplayName(L"", 3), L"Desktop 3");
    EXPECT_EQ(DesktopDisplayName(L"Work", 1), L"Work");
}

TEST(Desktops, VirtualDesktopQueriesNeverThrow)
{
    // Whatever this machine's desktop setup, the adapter answers without failing.
    Win32VirtualDesktops desktops;
    const auto list = desktops.Desktops();
    for (std::size_t i = 0; i < list.size(); ++i)
        EXPECT_EQ(list[i].number, static_cast<int>(i) + 1);
    desktops.Current();
    desktops.DesktopOf(GetDesktopWindow());
}
