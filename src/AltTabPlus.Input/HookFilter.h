#pragma once

#include <atomic>
#include <bitset>
#include <cstdint>
#include <functional>
#include <vector>

#include "InputEvent.h"
#include "KeyboardState.h"
#include "Keymap.h"

namespace AltTabPlus::Input
{
    // Unassigned virtual key used for the menu-bar mask and watchdog probes (as PowerToys does).
    inline constexpr std::uint8_t kMaskKey = 0xE8;
    // dwExtraInfo values that mark keys we injected ourselves.
    inline constexpr std::uintptr_t kMaskSignature   = 0x41545001; // "ATP" + 1: let through to Windows
    inline constexpr std::uintptr_t kProbeSignature  = 0x41545002; // "ATP" + 2: watchdog probe, swallowed
    inline constexpr std::uintptr_t kReplaySignature = 0x41545003; // "ATP" + 3: a replayed hold key, let through

    struct HookKeyEvent
    {
        std::uint8_t vk          = 0;
        bool down                = false;
        bool injected            = false;
        std::uintptr_t extraInfo = 0;
        std::uint32_t time       = 0;
        std::uint16_t scanCode   = 0;     // KBDLLHOOKSTRUCT::scanCode; OEM keys match by it (PositionalKey)
        bool extended            = false; // LLKHF_EXTENDED
    };

    struct HookDecision
    {
        bool swallow           = false; // return non-zero from the hook so nobody else sees the key
        bool injectMask        = false; // send a kMaskKey tap now, so releasing Alt/Win doesn't open a menu
        bool probeSeen         = false; // a watchdog probe came through
        std::uint8_t replayKey = 0;     // send a tap of this key now (a hold key that was tapped alone)
        InputEvent post;                // send to the engine unless post.type == None
    };

    // Everything the keyboard hook decides, without touching Windows.
    // Runs on the hook thread; must stay fast and allocation-free.
    //
    // Rules:
    //  - Modifier keys always pass (holding Alt alone behaves exactly as normal).
    //  - Closed: a global chord swallows its key, posts its command and, for opening commands,
    //    marks the switcher open.
    //  - Open: every non-modifier key is swallowed and posted for the engine to look up.
    //  - A non-sticky switcher closes (and posts Released) when its anchor modifiers are released.
    //  - A key-up is swallowed only if its key-down was, so apps never see a stuck key.
    //  - Injected input (other than our own probe) never triggers anything.
    //  - The first swallowed key while Alt or Win is held requests a mask key, so releasing
    //    Alt doesn't activate a menu bar and releasing Win doesn't open Start.
    //  - Hold keys (non-modifier keys used like modifiers, e.g. Caps Lock in CapsLock+Tab) are
    //    swallowed while held, so they don't do their own thing. If no chord used them, releasing
    //    them asks for a replayed tap, so tapping Caps Lock alone still toggles it. A switcher
    //    opened by a hold-key chord is anchored by the hold key: releasing it closes the switcher.
    //  - Fast search: a character typed while only the fast search key is held opens the switcher
    //    and starts the search; that key is then the anchor, so releasing it switches.
    //  - Recording (the shortcut recorder): every real non-modifier key press is swallowed and
    //    posted as Recorded instead of doing anything, so Alt+Tab or Win+E can be recorded
    //    without acting; RecordReleased follows once every key is up. Recording switches itself
    //    off after kRecordingIdleMs without a key, so a forgotten recorder can't eat the keyboard.
    class HookFilter
    {
    public:
        // `open` is shared with the engine, which clears it when it closes the switcher.
        explicit HookFilter(std::atomic<bool>& open) noexcept : m_open(open) {}

        // Global bindings from CompiledKeymap::Global(). Call on the hook thread.
        void SetBindings(std::vector<ResolvedBinding> globalBindings);

        // Fast search (setting search.fastKey): while `key` is held alone, typing a character opens
        // the switcher with `command` and that character, and letting go switches. `key` is a right
        // modifier (VK_RCONTROL, VK_RMENU) or a hold key (VK_CAPITAL); 0 turns it off. Hook thread.
        void SetFastSearch(std::uint8_t key, CommandIndex command);

        // Called when a global chord matches; return true to let it through instead
        // (excluded foreground app, exclusive fullscreen game).
        void SetPassThroughCheck(std::function<bool()> check) { m_passThrough = std::move(check); }

        // Integration tests only: treat injected keys (other than our own mask/probe) like real
        // ones, so SendInput can drive the hook.
        void SetAcceptInjected(bool accept) noexcept { m_acceptInjected = accept; }

        // The shortcut recorder. Safe from any thread.
        static constexpr std::uint32_t kRecordingIdleMs = 20000;
        void SetRecording(bool recording) noexcept;
        bool IsRecording() const noexcept { return m_recording.load(std::memory_order_acquire); }

        HookDecision Process(const HookKeyEvent& rawEvent);

        const KeyboardState& State() const noexcept { return m_state; }
        bool IsSticky() const noexcept { return m_sticky; }

        // A mouse trigger opened the switcher: keys now go to it, and it stays open (sticky)
        // since no key holds it. Hook thread.
        void OpenFromMouse() noexcept;

        // The engine made the open switcher sticky (e.g. it became the command palette): releasing
        // the anchor keys no longer closes it. Safe from any thread; applied on the next key.
        void RequestSticky() noexcept { m_stickyRequested.store(true, std::memory_order_release); }

        // Forget held keys (e.g. after reinstalling the hook, when key-ups may have been missed).
        void Reset() noexcept;

    private:
        bool AnchorHeld() const noexcept;
        bool TakeMask() noexcept;
        InputEvent MakeEvent(InputEventType type, const HookKeyEvent& event, bool repeat) const noexcept;
        HookDecision Record(const HookKeyEvent& event, bool repeat);
        void UpdateHoldKeys();
        bool StartsFastSearch(std::uint8_t vk) const noexcept;

        std::atomic<bool>& m_open;
        std::vector<ResolvedBinding> m_bindings;
        std::function<bool()> m_passThrough;
        KeyboardState m_state;
        std::bitset<256> m_swallowedDown; // key-downs we swallowed, so we also swallow their key-ups
        std::bitset<256> m_holdKeys;      // keys some binding uses as a hold key
        std::bitset<256> m_holdPending;   // hold keys pressed while closed and held right now
        std::bitset<256> m_holdUsed;      // pending hold keys a chord has used (no tap on release)
        ModifierSpec m_anchor;
        std::uint8_t m_anchorHold  = 0; // hold key that keeps the switcher open, 0 = none
        bool m_sticky              = false;
        std::uint8_t m_fastKey     = 0; // see SetFastSearch
        CommandIndex m_fastCommand = kNoCommand;
        bool m_fast                = false; // the open switcher was opened by the fast search key
        bool m_maskSent            = false;
        bool m_acceptInjected      = false;
        std::uint8_t m_textVk      = 0; // the current event's key as the layout reported it
        std::atomic<bool> m_recording{false};
        std::atomic<bool> m_stickyRequested{false};
        std::atomic<bool> m_recordingRestarted{false}; // set by SetRecording, read by the hook
        std::uint32_t m_lastRecordTime = 0;            // event time of the last key while recording
        bool m_recorded                = false;        // something was recorded since all keys were up
    };
}
