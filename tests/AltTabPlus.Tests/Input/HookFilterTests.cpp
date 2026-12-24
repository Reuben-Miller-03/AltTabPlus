#include <gtest/gtest.h>

#include <Windows.h>

#include <atomic>
#include <vector>

#include "AltTabPlus.Input/HookFilter.h"

using namespace AltTabPlus::Input;

namespace
{
    class HookFilterTest : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            RegisterBuiltInCommands(registry);
            UseKeymap(DefaultWindowsKeymap());
        }

        void UseKeymap(const Keymap& keymap) { filter.SetBindings(CompiledKeymap::Compile(keymap, registry).Global()); }

        HookDecision Down(std::uint8_t vk, bool injected = false, std::uintptr_t extra = 0)
        {
            return Record(filter.Process({vk, true, injected, extra, ++time}));
        }
        HookDecision Up(std::uint8_t vk, bool injected = false, std::uintptr_t extra = 0)
        {
            return Record(filter.Process({vk, false, injected, extra, ++time}));
        }
        // A key as a real keyboard reports it: virtual key from the layout, plus its scan code.
        HookDecision DownAt(std::uint8_t vk, std::uint16_t scan)
        {
            return Record(filter.Process({vk, true, false, 0, ++time, scan}));
        }
        HookDecision UpAt(std::uint8_t vk, std::uint16_t scan)
        {
            return Record(filter.Process({vk, false, false, 0, ++time, scan}));
        }

        // Press and release.
        void Tap(std::uint8_t vk)
        {
            Down(vk);
            Up(vk);
        }

        HookDecision Record(HookDecision decision)
        {
            if (decision.post.type != InputEventType::None)
            {
                posted.push_back(decision.post);
            }
            if (decision.injectMask)
            {
                ++masks;
            }
            return decision;
        }

        CommandIndex Id(std::string_view id) const { return registry.Find(id).value(); }

        CommandRegistry registry;
        std::atomic<bool> open{false};
        HookFilter filter{open};
        std::vector<InputEvent> posted;
        int masks          = 0;
        std::uint32_t time = 0;
    };
}

TEST_F(HookFilterTest, AltTabOpensAndAltReleaseCloses)
{
    EXPECT_FALSE(Down(VK_LMENU).swallow) << "Alt itself always passes";

    const HookDecision tab = Down(VK_TAB);
    EXPECT_TRUE(tab.swallow);
    EXPECT_TRUE(tab.injectMask) << "so releasing Alt won't open the app's menu bar";
    ASSERT_EQ(tab.post.type, InputEventType::Command);
    EXPECT_EQ(tab.post.command, Id(CommandIds::Open));
    EXPECT_TRUE(tab.post.modifiers.leftAlt);
    EXPECT_EQ(tab.post.anchor.alt, Side::Either);
    EXPECT_TRUE(open.load());

    EXPECT_TRUE(Up(VK_TAB).swallow) << "matching key-up is swallowed too";

    const HookDecision altUp = Up(VK_LMENU);
    EXPECT_FALSE(altUp.swallow);
    EXPECT_EQ(altUp.post.type, InputEventType::Released);
    EXPECT_FALSE(open.load());
}

TEST_F(HookFilterTest, KeysWhileOpenAreSwallowedAndForwarded)
{
    Down(VK_LMENU);
    Tap(VK_TAB);
    posted.clear();

    const HookDecision tab = Down(VK_TAB);
    EXPECT_TRUE(tab.swallow);
    EXPECT_FALSE(tab.injectMask) << "mask only needed once per Alt press";
    ASSERT_EQ(tab.post.type, InputEventType::KeyWhileOpen);
    EXPECT_EQ(tab.post.vk, VK_TAB);
    EXPECT_TRUE(Up(VK_TAB).swallow);

    EXPECT_TRUE(Down('F').swallow) << "letters go to search, not the app";
    EXPECT_TRUE(Up('F').swallow);
    EXPECT_TRUE(Down(VK_ESCAPE).swallow);

    ASSERT_EQ(posted.size(), 3u) << "only key-downs are forwarded";
    EXPECT_EQ(posted[1].vk, 'F');
    EXPECT_EQ(posted[2].vk, VK_ESCAPE);
}

