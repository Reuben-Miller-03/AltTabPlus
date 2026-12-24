#include <gtest/gtest.h>

#include "AltTabPlus.Input/MouseTriggers.h"

using namespace AltTabPlus::Input;

namespace
{
    // Two monitors side by side: 1920x1080 at (0,0) and a taller one at (1920,-200).
    class MouseTriggersTest : public ::testing::Test
    {
    protected:
        void SetUp() override { filter.SetMonitors({{0, 0, 1920, 1080}, {1920, -200, 3360, 2360}}); }

        MouseDecision Move(int x, int y) { return filter.Process({MouseHookEvent::Kind::Move, x, y}); }
        int Pushes(int x, int y, int times)
        {
            int fired = 0;
            for (int i = 0; i < times; ++i)
                fired += Move(x, y).fire ? 1 : 0;
            return fired;
        }

        MouseTriggerFilter filter;
    };
}

TEST_F(MouseTriggersTest, CornerFiresOnceAfterPushingThenRearms)
{
    filter.SetTriggers({MouseTriggers::Corner::TopLeft});
    EXPECT_EQ(Pushes(0, 0, MouseTriggerFilter::kPushEvents - 1), 0) << "just passing through";
    EXPECT_EQ(Pushes(0, 0, 10), 1) << "fires once while held there";
    Move(400, 400);
    EXPECT_EQ(Pushes(1, 2, MouseTriggerFilter::kPushEvents), 1) << "re-armed after leaving";
}

TEST_F(MouseTriggersTest, CornersBetweenMonitorsDontCount)
{
    filter.SetTriggers({MouseTriggers::Corner::TopRight});
    EXPECT_EQ(Pushes(1919, 0, 10), 0) << "the second monitor continues to the right";
    EXPECT_EQ(Pushes(3359, -200, 10), 1) << "the outer corner of the desktop";
}

TEST_F(MouseTriggersTest, EdgesOnlyOnTheOutsideOfTheDesktop)
{
    filter.SetTriggers({MouseTriggers::Corner::None, MouseTriggers::Edge::Right});
    EXPECT_EQ(Pushes(1919, 500, 10), 0);
    EXPECT_EQ(Pushes(3359, 500, 10), 1);
    filter.SetTriggers({MouseTriggers::Corner::None, MouseTriggers::Edge::Top});
    Move(100, 100);
    EXPECT_EQ(Pushes(100, 0, 10), 1);
    Move(100, 100);
    EXPECT_EQ(Pushes(2000, -200, 10), 1) << "the taller monitor's own top";
}

TEST_F(MouseTriggersTest, ButtonPressFiresAndBothHalvesAreSwallowed)
{
    filter.SetTriggers({MouseTriggers::Corner::None, MouseTriggers::Edge::None, MouseTriggers::Button::Back});
    const auto down = filter.Process({MouseHookEvent::Kind::ButtonDown, 5, 5, MouseTriggers::Button::Back});
    EXPECT_TRUE(down.fire);
    EXPECT_TRUE(down.swallow);
    const auto up = filter.Process({MouseHookEvent::Kind::ButtonUp, 5, 5, MouseTriggers::Button::Back});
    EXPECT_TRUE(up.swallow);
    EXPECT_FALSE(up.fire);
    const auto other = filter.Process({MouseHookEvent::Kind::ButtonDown, 5, 5, MouseTriggers::Button::Forward});
    EXPECT_FALSE(other.fire);
    EXPECT_FALSE(other.swallow);
}

TEST_F(MouseTriggersTest, InjectedInputAndNoTriggersDoNothing)
{
    EXPECT_EQ(Pushes(0, 0, 10), 0);
    filter.SetTriggers({MouseTriggers::Corner::TopLeft});
    for (int i = 0; i < 10; ++i)
        EXPECT_FALSE(filter.Process({MouseHookEvent::Kind::Move, 0, 0, MouseTriggers::Button::None, true}).fire);
}
