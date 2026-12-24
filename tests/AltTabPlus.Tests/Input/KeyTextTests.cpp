#include <gtest/gtest.h>

#include "AltTabPlus.Input/KeyText.h"

using namespace AltTabPlus::Input;

namespace
{
    // Keyboard layouts are system data, so load the ones these tests need; skip if a machine
    // doesn't have them (LoadKeyboardLayout only adds them for this process).
    HKL Layout(const wchar_t* id)
    {
        return LoadKeyboardLayoutW(id, KLF_NOTELLSHELL);
    }

    bool CapsLockOn()
    {
        return (GetKeyState(VK_CAPITAL) & 1) != 0;
    }
}

TEST(KeyText, LettersDigitsAndShiftOnUsEnglish)
{
    const HKL us = Layout(L"00000409");
    ASSERT_NE(us, nullptr);
    if (CapsLockOn())
        GTEST_SKIP() << "Caps Lock is on";
    KeyText text;
    EXPECT_EQ(text.Translate('A', {}, us), L"a");
    ModifierState shift;
    shift.leftShift = true;
    EXPECT_EQ(text.Translate('A', shift, us), L"A");
    EXPECT_EQ(text.Translate(VK_SPACE, {}, us), L" ");
    EXPECT_EQ(text.Translate(VK_OEM_MINUS, shift, us), L"_");
}

TEST(KeyText, AltHeldForTheSwitcherStillTypesLetters)
{
    const HKL us = Layout(L"00000409");
    if (CapsLockOn())
        GTEST_SKIP() << "Caps Lock is on";
    KeyText text;
    ModifierState alt;
    alt.leftAlt = true;
    EXPECT_EQ(text.Translate('N', alt, us), L"n");
}

TEST(KeyText, CtrlAndWinChordsArentText)
{
    const HKL us = Layout(L"00000409");
    KeyText text;
    ModifierState ctrl;
    ctrl.leftCtrl = true;
    EXPECT_EQ(text.Translate('W', ctrl, us), L"");
    ModifierState win;
    win.leftWin = true;
    EXPECT_EQ(text.Translate('W', win, us), L"");
    EXPECT_EQ(text.Translate(VK_BACK, {}, us), L"") << "control characters are dropped";
}

TEST(KeyText, OtherScriptsUseTheirLayout)
{
    const HKL russian = Layout(L"00000419");
    if (!russian || LOWORD(reinterpret_cast<UINT_PTR>(russian)) != 0x0419)
        GTEST_SKIP() << "Russian layout not available";
    if (CapsLockOn())
        GTEST_SKIP() << "Caps Lock is on";
    KeyText text;
    EXPECT_EQ(text.Translate('G', {}, russian), L"п"); // п
}

TEST(KeyText, DeadKeysCompose)
{
    // US-International: ' is a dead key; ' then e gives é.
    const HKL international = Layout(L"00020409");
    if (!international || HIWORD(reinterpret_cast<UINT_PTR>(international)) == 0x0409)
        GTEST_SKIP() << "US-International layout not available";
    if (CapsLockOn())
        GTEST_SKIP() << "Caps Lock is on";
    KeyText text;
    EXPECT_EQ(text.Translate(VK_OEM_7, {}, international), L"") << "waits for the next key";
    EXPECT_EQ(text.Translate('E', {}, international), L"é");
    EXPECT_EQ(text.Translate('E', {}, international), L"e") << "only once";
}

TEST(DisplayChord, WithoutALayoutUsesNames)
{
    const auto chord = ParseChord("Alt+Backtick").chord.value();
    EXPECT_EQ(DisplayChord(chord, nullptr), L"Alt+Backtick");
}

TEST(DisplayChord, ShowsPunctuationAsTheLayoutLabelsIt)
{
    const auto chord = ParseChord("Alt+Backtick").chord.value();
    const HKL us     = Layout(L"00000409");
    const HKL uk     = Layout(L"00000809");
    const HKL german = Layout(L"00000407");
    if (!us || !uk || !german)
        GTEST_SKIP() << "keyboard layouts not available";
    EXPECT_EQ(DisplayChord(chord, us), L"Alt+`");
    EXPECT_EQ(DisplayChord(chord, uk), L"Alt+`");
    EXPECT_EQ(DisplayChord(chord, german), L"Alt+^");
    EXPECT_EQ(DisplayChord(ParseChord("Ctrl+W").chord.value(), german), L"Ctrl+W") << "letters keep their name";
    EXPECT_EQ(KeyLabel(VK_TAB, us), L"") << "only punctuation keys get labels";
}
