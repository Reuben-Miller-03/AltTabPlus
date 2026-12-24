#include <gtest/gtest.h>

#include <Windows.h>

#include "AltTabPlus.Input/KeyboardState.h"

using namespace AltTabPlus::Input;

namespace
{
    constexpr bool Down = true;
    constexpr bool Up   = false;

    KeyChord Parse(const char* text)
    {
        return ParseChord(text).chord.value();
    }
}

TEST(KeyboardState, StartsEmpty)
{
    KeyboardState state;
    EXPECT_FALSE(state.Modifiers().Any());
    EXPECT_FALSE(state.IsHeld(VK_TAB));
}

TEST(KeyboardState, TracksSidesSeparately)
{
    KeyboardState state;
    state.Update(VK_LSHIFT, Down);
    state.Update(VK_RSHIFT, Down);
    state.Update(VK_LSHIFT, Up);
    EXPECT_FALSE(state.Modifiers().leftShift);
    EXPECT_TRUE(state.Modifiers().rightShift);
}

TEST(KeyboardState, GenericVirtualKeysSetBothSides)
{
    KeyboardState state;
    state.Update(VK_MENU, Down);
    EXPECT_TRUE(state.Modifiers().leftAlt);
    EXPECT_TRUE(state.Modifiers().rightAlt);
    state.Update(VK_MENU, Up);
    EXPECT_FALSE(state.Modifiers().Any());
}

TEST(KeyboardState, MatchesChords)
{
    KeyboardState state;
    state.Update(VK_LMENU, Down);
    EXPECT_TRUE(state.Matches(Parse("Alt+Tab"), VK_TAB));
    EXPECT_TRUE(state.Matches(Parse("LeftAlt+Tab"), VK_TAB));
    EXPECT_FALSE(state.Matches(Parse("RightAlt+Tab"), VK_TAB));
    EXPECT_FALSE(state.Matches(Parse("Alt+Tab"), 'Q'));

    state.Update(VK_RSHIFT, Down);
    EXPECT_FALSE(state.Matches(Parse("Alt+Tab"), VK_TAB)) << "extra Shift";
    EXPECT_TRUE(state.Matches(Parse("Alt+Shift+Tab"), VK_TAB));
}

TEST(KeyboardState, HoldKeyMustBeHeld)
{
    KeyboardState state;
    const KeyChord capsTab = Parse("CapsLock+Tab");
    EXPECT_FALSE(state.Matches(capsTab, VK_TAB));
    state.Update(VK_CAPITAL, Down);
    EXPECT_TRUE(state.Matches(capsTab, VK_TAB));
    state.Update(VK_CAPITAL, Up);
    EXPECT_FALSE(state.Matches(capsTab, VK_TAB));
}

TEST(KeyboardState, ResetClearsEverything)
{
    KeyboardState state;
    state.Update(VK_LWIN, Down);
    state.Update('A', Down);
    state.Reset();
    EXPECT_FALSE(state.Modifiers().Any());
    EXPECT_FALSE(state.IsHeld('A'));
}
