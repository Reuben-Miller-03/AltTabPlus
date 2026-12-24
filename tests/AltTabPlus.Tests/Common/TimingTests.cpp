#include <gtest/gtest.h>

#include <chrono>
#include <string>
#include <thread>

#include "AltTabPlus.Common/Timing.h"

using namespace AltTabPlus::Common;
using namespace std::chrono_literals;

TEST(Stopwatch, MeasuresElapsedTime)
{
    Stopwatch stopwatch;
    std::this_thread::sleep_for(20ms);
    EXPECT_GE(stopwatch.Elapsed(), 20ms);
    EXPECT_GE(stopwatch.ElapsedMilliseconds(), 20.0);
    EXPECT_GE(stopwatch.ElapsedMicroseconds(), 20'000);
}

TEST(Stopwatch, RestartResetsTheStart)
{
    Stopwatch stopwatch;
    std::this_thread::sleep_for(20ms);
    stopwatch.Restart();
    EXPECT_LT(stopwatch.Elapsed(), 20ms);
}

TEST(Stopwatch, IsMonotonic)
{
    Stopwatch stopwatch;
    auto previous = stopwatch.Elapsed();
    for (int i = 0; i < 1000; ++i)
    {
        const auto now = stopwatch.Elapsed();
        EXPECT_GE(now, previous);
        previous = now;
    }
}

TEST(ScopedTimer, ReportsWhenOverBudget)
{
    std::string reportedName;
    Stopwatch::Duration reportedElapsed{};
    {
        ScopedTimer timer("SlowThing", 1ms,
                          [&](const char* name, Stopwatch::Duration elapsed, Stopwatch::Duration budget)
                          {
                              reportedName    = name;
                              reportedElapsed = elapsed;
                              EXPECT_EQ(budget, 1ms);
                          });
        std::this_thread::sleep_for(10ms);
    }
    EXPECT_EQ(reportedName, "SlowThing");
    EXPECT_GE(reportedElapsed, 10ms);
}

TEST(ScopedTimer, SilentWhenWithinBudget)
{
    bool reported = false;
    {
        ScopedTimer timer("FastThing", 10s,
                          [&](const char*, Stopwatch::Duration, Stopwatch::Duration) { reported = true; });
    }
    EXPECT_FALSE(reported);
}

TEST(ScopedTimer, DefaultReportingIsSafeWithoutLogger)
{
    {
        ScopedTimer timer("LoggedThing", 0ns);
        std::this_thread::sleep_for(1ms);
    }
    SUCCEED();
}
