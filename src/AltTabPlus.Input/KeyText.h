#pragma once

#include <Windows.h>

#include <cstdint>
#include <optional>
#include <string>

#include "KeyChord.h"

namespace AltTabPlus::Input
{
    // Turns key presses seen by the hook into the text they type, using a given keyboard layout
    // (the foreground app's), so search works with any layout: French, Russian, Greek, … Dead
    // keys (´ then e → é) are composed across two presses. IME languages (Chinese, Japanese,
    // Korean) need a real text box instead; see the switcher's "search.focus" command.
    //
    // The anchor modifiers (e.g. Alt held for Alt+Tab) are ignored, so typing with Alt still
    // down gives plain letters. Ctrl and Win chords aren't text. Right Alt is AltGr. Runs on the
    // engine thread; never call it from the hook itself (it would disturb dead-key state).
    class KeyText
    {
    public:
        std::wstring Translate(std::uint8_t vk, const ModifierState& modifiers, HKL layout);
        void Reset() noexcept { m_dead.reset(); }

    private:
        struct DeadKey
        {
            std::uint8_t vk = 0;
            ModifierState modifiers;
            HKL layout = nullptr;
        };
        std::optional<DeadKey> m_dead;
    };

    // The keyboard layout of the thread that owns `window` (the foreground window, usually).
    HKL KeyboardLayoutOf(HWND window);

    // What a positional OEM key (see PositionalKey) is labelled on `layout`, e.g. "`" for
    // Backtick on US and UK, "^" on German, "²" on French. Empty for other keys, or when the
    // layout has no character there.
    std::wstring KeyLabel(std::uint8_t vk, HKL layout);

    // A chord as the user should see it: FormatChord with the key names in the user's language
    // ("Strg+Bild auf") and an OEM trigger key shown by its label
    // on `layout` ("Alt+^" on German for Alt+Backtick; a null layout gives the names). Not parseable;
    // use FormatChord for files.
    std::wstring DisplayChord(const KeyChord& chord, HKL layout);
}