TEST_F(HookFilterTest, AutoRepeatIsFlagged)
{
    Down(VK_LMENU);
    Down(VK_TAB);
    const HookDecision repeat = Down(VK_TAB);
    EXPECT_TRUE(repeat.post.repeat);
}

TEST_F(HookFilterTest, MaskIsSentOncePerAltPressAndResetAfterRelease)
{
    Down(VK_LMENU);
    Tap(VK_TAB);
    Tap(VK_TAB);
    Up(VK_LMENU);
    EXPECT_EQ(masks, 1);

    Down(VK_LMENU);
    Tap(VK_TAB);
    Up(VK_LMENU);
    EXPECT_EQ(masks, 2);
}

TEST_F(HookFilterTest, AltAloneBehavesNormally)
{
    EXPECT_FALSE(Down(VK_LMENU).swallow);
    EXPECT_FALSE(Up(VK_LMENU).swallow);
    EXPECT_EQ(masks, 0) << "Alt tapped alone must still open the menu bar as usual";
    EXPECT_TRUE(posted.empty());
}

TEST_F(HookFilterTest, OtherAltChordsPassThrough)
{
    Down(VK_LMENU);
    EXPECT_FALSE(Down(VK_F4).swallow) << "Alt+F4 isn't ours";
    Up(VK_F4);
    Up(VK_LMENU);
    EXPECT_TRUE(posted.empty());
    EXPECT_EQ(masks, 0);
}

TEST_F(HookFilterTest, TabWithoutAltPassesThrough)
{
    EXPECT_FALSE(Down(VK_TAB).swallow);
    EXPECT_FALSE(Up(VK_TAB).swallow);
    EXPECT_TRUE(posted.empty());
}

TEST_F(HookFilterTest, ShiftAltTabOpensReverseAndShiftDoesNotAnchor)
{
    Down(VK_LMENU);
    Down(VK_LSHIFT);
    const HookDecision tab = Down(VK_TAB);
    EXPECT_EQ(tab.post.command, Id(CommandIds::OpenReverse));
    EXPECT_EQ(tab.post.anchor.alt, Side::Either);
    EXPECT_EQ(tab.post.anchor.shift, Side::None) << "Shift+Tab must still mean previous";

    Up(VK_TAB);
    Up(VK_LSHIFT);
    EXPECT_TRUE(open.load()) << "Alt still held";
    Up(VK_LMENU);
    EXPECT_FALSE(open.load());
}

TEST_F(HookFilterTest, StickyModeStaysOpenUntilTheEngineCloses)
{
    Down(VK_LCONTROL);
    Down(VK_LMENU);
    const HookDecision tab = Down(VK_TAB);
    EXPECT_EQ(tab.post.command, Id(CommandIds::OpenSticky));
    EXPECT_TRUE(filter.IsSticky());
    Up(VK_TAB);
    Up(VK_LMENU);
    Up(VK_LCONTROL);
    EXPECT_TRUE(open.load()) << "sticky: releasing modifiers doesn't close";

    const HookDecision enter = Down(VK_RETURN);
    EXPECT_TRUE(enter.swallow);
    EXPECT_EQ(enter.post.type, InputEventType::KeyWhileOpen);
    EXPECT_EQ(enter.post.anchor, ModifierSpec{}) << "no anchor in sticky mode";
    Up(VK_RETURN);

    open.store(false); // engine closes on Enter
    EXPECT_FALSE(Down('A').swallow);
    EXPECT_FALSE(Up('A').swallow);
}

TEST_F(HookFilterTest, EngineCloseWhileAltHeldThenTabReopens)
{
    Down(VK_LMENU);
    Tap(VK_TAB);
    Down(VK_ESCAPE);
    Up(VK_ESCAPE);
    open.store(false); // engine handled Escape
    posted.clear();

    const HookDecision tab = Down(VK_TAB);
    EXPECT_TRUE(tab.swallow);
    EXPECT_EQ(tab.post.type, InputEventType::Command);
    EXPECT_TRUE(open.load());
}

