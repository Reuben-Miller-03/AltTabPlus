#pragma once

#include <cstdint>

#include "Commands.h"
#include "KeyChord.h"

namespace AltTabPlus::Input
{
    enum class InputEventType : std::uint8_t
    {
        None,
        Command,        // a global chord fired `command`
        KeyWhileOpen,   // a key was pressed while the switcher was open (look it up in the while-open keymap)
        Released,       // the modifiers that opened a non-sticky switcher were released: activate the selection
        Recorded,       // recording: `vk` was pressed with `modifiers` (and hold key `anchorHold`) held
        RecordReleased, // recording: every key is up again after something was recorded
    };

    // Sent from the keyboard hook thread to the engine through a lock-free queue, so it is a
    // small trivially-copyable value.
    struct InputEvent
    {
        InputEventType type = InputEventType::None;
        std::uint8_t vk     = 0; // by position for OEM keys (PositionalKey); what bindings match
        std::uint8_t textVk = 0; // the virtual key the keyboard layout reported, for typed text
        bool down           = false;
        bool repeat         = false;          // key auto-repeat
        ModifierState modifiers;              // modifiers held after this event
        ModifierSpec anchor;                  // modifiers that keep the switcher open (empty when sticky)
        std::uint8_t anchorHold = 0;          // hold key that keeps the switcher open (0 = none)
        CommandIndex command    = kNoCommand; // for Command events
        std::uint32_t time      = 0;          // event time in ms (KBDLLHOOKSTRUCT::time)
        // Fast search: a letter typed with the fast search key held. `modifiers` leaves that key
        // out, so the letter types as if nothing were held.
        bool fastSearch = false;
    };
}
