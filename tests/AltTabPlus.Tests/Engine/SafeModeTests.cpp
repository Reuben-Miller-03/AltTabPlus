#include <gtest/gtest.h>

#include <fstream>

#include "AltTabPlus.Engine/SafeMode.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Engine;
using namespace std::chrono_literals;
using SystemClock = std::chrono::system_clock;

TEST(SafeMode, ThreeCrashesInTenMinutesTurnItOn)
{
    const auto now = SystemClock::now();
    EXPECT_FALSE(DecideSafeMode({}, now, false, false).on);
    EXPECT_FALSE(DecideSafeMode({now - 1min, now - 2min}, now, false, false).on);
    const auto loop = DecideSafeMode({now - 1min, now - 2min, now - 9min}, now, false, false);
    EXPECT_TRUE(loop.on);
    EXPECT_NE(loop.reason.find("3 times"), std::string::npos);
    EXPECT_FALSE(DecideSafeMode({now - 1min, now - 2min, now - 11min}, now, false, false).on)
        << "an old crash doesn't count";
}

TEST(SafeMode, AskingDecides)
{
    const auto now = SystemClock::now();
    EXPECT_TRUE(DecideSafeMode({}, now, true, false).on);
    EXPECT_FALSE(DecideSafeMode({now, now, now}, now, false, true).on) << "Restart normally overrides the loop";
}

TEST(SafeMode, ReadsCrashDumpTimes)
{
    AltTabPlus::Tests::TempDirectory folder;
    std::ofstream(folder.Path() / "a.dmp") << "x";
    std::ofstream(folder.Path() / "b.dmp") << "x";
    std::ofstream(folder.Path() / "notes.txt") << "x";
    const auto times = CrashTimes(folder.Path());
    ASSERT_EQ(times.size(), 2u);
    EXPECT_LT(SystemClock::now() - times[0], 1min);
    EXPECT_TRUE(CrashTimes(folder.Path() / "missing").empty());
}

TEST(SafeMode, UsesTheBuiltInsAndTurnsExtrasOff)
{
    AppConfig config;
    config.engine.themeName                  = "my-theme";
    config.engine.layoutName                 = "canvas";
    config.engine.keymapName                 = "my-keys";
    config.engine.portraitLayoutName         = "search-list";
    config.engine.input.mouseTriggers.corner = AltTabPlus::Input::MouseTriggers::Corner::TopLeft;
    config.activeProfile                     = "Gaming";
    ApplySafeMode(config);
    EXPECT_TRUE(config.engine.safeMode);
    EXPECT_EQ(config.engine.themeName, "windows-default");
    EXPECT_EQ(config.engine.layoutName, "grid");
    EXPECT_EQ(config.engine.keymapName, "windows");
    EXPECT_TRUE(config.engine.portraitLayoutName.empty());
    EXPECT_FALSE(config.engine.input.mouseTriggers.Any());
    EXPECT_TRUE(config.activeProfile.empty());
}