TEST_F(HookFilterTest, BothAltsMustBeReleasedToClose)
{
    Down(VK_LMENU);
    Down(VK_RMENU);
    // Alt+Tab with both Alts held still matches "Alt" (either side).
    Tap(VK_TAB);
    ASSERT_TRUE(open.load());
    Up(VK_LMENU);
    EXPECT_TRUE(open.load());
    Up(VK_RMENU);
    EXPECT_FALSE(open.load());
}

TEST_F(HookFilterTest, KeyPressedBeforeOpeningIsReleasedNormally)
{
    EXPECT_FALSE(Down('A').swallow); // app sees A down
    Down(VK_LMENU);
    Tap(VK_TAB);
    ASSERT_TRUE(open.load());
    EXPECT_FALSE(Up('A').swallow) << "app must see A up, or A sticks";
}

TEST_F(HookFilterTest, InjectedInputNeverTriggers)
{
    Down(VK_LMENU, true);
    const HookDecision tab = Down(VK_TAB, true);
    EXPECT_FALSE(tab.swallow);
    EXPECT_TRUE(posted.empty());
    EXPECT_FALSE(open.load());
    Up(VK_TAB, true);
    Up(VK_LMENU, true);
    EXPECT_FALSE(filter.State().Modifiers().Any()) << "injected modifiers are still tracked";
}

TEST_F(HookFilterTest, InjectedModifiersAreTrackedForRealChords)
{
    // e.g. a remapping tool injects Alt, then the user presses Tab.
    Down(VK_LMENU, true);
    EXPECT_TRUE(Down(VK_TAB).swallow);
    EXPECT_TRUE(open.load());
}

TEST_F(HookFilterTest, OwnMaskKeyPassesAndProbeIsSwallowed)
{
    const HookDecision mask = Down(kMaskKey, true, kMaskSignature);
    EXPECT_FALSE(mask.swallow);
    EXPECT_FALSE(mask.probeSeen);

    const HookDecision probe = Down(kMaskKey, true, kProbeSignature);
    EXPECT_TRUE(probe.swallow);
    EXPECT_TRUE(probe.probeSeen);
    EXPECT_TRUE(posted.empty());
}

TEST_F(HookFilterTest, PassThroughCheckLeavesChordAlone)
{
    bool excluded = true;
    filter.SetPassThroughCheck([&] { return excluded; });
    Down(VK_LMENU);
    EXPECT_FALSE(Down(VK_TAB).swallow) << "excluded app gets the real Alt+Tab";
    EXPECT_FALSE(Up(VK_TAB).swallow);
    EXPECT_FALSE(open.load());
    EXPECT_EQ(masks, 0);

    excluded = false;
    EXPECT_TRUE(Down(VK_TAB).swallow);
}

TEST_F(HookFilterTest, PassThroughCheckOnlyRunsOnChordMatch)
{
    int checks = 0;
    filter.SetPassThroughCheck(
        [&]
        {
            ++checks;
            return false;
        });
    Tap('A');
    Tap(VK_TAB);
    Down(VK_LMENU);
    Tap('B');
    EXPECT_EQ(checks, 0);
    Tap(VK_TAB);
    EXPECT_EQ(checks, 1);
}

TEST_F(HookFilterTest, WinChordRequestsMaskSoStartMenuStaysShut)
{
    Keymap keymap;
    keymap.Add("Win+Tab", CommandIds::Open);
    UseKeymap(keymap);
    Down(VK_LWIN);
    EXPECT_TRUE(Down(VK_TAB).injectMask);
    Up(VK_TAB);
    Up(VK_LWIN);
    EXPECT_FALSE(open.load());
}

TEST_F(HookFilterTest, ModifierlessOpenerBehavesAsSticky)
{
    Keymap keymap;
    keymap.Add("F12", CommandIds::Open);
    UseKeymap(keymap);
    Tap(VK_F12);
    EXPECT_TRUE(open.load());
    EXPECT_TRUE(filter.IsSticky());
    EXPECT_EQ(masks, 0) << "no Alt/Win held";
}

