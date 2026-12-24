#include <gtest/gtest.h>

#include <Windows.h>

#include <string>
#include <vector>

#include "AltTabPlus.Input/KeyChord.h"

using namespace AltTabPlus::Input;

namespace
{
    KeyChord Parse(const char* text)
    {
        auto result = ParseChord(text);
        EXPECT_TRUE(result) << text << ": " << result.error;
        return result.chord.value_or(KeyChord{});
    }
}

TEST(KeyChord, ParsesSimpleChords)
{
    const KeyChord altTab = Parse("Alt+Tab");
    EXPECT_EQ(altTab.key, VK_TAB);
    EXPECT_EQ(altTab.modifiers.alt, Side::Either);
    EXPECT_EQ(altTab.modifiers.ctrl, Side::None);
    EXPECT_EQ(altTab.holdKey, 0);

    const KeyChord f5 = Parse("F5");
    EXPECT_EQ(f5.key, VK_F5);
    EXPECT_EQ(f5.modifiers, ModifierSpec{});
}

TEST(KeyChord, ParsingIsCaseAndSpaceInsensitive)
{
    EXPECT_EQ(Parse("alt + shift + tab"), Parse("Alt+Shift+Tab"));
    EXPECT_EQ(Parse("Left Alt+TAB"), Parse("LeftAlt+Tab"));
    EXPECT_EQ(Parse("CTRL+esc"), Parse("Ctrl+Escape"));
}

TEST(KeyChord, ParsesSidesAndAliases)
{
    const KeyChord chord = Parse("LCtrl+RightAlt+Shift+LWin+Del");
    EXPECT_EQ(chord.modifiers.ctrl, Side::Left);
    EXPECT_EQ(chord.modifiers.alt, Side::Right);
    EXPECT_EQ(chord.modifiers.shift, Side::Either);
    EXPECT_EQ(chord.modifiers.win, Side::Left);
    EXPECT_EQ(chord.key, VK_DELETE);
    EXPECT_EQ(Parse("Control+Return"), Parse("Ctrl+Enter"));
    EXPECT_EQ(Parse("Windows+Space"), Parse("Win+Space"));
}

TEST(KeyChord, ParsesPunctuationAndSpecialKeys)
{
    EXPECT_EQ(Parse("Alt+Backtick").key, VK_OEM_3);
    EXPECT_EQ(Parse("Alt+`").key, VK_OEM_3);
    EXPECT_EQ(Parse("Shift+Slash"), Parse("Shift+?"));
    EXPECT_EQ(Parse("Ctrl+Plus").key, VK_OEM_PLUS);
    EXPECT_EQ(Parse("Ctrl+Minus").key, VK_OEM_MINUS);
    EXPECT_EQ(Parse("Numpad7").key, VK_NUMPAD7);
    EXPECT_EQ(Parse("F24").key, VK_F24);
    EXPECT_EQ(Parse("Ctrl+1").key, '1');
    EXPECT_EQ(Parse("Ctrl+Z").key, 'Z');
}

TEST(KeyChord, ParsesHoldKey)
{
    const KeyChord chord = Parse("CapsLock+Tab");
    EXPECT_EQ(chord.holdKey, VK_CAPITAL);
    EXPECT_EQ(chord.key, VK_TAB);
    EXPECT_EQ(chord.modifiers, ModifierSpec{});
}

TEST(KeyChord, ParsesRawVirtualKeyCodes)
{
    EXPECT_EQ(Parse("Ctrl+VK_0xE8").key, 0xE8);
    EXPECT_EQ(Parse("0x41").key, 'A');
}

TEST(KeyChord, RejectsBadInput)
{
    const std::vector<const char*> bad = {
        "",              // empty
        "Alt",           // no main key
        "Alt+Alt+Tab",   // repeated modifier
        "Alt+LeftAlt+X", // repeated family
        "Alt+Banana",    // unknown key
        "Ctrl++",        // empty token
        "A+B+C",         // two hold keys
        "Tab+Tab",       // hold key == main key
        "Alt+0x100",     // out of range
    };
    for (const char* text : bad)
    {
        auto result = ParseChord(text);
        EXPECT_FALSE(result) << "should reject \"" << text << "\"";
        EXPECT_FALSE(result.error.empty()) << text;
    }
}

TEST(KeyChord, FormatIsCanonical)
{
    EXPECT_EQ(FormatChord(Parse("shift+alt+ctrl+win+tab")), "Ctrl+Alt+Shift+Win+Tab");
    EXPECT_EQ(FormatChord(Parse("RAlt+F1")), "RightAlt+F1");
    EXPECT_EQ(FormatChord(Parse("caps+shift+tab")), "CapsLock+Shift+Tab");
    EXPECT_EQ(FormatChord(Parse("alt+`")), "Alt+Backtick");
    EXPECT_EQ(FormatChord(Parse("ctrl+0xE8")), "Ctrl+VK_0xE8");
}

TEST(KeyChord, FormatRoundTripsEveryNamedKey)
{
    for (int vk = 1; vk < 256; ++vk)
    {
        if (IsModifierKey(static_cast<std::uint8_t>(vk)))
        {
            continue;
        }
        KeyChord chord;
        chord.key              = static_cast<std::uint8_t>(vk);
        chord.modifiers.ctrl   = Side::Left;
        const std::string text = FormatChord(chord);
        auto parsed            = ParseChord(text);
        ASSERT_TRUE(parsed) << text << ": " << parsed.error;
        EXPECT_EQ(*parsed.chord, chord) << text;
    }
}

