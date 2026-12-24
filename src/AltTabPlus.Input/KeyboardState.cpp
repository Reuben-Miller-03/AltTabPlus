#include "KeyboardState.h"

#include <Windows.h>

namespace AltTabPlus::Input
{
    void KeyboardState::Update(std::uint8_t vk, bool isDown) noexcept
    {
        switch (vk)
        {
        case VK_SHIFT:
            m_held.set(VK_LSHIFT, isDown);
            m_held.set(VK_RSHIFT, isDown);
            break;
        case VK_CONTROL:
            m_held.set(VK_LCONTROL, isDown);
            m_held.set(VK_RCONTROL, isDown);
            break;
        case VK_MENU:
            m_held.set(VK_LMENU, isDown);
            m_held.set(VK_RMENU, isDown);
            break;
        default: break;
        }
        m_held.set(vk, isDown);
    }

    std::uint8_t KeyboardState::HeldNonModifierExcept(std::uint8_t vk) const noexcept
    {
        for (int key = 1; key < 256; ++key)
        {
            const auto candidate = static_cast<std::uint8_t>(key);
            if (candidate != vk && m_held.test(key) && !IsModifierKey(candidate))
            {
                return candidate;
            }
        }
        return 0;
    }

    ModifierState KeyboardState::Modifiers() const noexcept
    {
        ModifierState state;
        state.leftCtrl   = m_held.test(VK_LCONTROL);
        state.rightCtrl  = m_held.test(VK_RCONTROL);
        state.leftAlt    = m_held.test(VK_LMENU);
        state.rightAlt   = m_held.test(VK_RMENU);
        state.leftShift  = m_held.test(VK_LSHIFT);
        state.rightShift = m_held.test(VK_RSHIFT);
        state.leftWin    = m_held.test(VK_LWIN);
        state.rightWin   = m_held.test(VK_RWIN);
        return state;
    }

    bool KeyboardState::Matches(const KeyChord& chord, std::uint8_t vk) const noexcept
    {
        return chord.IsValid() && chord.key == vk && (chord.holdKey == 0 || m_held.test(chord.holdKey)) &&
               ModifiersMatch(chord.modifiers, Modifiers());
    }
}