TEST_F(HookFilterTest, CapsLockHoldKeyChordAnchorsOnTheHoldKey)
{
    Keymap keymap;
    keymap.Add("CapsLock+Tab", CommandIds::Open);
    UseKeymap(keymap);
    EXPECT_TRUE(Down(VK_CAPITAL).swallow) << "held back until we know if a chord uses it";
    EXPECT_TRUE(Down(VK_CAPITAL).swallow) << "auto-repeat too";
    const HookDecision tab = Down(VK_TAB);
    EXPECT_TRUE(tab.swallow);
    EXPECT_TRUE(open.load());
    EXPECT_FALSE(filter.IsSticky()) << "the hold key anchors the switcher";
    EXPECT_EQ(tab.post.anchorHold, VK_CAPITAL);
    Up(VK_TAB);
    EXPECT_TRUE(Down(VK_TAB).swallow) << "Tab again while open steps through";
    Up(VK_TAB);

    const HookDecision release = Up(VK_CAPITAL);
    EXPECT_TRUE(release.swallow);
    EXPECT_EQ(release.post.type, InputEventType::Released);
    EXPECT_EQ(release.replayKey, 0) << "Caps Lock was used, so it must not toggle";
    EXPECT_FALSE(open.load());
}

TEST_F(HookFilterTest, HoldKeyTappedAloneIsReplayed)
{
    Keymap keymap;
    keymap.Add("CapsLock+Tab", CommandIds::Open);
    UseKeymap(keymap);
    EXPECT_TRUE(Down(VK_CAPITAL).swallow);
    const HookDecision up = Up(VK_CAPITAL);
    EXPECT_TRUE(up.swallow);
    EXPECT_EQ(up.replayKey, VK_CAPITAL);
    EXPECT_TRUE(posted.empty());

    // The replayed tap comes back through the hook and must pass untouched.
    EXPECT_FALSE(Down(VK_CAPITAL, true, kReplaySignature).swallow);
    EXPECT_FALSE(Up(VK_CAPITAL, true, kReplaySignature).swallow);
    EXPECT_FALSE(filter.State().IsHeld(VK_CAPITAL));
}

TEST_F(HookFilterTest, OtherKeysPassWhileHoldKeyIsHeld)
{
    Keymap keymap;
    keymap.Add("CapsLock+Tab", CommandIds::Open);
    UseKeymap(keymap);
    Down(VK_CAPITAL);
    EXPECT_FALSE(Down('A').swallow);
    EXPECT_FALSE(Up('A').swallow);
    EXPECT_EQ(Up(VK_CAPITAL).replayKey, VK_CAPITAL) << "no chord fired, so it still toggles";
    EXPECT_FALSE(open.load());
}

TEST_F(HookFilterTest, HoldKeyWithoutBindingsIsLeftAlone)
{
    EXPECT_FALSE(Down(VK_CAPITAL).swallow);
    EXPECT_EQ(Up(VK_CAPITAL).replayKey, 0);
}

TEST_F(HookFilterTest, HoldKeyChordThatDoesNotOpenStillSuppressesTheTap)
{
    Keymap keymap;
    keymap.Add("CapsLock+Tab", CommandIds::Open);
    keymap.Add("CapsLock+Q", CommandIds::OpenCurrentApp);
    UseKeymap(keymap);
    Down(VK_CAPITAL);
    Down('Q');
    EXPECT_TRUE(open.load());
    Up('Q');
    EXPECT_EQ(Up(VK_CAPITAL).replayKey, 0);
}

TEST_F(HookFilterTest, InjectedHoldKeyIsNotHeldBack)
{
    Keymap keymap;
    keymap.Add("CapsLock+Tab", CommandIds::Open);
    UseKeymap(keymap);
    EXPECT_FALSE(Down(VK_CAPITAL, true).swallow);
    EXPECT_EQ(Up(VK_CAPITAL, true).replayKey, 0);
}

TEST_F(HookFilterTest, ResetForgetsHeldKeys)
{
    Down(VK_LMENU);
    filter.Reset();
    EXPECT_FALSE(Down(VK_TAB).swallow) << "Alt no longer considered held";
}