TEST(KeyChord, ModifierMatching)
{
    ModifierState held;
    held.leftAlt = true;
    EXPECT_TRUE(ModifiersMatch(Parse("Alt+Tab").modifiers, held));
    EXPECT_TRUE(ModifiersMatch(Parse("LeftAlt+Tab").modifiers, held));
    EXPECT_FALSE(ModifiersMatch(Parse("RightAlt+Tab").modifiers, held));
    EXPECT_FALSE(ModifiersMatch(Parse("Alt+Shift+Tab").modifiers, held));
    EXPECT_FALSE(ModifiersMatch(Parse("Tab").modifiers, held));

    held.rightAlt = true; // both Alts
    EXPECT_TRUE(ModifiersMatch(Parse("Alt+Tab").modifiers, held));
    EXPECT_FALSE(ModifiersMatch(Parse("LeftAlt+Tab").modifiers, held)) << "Left means left only";
}

TEST(KeyChord, MatchingIgnoresAnchorModifiers)
{
    ModifierState held;
    held.leftAlt              = true;
    held.leftShift            = true;
    const ModifierSpec anchor = Parse("Alt+Tab").modifiers;
    EXPECT_TRUE(ModifiersMatchIgnoring(Parse("Shift+Tab").modifiers, held, anchor));
    EXPECT_FALSE(ModifiersMatchIgnoring(Parse("Tab").modifiers, held, anchor)) << "Shift still counts";
    held.leftShift = false;
    EXPECT_TRUE(ModifiersMatchIgnoring(Parse("Tab").modifiers, held, anchor));
}

TEST(KeyChord, Overlap)
{
    EXPECT_TRUE(ChordsOverlap(Parse("Alt+Tab"), Parse("Alt+Tab")));
    EXPECT_TRUE(ChordsOverlap(Parse("Alt+Tab"), Parse("LeftAlt+Tab")));
    EXPECT_FALSE(ChordsOverlap(Parse("LeftAlt+Tab"), Parse("RightAlt+Tab")));
    EXPECT_FALSE(ChordsOverlap(Parse("Alt+Tab"), Parse("Alt+Shift+Tab")));
    EXPECT_FALSE(ChordsOverlap(Parse("Alt+Tab"), Parse("Alt+Q")));
    EXPECT_TRUE(ChordsOverlap(Parse("Tab"), Parse("CapsLock+Tab"))) << "plain Tab doesn't forbid Caps held";
    EXPECT_FALSE(ChordsOverlap(Parse("CapsLock+Tab"), Parse("ScrollLock+Tab")));
}

TEST(KeyChord, KeyNames)
{
    EXPECT_EQ(KeyName(VK_TAB), "Tab");
    EXPECT_EQ(KeyName('Q'), "Q");
    EXPECT_EQ(KeyName(VK_F12), "F12");
    EXPECT_EQ(ParseKeyName("pgdn"), VK_NEXT);
    EXPECT_FALSE(ParseKeyName("nope").has_value());
    EXPECT_TRUE(IsModifierKey(VK_LMENU));
    EXPECT_FALSE(IsModifierKey(VK_CAPITAL));
}

TEST(PositionalKey, OemKeysAreNamedByPosition)
{
    EXPECT_EQ(PositionalKey(VK_OEM_8, 0x29, false), VK_OEM_3) << "UK `";
    EXPECT_EQ(PositionalKey(VK_OEM_5, 0x29, false), VK_OEM_3) << "German ^";
    EXPECT_EQ(PositionalKey(VK_OEM_7, 0x29, false), VK_OEM_3) << "French ²";
    EXPECT_EQ(PositionalKey(VK_OEM_3, 0x28, false), VK_OEM_7) << "UK '@";
    EXPECT_EQ(PositionalKey(VK_OEM_4, 0x0C, false), VK_OEM_MINUS) << "German ß";
    EXPECT_EQ(PositionalKey(VK_OEM_3, 0x29, false), VK_OEM_3) << "US unchanged";
}

TEST(PositionalKey, OtherKeysKeepTheirVirtualKey)
{
    EXPECT_EQ(PositionalKey('M', 0x27, false), 'M') << "AZERTY M sits where US has ;";
    EXPECT_EQ(PositionalKey(VK_DIVIDE, 0x35, true), VK_DIVIDE) << "numpad / is extended 0x35";
    EXPECT_EQ(PositionalKey(VK_TAB, 0x0F, false), VK_TAB);
    EXPECT_EQ(PositionalKey(VK_OEM_8, 0, false), VK_OEM_8) << "injected without a scan code";
    EXPECT_EQ(PositionalKey(0xE8, 0x29, false), 0xE8) << "our mask key is never remapped";
}

TEST(PositionalKey, ScanCodeRoundTrips)
{
    for (int key : {VK_OEM_1, VK_OEM_2, VK_OEM_3, VK_OEM_4, VK_OEM_5, VK_OEM_6, VK_OEM_7, VK_OEM_MINUS, VK_OEM_PLUS,
                    VK_OEM_COMMA, VK_OEM_PERIOD, VK_OEM_102})
    {
        const auto vk   = static_cast<std::uint8_t>(key);
        const auto scan = PositionalScanCode(vk);
        ASSERT_NE(scan, 0) << int(vk);
        EXPECT_EQ(PositionalKey(vk, scan, false), vk);
    }
    EXPECT_EQ(PositionalScanCode('A'), 0);
}
