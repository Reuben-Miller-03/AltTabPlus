#include <gtest/gtest.h>

#include <Windows.h>

#include "AltTabPlus.WindowModel/WinEventSource.h"
#include "AltTabPlus.WindowModel/WindowTracker.h"
#include "WindowModel/FakeWindowSystem.h"

using namespace AltTabPlus::WindowModel;
using AltTabPlus::Tests::FakeWindow;
using AltTabPlus::Tests::FakeWindowSystem;

TEST(MapWinEvent, MapsWindowEvents)
{
    EXPECT_EQ(MapWinEvent(EVENT_SYSTEM_FOREGROUND, OBJID_WINDOW, CHILDID_SELF), WindowEvent::Foreground);
    EXPECT_EQ(MapWinEvent(EVENT_OBJECT_CREATE, OBJID_WINDOW, CHILDID_SELF), WindowEvent::Shown);
    EXPECT_EQ(MapWinEvent(EVENT_OBJECT_SHOW, OBJID_WINDOW, CHILDID_SELF), WindowEvent::Shown);
    EXPECT_EQ(MapWinEvent(EVENT_OBJECT_HIDE, OBJID_WINDOW, CHILDID_SELF), WindowEvent::Hidden);
    EXPECT_EQ(MapWinEvent(EVENT_OBJECT_DESTROY, OBJID_WINDOW, CHILDID_SELF), WindowEvent::Destroyed);
    EXPECT_EQ(MapWinEvent(EVENT_OBJECT_NAMECHANGE, OBJID_WINDOW, CHILDID_SELF), WindowEvent::TitleChanged);
    EXPECT_EQ(MapWinEvent(EVENT_SYSTEM_MINIMIZESTART, OBJID_WINDOW, CHILDID_SELF), WindowEvent::MinimizeStart);
    EXPECT_EQ(MapWinEvent(EVENT_SYSTEM_MINIMIZEEND, OBJID_WINDOW, CHILDID_SELF), WindowEvent::StateChanged);
    EXPECT_EQ(MapWinEvent(EVENT_OBJECT_LOCATIONCHANGE, OBJID_WINDOW, CHILDID_SELF), WindowEvent::StateChanged);
    EXPECT_EQ(MapWinEvent(EVENT_OBJECT_CLOAKED, OBJID_WINDOW, CHILDID_SELF), WindowEvent::CloakChanged);
    EXPECT_EQ(MapWinEvent(EVENT_OBJECT_UNCLOAKED, OBJID_WINDOW, CHILDID_SELF), WindowEvent::CloakChanged);
}

TEST(MapWinEvent, IgnoresNonWindowObjectsAndOtherEvents)
{
    EXPECT_FALSE(MapWinEvent(EVENT_OBJECT_LOCATIONCHANGE, OBJID_CURSOR, CHILDID_SELF).has_value());
    EXPECT_FALSE(MapWinEvent(EVENT_OBJECT_LOCATIONCHANGE, OBJID_CARET, CHILDID_SELF).has_value());
    EXPECT_FALSE(MapWinEvent(EVENT_OBJECT_NAMECHANGE, OBJID_WINDOW, 3).has_value()) << "a child element";
    EXPECT_FALSE(MapWinEvent(EVENT_OBJECT_FOCUS, OBJID_WINDOW, CHILDID_SELF).has_value());
    EXPECT_FALSE(MapWinEvent(EVENT_OBJECT_VALUECHANGE, OBJID_WINDOW, CHILDID_SELF).has_value());
}

TEST(WindowTrackerRefreshAll, PicksUpMonitorChanges)
{
    FakeWindowSystem windows;
    WindowTracker tracker(windows, {});
    const HWND hwnd = windows.Add({});
    tracker.Rescan();
    const auto version = tracker.Version();

    const HMONITOR second     = reinterpret_cast<HMONITOR>(static_cast<std::uintptr_t>(2));
    windows.Get(hwnd).monitor = second;
    tracker.RefreshAll();
    EXPECT_EQ(tracker.Find(hwnd)->monitor, second);
    EXPECT_EQ(tracker.Version(), version + 1);

    tracker.RefreshAll();
    EXPECT_EQ(tracker.Version(), version + 1) << "nothing changed";
}