TEST_F(HookFilterTest, RecordingSwallowsChordsAndReportsThem)
{
    filter.SetRecording(true);
    EXPECT_FALSE(Down(VK_LMENU).swallow) << "modifiers still pass";
    const HookDecision tab = Down(VK_TAB);
    EXPECT_TRUE(tab.swallow);
    EXPECT_TRUE(tab.injectMask) << "releasing Alt mustn't open a menu";
    EXPECT_FALSE(open.load()) << "Alt+Tab is recorded, not acted on";
    ASSERT_EQ(posted.size(), 1u);
    EXPECT_EQ(posted[0].type, InputEventType::Recorded);
    EXPECT_EQ(posted[0].vk, VK_TAB);
    EXPECT_TRUE(posted[0].modifiers.leftAlt);
    EXPECT_FALSE(Down(VK_TAB).post.type == InputEventType::Recorded) << "auto-repeat isn't recorded again";
    EXPECT_TRUE(Up(VK_TAB).swallow);
    EXPECT_EQ(Up(VK_LMENU).post.type, InputEventType::RecordReleased);

    filter.SetRecording(false);
    EXPECT_FALSE(Down(VK_TAB).swallow);
}

TEST_F(HookFilterTest, RecordingReportsAHeldNonModifierAsHoldKey)
{
    filter.SetRecording(true);
    Down(VK_CAPITAL);
    const HookDecision tab = Down(VK_TAB);
    EXPECT_EQ(tab.post.anchorHold, VK_CAPITAL);
    const KeyChord chord = ChordFromRecording(tab.post.vk, tab.post.modifiers, tab.post.anchorHold);
    EXPECT_EQ(FormatChord(chord), "CapsLock+Tab");
    Up(VK_TAB);
    EXPECT_EQ(Up(VK_CAPITAL).replayKey, 0) << "Caps Lock doesn't toggle while recording";
}

TEST_F(HookFilterTest, ForgottenRecordingGivesTheKeyboardBack)
{
    filter.SetRecording(true);
    EXPECT_TRUE(Down('A').swallow);
    Up('A');
    time += HookFilter::kRecordingIdleMs + 1;
    EXPECT_FALSE(Down('B').swallow);
    EXPECT_FALSE(filter.IsRecording());
}

TEST_F(HookFilterTest, InjectedKeysAreNotRecorded)
{
    filter.SetRecording(true);
    EXPECT_FALSE(Down('A', true).swallow);
    EXPECT_TRUE(posted.empty());
}

TEST(ChordFromRecording, EitherSideAndHoldKey)
{
    ModifierState held;
    held.rightCtrl = true;
    held.leftShift = true;
    EXPECT_EQ(FormatChord(ChordFromRecording('K', held)), "Ctrl+Shift+K");
    EXPECT_EQ(ChordFromRecording(VK_CAPITAL, {}, VK_CAPITAL).holdKey, 0) << "a key isn't its own hold key";
}

// ---- Layout-independent keys ------------------------------------------
// Recorded events: the key left of 1 is scan 0x29 everywhere; its virtual key depends on the layout.

TEST_F(HookFilterTest, AltBacktickOnUkLayoutOpensCurrentApp)
{
    Down(VK_LMENU);
    const HookDecision key = DownAt(VK_OEM_8, 0x29); // UK: `¬ key
    EXPECT_TRUE(key.swallow);
    ASSERT_EQ(key.post.type, InputEventType::Command);
    EXPECT_EQ(key.post.command, Id(CommandIds::OpenCurrentApp));
    EXPECT_EQ(key.post.vk, VK_OEM_3) << "named by position";
    EXPECT_EQ(key.post.textVk, VK_OEM_8) << "typed text uses the layout's own key";
    EXPECT_TRUE(UpAt(VK_OEM_8, 0x29).swallow);
    Up(VK_LMENU);
}

TEST_F(HookFilterTest, UkAtKeyIsNotBacktick)
{
    Down(VK_LMENU);
    const HookDecision key = DownAt(VK_OEM_3, 0x28); // UK: '@ key reports VK_OEM_3
    EXPECT_FALSE(key.swallow);
    EXPECT_EQ(key.post.type, InputEventType::None);
    UpAt(VK_OEM_3, 0x28);
    Up(VK_LMENU);
}

