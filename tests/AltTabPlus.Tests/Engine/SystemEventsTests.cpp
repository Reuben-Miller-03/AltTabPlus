#include <gtest/gtest.h>

#include "AltTabPlus.Engine/SystemEvents.h"

using namespace AltTabPlus::Engine;

TEST(SystemEvents, LeavingTheDeskClosesTheSwitcherAndForgetsKeys)
{
    for (const auto event : {SystemEvent::Locked, SystemEvent::Suspending, SystemEvent::Disconnected})
    {
        const auto plan = PlanFor(event);
        EXPECT_TRUE(plan.closeSwitcher);
        EXPECT_TRUE(plan.resetKeys);
        EXPECT_FALSE(plan.reinstallHooks) << "nothing to hook into while away";
    }
}

TEST(SystemEvents, ComingBackRecoversEverything)
{
    for (const auto event : {SystemEvent::Unlocked, SystemEvent::Resumed, SystemEvent::Connected})
    {
        const auto plan = PlanFor(event);
        EXPECT_TRUE(plan.resetKeys);
        EXPECT_TRUE(plan.reinstallHooks) << "Windows may have dropped the hooks";
        EXPECT_TRUE(plan.rescanWindows);
        EXPECT_TRUE(plan.refreshMonitors);
        EXPECT_TRUE(plan.dropThumbnails);
    }
}

TEST(SystemEvents, DisplayAndDwmChanges)
{
    const auto display = PlanFor(SystemEvent::DisplayChanged);
    EXPECT_TRUE(display.refreshMonitors);
    EXPECT_FALSE(display.closeSwitcher);
    const auto dwm = PlanFor(SystemEvent::CompositionChanged);
    EXPECT_TRUE(dwm.dropThumbnails);
    EXPECT_FALSE(dwm.reinstallHooks);
}
