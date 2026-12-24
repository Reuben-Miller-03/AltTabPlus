#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace AltTabPlus::Input
{
    // Which side of a modifier family (Ctrl, Alt, Shift, Win) a chord requires.
    enum class Side : std::uint8_t
    {
        None,   // neither key may be held
        Either, // left, right or both
        Left,   // left held, right not
        Right,  // right held, left not
    };

    struct ModifierSpec
    {
        Side ctrl  = Side::None;
        Side alt   = Side::None;
        Side shift = Side::None;
        Side win   = Side::None;

        bool operator==(const ModifierSpec&) const = default;
    };

    // Which of the eight modifier keys are physically held right now.
    struct ModifierState
    {
        bool leftCtrl   = false;
        bool rightCtrl  = false;
        bool leftAlt    = false;
        bool rightAlt   = false;
        bool leftShift  = false;
        bool rightShift = false;
        bool leftWin    = false;
        bool rightWin   = false;

        bool operator==(const ModifierState&) const = default;
        bool Any() const noexcept
        {
            return leftCtrl || rightCtrl || leftAlt || rightAlt || leftShift || rightShift || leftWin || rightWin;
        }
    };

    // A keyboard shortcut: modifiers, an optional extra key that must be held (e.g. Caps Lock
    // for "CapsLock+Tab"), and the trigger key.
    struct KeyChord
    {
        ModifierSpec modifiers;
        std::uint8_t holdKey = 0; // virtual key that must be held, 0 = none
        std::uint8_t key     = 0; // trigger virtual key, 0 = invalid chord

        bool IsValid() const noexcept { return key != 0; }
        bool operator==(const KeyChord&) const = default;
    };

    // The chord a shortcut recorder saw: `vk` pressed with these modifiers held (either side
    // counts) and, optionally, a non-modifier hold key.
    KeyChord ChordFromRecording(std::uint8_t vk, const ModifierState& held, std::uint8_t holdKey = 0) noexcept;

    // True if the held modifiers satisfy the spec.
    bool ModifiersMatch(const ModifierSpec& spec, const ModifierState& held) noexcept;

    // As ModifiersMatch, but families set in `ignore` (other than Side::None) are not checked.
    // Used while the switcher is open, where the modifiers that opened it (e.g. Alt) are
    // still held: "Tab" then matches while Alt is down.
    bool ModifiersMatchIgnoring(const ModifierSpec& spec, const ModifierState& held,
                                const ModifierSpec& ignore) noexcept;

    // True if some key state would satisfy both chords.
    bool ChordsOverlap(const KeyChord& a, const KeyChord& b) noexcept;

    bool IsModifierKey(std::uint8_t vk) noexcept;

    // OEM punctuation keys are named by position: "Backtick" is the key
    // left of 1 on every layout, which is VK_OEM_3 only on US-style layouts (VK_OEM_8 on UK, where
    // VK_OEM_3 is the '@ key). PositionalKey turns a key press into the virtual key the US layout
    // has at that scan code, for OEM keys only; letters, digits and named keys keep their virtual
    // key, so "Ctrl+M" still means M on AZERTY. Pure and allocation-free (it runs in the hook).
    std::uint8_t PositionalKey(std::uint8_t vk, std::uint16_t scanCode, bool extended) noexcept;
    bool IsOemKey(std::uint8_t vk) noexcept;
    // The scan code of a positional OEM key (the inverse of PositionalKey), 0 for other keys.
    std::uint16_t PositionalScanCode(std::uint8_t vk) noexcept;

    struct ChordParseResult
    {
        std::optional<KeyChord> chord;
        std::string error; // set when chord is empty

        explicit operator bool() const noexcept { return chord.has_value(); }
    };

    // Parses text like "Alt+Tab", "LeftAlt+Shift+Tab", "RightCtrl+F1", "CapsLock+Tab",
    // "Ctrl+Backtick". Case-insensitive; spaces around '+' are ignored. Use "Plus" for the
    // '+' key.
    ChordParseResult ParseChord(std::string_view text);

    // Canonical text, e.g. "Ctrl+Alt+Shift+Win+Tab". ParseChord(FormatChord(c)) == c.
    std::string FormatChord(const KeyChord& chord);

    // Key names, as used in chords ("Tab", "F5", "A", "Backtick", "CapsLock").
    std::optional<std::uint8_t> ParseKeyName(std::string_view name);
    std::string KeyName(std::uint8_t vk);
}
