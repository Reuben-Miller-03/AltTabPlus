#include "KeyText.h"

#include <array>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"

namespace AltTabPlus::Input
{
    namespace
    {
        // ToUnicodeEx flag (Windows 10 1607+): don't change the keyboard state, so a dead key
        // isn't left pending.
        constexpr UINT kNoStateChange = 0x4;

        using KeyState = std::array<BYTE, 256>;

        KeyState StateFor(const ModifierState& modifiers)
        {
            KeyState state{};
            if (modifiers.leftShift || modifiers.rightShift)
            {
                state[VK_SHIFT]                                    = 0x80;
                state[modifiers.leftShift ? VK_LSHIFT : VK_RSHIFT] = 0x80;
            }
            if (modifiers.rightAlt) // AltGr: Windows reports it as Ctrl+Alt
            {
                state[VK_CONTROL] = state[VK_LCONTROL] = 0x80;
                state[VK_MENU] = state[VK_RMENU] = 0x80;
            }
            if (GetKeyState(VK_CAPITAL) & 1)
            {
                state[VK_CAPITAL] = 0x01;
            }
            return state;
        }

        // The names printed on keys differ by language ("Strg", "Maj"); letters, digits and F keys
        // don't. Files and commands always use the English names (FormatChord).
        std::wstring KeyWord(const std::string& name)
        {
            struct Word
            {
                const char* name;
                const char* id;
                const wchar_t* english;
            };
            static constexpr Word kWords[] = {
                {"Ctrl", "key.ctrl", L"Ctrl"},
                {"LeftCtrl", "key.leftCtrl", L"Left Ctrl"},
                {"RightCtrl", "key.rightCtrl", L"Right Ctrl"},
                {"Alt", "key.alt", L"Alt"},
                {"LeftAlt", "key.leftAlt", L"Left Alt"},
                {"RightAlt", "key.rightAlt", L"Right Alt"},
                {"Shift", "key.shift", L"Shift"},
                {"LeftShift", "key.leftShift", L"Left Shift"},
                {"RightShift", "key.rightShift", L"Right Shift"},
                {"Tab", "key.tab", L"Tab"},
                {"Enter", "key.enter", L"Enter"},
                {"Escape", "key.escape", L"Esc"},
                {"Space", "key.space", L"Space"},
                {"Backspace", "key.backspace", L"Backspace"},
                {"Delete", "key.delete", L"Delete"},
                {"Insert", "key.insert", L"Insert"},
                {"Home", "key.home", L"Home"},
                {"End", "key.end", L"End"},
                {"PageUp", "key.pageUp", L"Page Up"},
                {"PageDown", "key.pageDown", L"Page Down"},
                {"Left", "key.left", L"Left"},
                {"Right", "key.right", L"Right"},
                {"Up", "key.up", L"Up"},
                {"Down", "key.down", L"Down"},
                {"CapsLock", "key.capsLock", L"Caps Lock"},
                {"NumLock", "key.numLock", L"Num Lock"},
                {"ScrollLock", "key.scrollLock", L"Scroll Lock"},
                {"PrintScreen", "key.printScreen", L"Print Screen"},
                {"Pause", "key.pause", L"Pause"},
                {"Menu", "key.menu", L"Menu"},
            };
            for (const auto& word : kWords)
            {
                if (name == word.name)
                    return Common::Tr(word.id, word.english);
            }
            return Common::ToUtf16(name);
        }

        std::wstring Clean(const wchar_t* text, int length)
        {
            std::wstring result;
            for (int i = 0; i < length; ++i)
            {
                if (text[i] >= 0x20 && text[i] != 0x7F)
                    result.push_back(text[i]);
            }
            return result;
        }
    }

    std::wstring KeyText::Translate(std::uint8_t vk, const ModifierState& modifiers, HKL layout)
    {
        const bool ctrl = (modifiers.leftCtrl || modifiers.rightCtrl) && !modifiers.rightAlt;
        if (ctrl || modifiers.leftWin || modifiers.rightWin)
        {
            m_dead.reset();
            return {};
        }

        const KeyState state = StateFor(modifiers);
        const UINT scan      = MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC, layout);
        wchar_t buffer[8]    = {};
        int length =
            ToUnicodeEx(vk, scan, state.data(), buffer, static_cast<int>(std::size(buffer)), kNoStateChange, layout);
        if (length < 0)
        {
            m_dead = DeadKey{vk, modifiers, layout}; // wait for the next key
            return {};
        }
        if (length == 0)
        {
            return {};
        }
        if (m_dead && m_dead->layout == layout)
        {
            // Replay the dead key and this key for real (on this thread only) to compose them.
            // Keys that don't combine come back as the accent followed by the key.
            const KeyState deadState = StateFor(m_dead->modifiers);
            const UINT deadScan      = MapVirtualKeyExW(m_dead->vk, MAPVK_VK_TO_VSC, layout);
            wchar_t ignored[8]       = {};
            ToUnicodeEx(m_dead->vk, deadScan, deadState.data(), ignored, static_cast<int>(std::size(ignored)), 0,
                        layout);
            length = ToUnicodeEx(vk, scan, state.data(), buffer, static_cast<int>(std::size(buffer)), 0, layout);
            if (length < 0)
            {
                // Two dead keys: the second gave its own character; clear the pending one.
                ToUnicodeEx(vk, scan, state.data(), ignored, static_cast<int>(std::size(ignored)), 0, layout);
                length = 1;
            }
        }
        m_dead.reset();
        return Clean(buffer, length);
    }

    HKL KeyboardLayoutOf(HWND window)
    {
        const DWORD thread = window ? GetWindowThreadProcessId(window, nullptr) : 0;
        return GetKeyboardLayout(thread);
    }

    std::wstring KeyLabel(std::uint8_t vk, HKL layout)
    {
        const std::uint16_t scan = PositionalScanCode(vk);
        if (scan == 0)
        {
            return {};
        }
        const UINT layoutVk = MapVirtualKeyExW(scan, MAPVK_VSC_TO_VK, layout);
        // The high bit marks a dead key; the character is still the one printed on it.
        const auto ch = static_cast<wchar_t>(MapVirtualKeyExW(layoutVk, MAPVK_VK_TO_CHAR, layout) & 0xFFFF);
        if (layoutVk == 0 || ch < 0x21 || ch == 0x7F)
        {
            return {};
        }
        return std::wstring(1, ch);
    }

    std::wstring DisplayChord(const KeyChord& chord, HKL layout)
    {
        const std::string text   = FormatChord(chord);
        const std::wstring label = chord.key != 0 && layout ? KeyLabel(chord.key, layout) : std::wstring();
        std::wstring out;
        std::size_t start = 0;
        while (true)
        {
            const auto plus = text.find('+', start); // never a key's own name (that's "Equals")
            if (plus == std::string::npos)
            {
                out += !label.empty() ? label : KeyWord(text.substr(start));
                return out;
            }
            out += KeyWord(text.substr(start, plus - start)) + L"+";
            start = plus + 1;
        }
    }
}
