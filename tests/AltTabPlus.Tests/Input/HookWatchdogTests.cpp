#include <gtest/gtest.h>

#include "AltTabPlus.Input/HookWatchdog.h"

using namespace AltTabPlus::Input;
using Action = HookWatchdog::Action;

namespace
{
    class HookWatchdogTest : public ::testing::Test
    {
    protected:
        Action Tick() { return watchdog.OnTick({inputTick, hookEvents}); }

        HookWatchdog watchdog;
        std::uint32_t inputTick  = 1000;
        std::uint64_t hookEvents = 0;
    };
}

TEST_F(HookWatchdogTest, FirstTickOnlyRecords)
{
    inputTick = 5000;
    EXPECT_EQ(Tick(), Action::None);
}

TEST_F(HookWatchdogTest, IdleUserNeverProbes)
{
    Tick();
    for (int i = 0; i < 10; ++i)
    {
        EXPECT_EQ(Tick(), Action::None);
    }
}

TEST_F(HookWatchdogTest, TypingThatTheHookSeesNeedsNoProbe)
{
    Tick();
    inputTick += 100;
    hookEvents += 5;
    EXPECT_EQ(Tick(), Action::None);
}

TEST_F(HookWatchdogTest, InputTheHookMissedTriggersProbe)
{
    Tick();
    inputTick += 100; // e.g. mouse only, or the hook is gone
    EXPECT_EQ(Tick(), Action::SendProbe);
    EXPECT_TRUE(watchdog.ProbePending());
}

TEST_F(HookWatchdogTest, ProbeSeenMeansHookIsHealthy)
{
    Tick();
    inputTick += 100;
    ASSERT_EQ(Tick(), Action::SendProbe);
    watchdog.OnProbeSeen();
    inputTick += 1; // the probe itself counts as input
    EXPECT_EQ(Tick(), Action::None);
    EXPECT_FALSE(watchdog.ProbePending());
    EXPECT_EQ(Tick(), Action::None) << "the probe's input must not trigger another probe";
}

TEST_F(HookWatchdogTest, MissingProbeTriggersReinstall)
{
    Tick();
    inputTick += 100;
    ASSERT_EQ(Tick(), Action::SendProbe);
    inputTick += 1;
    EXPECT_EQ(Tick(), Action::Reinstall);
    EXPECT_EQ(Tick(), Action::None) << "quiet after reinstall";
}

TEST_F(HookWatchdogTest, ContinuousMouseUseProbesAtMostEveryOtherTick)
{
    Tick();
    int probes = 0;
    for (int i = 0; i < 10; ++i)
    {
        inputTick += 50; // mouse moving, no keys
        if (Tick() == Action::SendProbe)
        {
            ++probes;
            watchdog.OnProbeSeen();
        }
    }
    EXPECT_EQ(probes, 5);
}

TEST_F(HookWatchdogTest, StaleProbeSeenFlagDoesNotCount)
{
    Tick();
    watchdog.OnProbeSeen(); // stray, before any probe was sent
    inputTick += 100;
    ASSERT_EQ(Tick(), Action::SendProbe);
    inputTick += 1;
    EXPECT_EQ(Tick(), Action::Reinstall);
}
