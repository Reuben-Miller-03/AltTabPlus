#include <gtest/gtest.h>

#include "AltTabPlus.Engine/Appearance.h"

using namespace AltTabPlus::Engine;

TEST(Appearance, WindowAspectUsesTheBoundsOrFallsBack)
{
    EXPECT_DOUBLE_EQ(WindowAspect(RECT{0, 0, 1600, 800}), 2.0);
    EXPECT_DOUBLE_EQ(WindowAspect(RECT{100, 100, 700, 1300}), 0.5);
    EXPECT_DOUBLE_EQ(WindowAspect(RECT{-32000, -32000, -31840, -31972}), 16.0 / 9.0) << "minimised";
    EXPECT_DOUBLE_EQ(WindowAspect(RECT{}), 16.0 / 9.0);
}

TEST(Appearance, GeometryInputIsInDips)
{
    std::vector<SwitcherEntry> entries(2);
    entries[0].window.bounds = RECT{0, 0, 1200, 600};
    const auto input = MakeGeometryInput(entries, 1, RECT{1920, 0, 1920 + 3000, 1950}, 144, POINT{2070, 300}, true);
    EXPECT_DOUBLE_EQ(input.dpiScale, 1.5);
    EXPECT_DOUBLE_EQ(input.workArea.x, 1280);
    EXPECT_DOUBLE_EQ(input.workArea.width, 2000);
    EXPECT_DOUBLE_EQ(input.workArea.height, 1300);
    EXPECT_DOUBLE_EQ(input.cursorX, 1380);
    EXPECT_DOUBLE_EQ(input.cursorY, 200);
    ASSERT_EQ(input.items.size(), 2u);
    EXPECT_DOUBLE_EQ(input.items[0].aspect, 2.0);
    EXPECT_DOUBLE_EQ(input.items[1].aspect, 16.0 / 9.0);
    EXPECT_EQ(input.selected, 1);
    EXPECT_TRUE(input.searchVisible);
}

namespace
{
    HMONITOR FakeMonitor(std::uintptr_t n)
    {
        return reinterpret_cast<HMONITOR>(n * 16);
    }

    std::vector<AltTabPlus::WindowModel::MonitorInfo> TwoMonitors()
    {
        AltTabPlus::WindowModel::MonitorInfo left;
        left.handle = FakeMonitor(1);
        left.work   = RECT{0, 0, 1920, 1032};
        left.dpi    = 96;
        left.number = 1;
        AltTabPlus::WindowModel::MonitorInfo right;
        right.handle = FakeMonitor(2);
        right.work   = RECT{1920, 0, 1920 + 2560, 1392};
        right.dpi    = 144;
        right.number = 2;
        return {left, right};
    }
}

TEST(Appearance, MonitorPanelsPutEachWindowOnItsMonitor)
{
    std::vector<SwitcherEntry> entries(4);
    entries[0].window.monitor = FakeMonitor(2);
    entries[1].window.monitor = FakeMonitor(1);
    entries[2].window.monitor = FakeMonitor(2);
    entries[3].kind           = EntryKind::Command; // palette entries have no monitor: main panel
    // The switcher is on the right monitor, so its panel comes first.
    const auto panels = PlanMonitorPanels(entries, 2, TwoMonitors(), FakeMonitor(2), POINT{}, true);
    ASSERT_EQ(panels.size(), 2u);
    EXPECT_EQ(panels[0].monitor, 2);
    EXPECT_EQ(panels[0].entries, (std::vector<int>{0, 2, 3}));
    EXPECT_EQ(panels[0].input.items.size(), 3u);
    EXPECT_EQ(panels[0].input.selected, 1) << "entry 2 is this panel's second";
    EXPECT_TRUE(panels[0].input.searchVisible);
    EXPECT_DOUBLE_EQ(panels[0].input.dpiScale, 1.5);
    EXPECT_DOUBLE_EQ(panels[0].input.workArea.x, 1280);
    EXPECT_EQ(panels[1].monitor, 1);
    EXPECT_EQ(panels[1].entries, (std::vector<int>{1}));
    EXPECT_EQ(panels[1].input.selected, -1);
    EXPECT_FALSE(panels[1].input.searchVisible) << "only the main panel searches";
}

TEST(Appearance, MonitorPanelsKeepTheMainOneAndSkipEmptyOnes)
{
    std::vector<SwitcherEntry> entries(2);
    entries[0].window.monitor = FakeMonitor(2);
    entries[1].window.monitor = FakeMonitor(9); // a monitor that went away
    auto panels               = PlanMonitorPanels(entries, 0, TwoMonitors(), FakeMonitor(1), POINT{}, false);
    ASSERT_EQ(panels.size(), 2u);
    EXPECT_EQ(panels[0].monitor, 1);
    EXPECT_EQ(panels[0].entries, (std::vector<int>{1}));
    EXPECT_EQ(panels[1].entries, (std::vector<int>{0}));

    entries[1].window.monitor = FakeMonitor(2);
    panels                    = PlanMonitorPanels(entries, 0, TwoMonitors(), FakeMonitor(1), POINT{}, false);
    ASSERT_EQ(panels.size(), 2u) << "the main panel stays, empty, for the search bar";
    EXPECT_TRUE(panels[0].entries.empty());

    panels = PlanMonitorPanels(entries, 0, TwoMonitors(), FakeMonitor(2), POINT{}, false);
    ASSERT_EQ(panels.size(), 1u) << "the left monitor has no windows";
    EXPECT_EQ(panels[0].entries.size(), 2u);
}
