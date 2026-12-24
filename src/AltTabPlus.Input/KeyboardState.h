#pragma once

#include <bitset>
#include <cstdint>

#include "KeyChord.h"

namespace AltTabPlus::Input
{
    // Which keys are held, tracked purely from the key events the low-level hook receives.
    // GetAsyncKeyState isn't used: inside a WH_KEYBOARD_LL callback the system key state
    // isn't updated until the hook returns. Not thread-safe; owned by the hook thread.
    class KeyboardState
    {
    public:
        // Feed every key event. Generic VK_SHIFT/VK_CONTROL/VK_MENU (only seen from injected
        // input) update both sides.
        void Update(std::uint8_t vk, bool isDown) noexcept;

        bool IsHeld(std::uint8_t vk) const noexcept { return m_held.test(vk); }
        bool AnyHeld() const noexcept { return m_held.any(); }
        // A held non-modifier key other than `vk` (e.g. Caps Lock in CapsLock+Tab), 0 if none.
        std::uint8_t HeldNonModifierExcept(std::uint8_t vk) const noexcept;
        ModifierState Modifiers() const noexcept;

        // True if pressing `vk` now triggers `chord`.
        bool Matches(const KeyChord& chord, std::uint8_t vk) const noexcept;

        void Reset() noexcept { m_held.reset(); }

    private:
        std::bitset<256> m_held;
    };
}