TEST_F(HookFilterTest, AltBacktickOnGermanLayoutOpensCurrentApp)
{
    Down(VK_LMENU);
    const HookDecision key = DownAt(VK_OEM_5, 0x29); // German: ^ key
    ASSERT_EQ(key.post.type, InputEventType::Command);
    EXPECT_EQ(key.post.command, Id(CommandIds::OpenCurrentApp));
    UpAt(VK_OEM_5, 0x29);
    Up(VK_LMENU);
}

TEST_F(HookFilterTest, BacktickWhileOpenOnUkLayoutMovesOn)
{
    Down(VK_LMENU);
    DownAt(VK_OEM_8, 0x29);
    UpAt(VK_OEM_8, 0x29);
    posted.clear();
    const HookDecision again = DownAt(VK_OEM_8, 0x29);
    EXPECT_TRUE(again.swallow);
    EXPECT_NE(again.post.type, InputEventType::None) << "reaches the engine";
    EXPECT_EQ(again.post.vk, VK_OEM_3);
    UpAt(VK_OEM_8, 0x29);
    Up(VK_LMENU);
}

TEST_F(HookFilterTest, FastSearchOpensOnTheFirstLetterAndClosesOnRelease)
{
    filter.SetFastSearch(VK_RCONTROL, Id(CommandIds::FastSearch));
    EXPECT_FALSE(Down(VK_RCONTROL).swallow);
    const HookDecision c = Down('C');
    EXPECT_TRUE(c.swallow);
    ASSERT_EQ(c.post.type, InputEventType::Command);
    EXPECT_EQ(c.post.command, Id(CommandIds::FastSearch));
    EXPECT_TRUE(c.post.fastSearch);
    EXPECT_FALSE(c.post.modifiers.Any()) << "the key types as if nothing were held";
    EXPECT_EQ(c.post.anchor.ctrl, Side::Right);
    Up('C');
    const HookDecision w = Down('W');
    EXPECT_EQ(w.post.type, InputEventType::KeyWhileOpen);
    EXPECT_TRUE(w.post.fastSearch);
    EXPECT_FALSE(w.post.modifiers.Any()) << "Ctrl+W must not close a window here";
    Up('W');
    EXPECT_EQ(Up(VK_RCONTROL).post.type, InputEventType::Released);
    EXPECT_FALSE(open.load());
}

TEST_F(HookFilterTest, FastSearchLeavesOtherChordsAlone)
{
    filter.SetFastSearch(VK_RMENU, Id(CommandIds::FastSearch));
    // AltGr: Windows reports left Ctrl with right Alt.
    Down(VK_LCONTROL);
    Down(VK_RMENU);
    EXPECT_FALSE(Down('Q').swallow) << "AltGr+Q types @ on a German keyboard";
    Up('Q');
    Up(VK_RMENU);
    Up(VK_LCONTROL);
    Down(VK_RMENU);
    EXPECT_FALSE(Down(VK_F4).swallow) << "only keys that type";
    Up(VK_F4);
    EXPECT_TRUE(Down(VK_TAB).swallow) << "Alt+Tab still opens the normal switcher";
    EXPECT_FALSE(posted.back().fastSearch);
    Up(VK_TAB);
    Up(VK_RMENU);
    Down(VK_LCONTROL);
    EXPECT_FALSE(Down('C').swallow) << "the other Ctrl still copies";
}

TEST_F(HookFilterTest, FastSearchWithCapsLockKeepsTheTap)
{
    filter.SetFastSearch(VK_CAPITAL, Id(CommandIds::FastSearch));
    EXPECT_TRUE(Down(VK_CAPITAL).swallow);
    EXPECT_EQ(Up(VK_CAPITAL).replayKey, VK_CAPITAL) << "tapped alone it still toggles";
    Down(VK_CAPITAL);
    EXPECT_EQ(Down('C').post.anchorHold, VK_CAPITAL);
    Up('C');
    const HookDecision up = Up(VK_CAPITAL);
    EXPECT_EQ(up.replayKey, 0);
    EXPECT_EQ(up.post.type, InputEventType::Released);
}
