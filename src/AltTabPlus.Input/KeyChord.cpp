#include "KeyChord.h"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

namespace AltTabPlus::Input
{
    KeyChord ChordFromRecording(std::uint8_t vk, const ModifierState& held, std::uint8_t holdKey) noexcept
    {
        KeyChord chord;
        chord.key             = vk;
        chord.holdKey         = holdKey == vk ? std::uint8_t{0} : holdKey;
        chord.modifiers.ctrl  = held.leftCtrl || held.rightCtrl ? Side::Either : Side::None;
        chord.modifiers.alt   = held.leftAlt || held.rightAlt ? Side::Either : Side::None;
        chord.modifiers.shift = held.leftShift || held.rightShift ? Side::Either : Side::None;
        chord.modifiers.win   = held.leftWin || held.rightWin ? Side::Either : Side::None;
        return chord;
    }

    namespace
    {
        struct KeyNameEntry
        {
            std::uint8_t vk;
            const char* name;                   // canonical
            std::vector<const char*> aliases{}; // also accepted when parsing
        };

        const std::vector<KeyNameEntry>& KeyTable()
        {
            static const std::vector<KeyNameEntry> table = []
            {
                std::vector<KeyNameEntry> t = {
                    {VK_TAB, "Tab"},
                    {VK_RETURN, "Enter", {"Return"}},
                    {VK_ESCAPE, "Escape", {"Esc"}},
                    {VK_SPACE, "Space", {"Spacebar"}},
                    {VK_BACK, "Backspace", {"Back"}},
                    {VK_DELETE, "Delete", {"Del"}},
                    {VK_INSERT, "Insert", {"Ins"}},
                    {VK_HOME, "Home"},
                    {VK_END, "End"},
                    {VK_PRIOR, "PageUp", {"PgUp"}},
                    {VK_NEXT, "PageDown", {"PgDn"}},
                    {VK_LEFT, "Left", {"LeftArrow"}},
                    {VK_RIGHT, "Right", {"RightArrow"}},
                    {VK_UP, "Up", {"UpArrow"}},
                    {VK_DOWN, "Down", {"DownArrow"}},
                    {VK_CAPITAL, "CapsLock", {"Caps"}},
                    {VK_NUMLOCK, "NumLock"},
                    {VK_SCROLL, "ScrollLock"},
                    {VK_SNAPSHOT, "PrintScreen", {"PrtSc", "PrintScrn"}},
                    {VK_PAUSE, "Pause", {"Break"}},
                    {VK_APPS, "Menu", {"Apps", "ContextMenu"}},
                    {VK_OEM_3, "Backtick", {"`", "Grave", "Tilde"}},
                    {VK_OEM_MINUS, "Minus", {"-"}},
                    {VK_OEM_PLUS, "Equals", {"=", "Plus"}},
                    {VK_OEM_COMMA, "Comma", {","}},
                    {VK_OEM_PERIOD, "Period", {".", "Dot"}},
                    {VK_OEM_2, "Slash", {"/", "?", "Question"}},
                    {VK_OEM_1, "Semicolon", {";"}},
                    {VK_OEM_7, "Quote", {"'", "Apostrophe"}},
                    {VK_OEM_4, "LeftBracket", {"["}},
                    {VK_OEM_6, "RightBracket", {"]"}},
                    {VK_OEM_5, "Backslash", {"\\"}},
                    {VK_MULTIPLY, "NumpadMultiply"},
                    {VK_ADD, "NumpadAdd"},
                    {VK_SUBTRACT, "NumpadSubtract"},
                    {VK_DECIMAL, "NumpadDecimal"},
                    {VK_DIVIDE, "NumpadDivide"},
                };
                static std::array<std::string, 26 + 10 + 24 + 10> generated;
                std::size_t next = 0;
                for (char c = 'A'; c <= 'Z'; ++c)
                {
                    generated[next] = std::string(1, c);
                    t.push_back({static_cast<std::uint8_t>(c), generated[next++].c_str()});
                }
                for (char c = '0'; c <= '9'; ++c)
                {
                    generated[next] = std::string(1, c);
                    t.push_back({static_cast<std::uint8_t>(c), generated[next++].c_str()});
                }
                for (int i = 1; i <= 24; ++i)
                {
                    generated[next] = "F" + std::to_string(i);
                    t.push_back({static_cast<std::uint8_t>(VK_F1 + i - 1), generated[next++].c_str()});
                }
                for (int i = 0; i <= 9; ++i)
                {
                    generated[next] = "Numpad" + std::to_string(i);
                    t.push_back({static_cast<std::uint8_t>(VK_NUMPAD0 + i), generated[next++].c_str()});
                }
                return t;
            }();
            return table;
        }

        // Lower-case and drop spaces, so "Left Alt" and "leftalt" are the same token.
        std::string Normalize(std::string_view text)
        {
            std::string result;
            result.reserve(text.size());
            for (char c : text)
            {
                if (c != ' ' && c != '\t')
                {
                    result.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
                }
            }
            return result;
        }

        const std::unordered_map<std::string, std::uint8_t>& KeyLookup()
        {
            static const auto lookup = []
            {
                std::unordered_map<std::string, std::uint8_t> map;
                for (const auto& entry : KeyTable())
                {
                    map.emplace(Normalize(entry.name), entry.vk);
                    for (const char* alias : entry.aliases)
                    {
                        map.emplace(Normalize(alias), entry.vk);
                    }
                }
                return map;
            }();
            return lookup;
        }

        enum class Family
        {
            Ctrl,
            Alt,
            Shift,
            Win
        };

        struct ModifierToken
        {
            Family family;
            Side side;
        };

        std::optional<ModifierToken> ParseModifier(const std::string& token)
        {
            static const std::unordered_map<std::string, ModifierToken> modifiers = {
                {"ctrl", {Family::Ctrl, Side::Either}},       {"control", {Family::Ctrl, Side::Either}},
                {"leftctrl", {Family::Ctrl, Side::Left}},     {"lctrl", {Family::Ctrl, Side::Left}},
                {"leftcontrol", {Family::Ctrl, Side::Left}},  {"rightctrl", {Family::Ctrl, Side::Right}},
                {"rctrl", {Family::Ctrl, Side::Right}},       {"rightcontrol", {Family::Ctrl, Side::Right}},
                {"alt", {Family::Alt, Side::Either}},         {"leftalt", {Family::Alt, Side::Left}},
                {"lalt", {Family::Alt, Side::Left}},          {"rightalt", {Family::Alt, Side::Right}},
                {"ralt", {Family::Alt, Side::Right}},         {"shift", {Family::Shift, Side::Either}},
                {"leftshift", {Family::Shift, Side::Left}},   {"lshift", {Family::Shift, Side::Left}},
                {"rightshift", {Family::Shift, Side::Right}}, {"rshift", {Family::Shift, Side::Right}},
                {"win", {Family::Win, Side::Either}},         {"windows", {Family::Win, Side::Either}},
                {"super", {Family::Win, Side::Either}},       {"meta", {Family::Win, Side::Either}},
                {"leftwin", {Family::Win, Side::Left}},       {"lwin", {Family::Win, Side::Left}},
                {"rightwin", {Family::Win, Side::Right}},     {"rwin", {Family::Win, Side::Right}},
            };
            auto found = modifiers.find(token);
            if (found == modifiers.end())
            {
                return std::nullopt;
            }
            return found->second;
        }

        Side& FamilySide(ModifierSpec& spec, Family family)
        {
            switch (family)
            {
            case Family::Ctrl:  return spec.ctrl;
            case Family::Alt:   return spec.alt;
            case Family::Shift: return spec.shift;
            case Family::Win:   return spec.win;
            }
            return spec.ctrl;
        }

        bool FamilyMatches(Side side, bool left, bool right) noexcept
        {
            switch (side)
            {
            case Side::None:   return !left && !right;
            case Side::Either: return left || right;
            case Side::Left:   return left && !right;
            case Side::Right:  return right && !left;
            }
            return false;
        }

        // States a family requirement accepts: bit 0 neither, 1 left only, 2 right only, 3 both.
        unsigned AcceptedStates(Side side) noexcept
        {
            switch (side)
            {
            case Side::None:   return 0b0001;
            case Side::Either: return 0b1110;
            case Side::Left:   return 0b0010;
            case Side::Right:  return 0b0100;
            }
            return 0;
        }

        void AppendModifier(std::string& out, Side side, const char* name)
        {
            switch (side)
            {
            case Side::None:   return;
            case Side::Either: out += name; break;
            case Side::Left:
                out += "Left";
                out += name;
                break;
            case Side::Right:
                out += "Right";
                out += name;
                break;
            }
            out += '+';
        }
    }

    bool ModifiersMatch(const ModifierSpec& spec, const ModifierState& held) noexcept
    {
        return FamilyMatches(spec.ctrl, held.leftCtrl, held.rightCtrl) &&
               FamilyMatches(spec.alt, held.leftAlt, held.rightAlt) &&
               FamilyMatches(spec.shift, held.leftShift, held.rightShift) &&
               FamilyMatches(spec.win, held.leftWin, held.rightWin);
    }

    bool ModifiersMatchIgnoring(const ModifierSpec& spec, const ModifierState& held,
                                const ModifierSpec& ignore) noexcept
    {
        return (ignore.ctrl != Side::None || FamilyMatches(spec.ctrl, held.leftCtrl, held.rightCtrl)) &&
               (ignore.alt != Side::None || FamilyMatches(spec.alt, held.leftAlt, held.rightAlt)) &&
               (ignore.shift != Side::None || FamilyMatches(spec.shift, held.leftShift, held.rightShift)) &&
               (ignore.win != Side::None || FamilyMatches(spec.win, held.leftWin, held.rightWin));
    }

    bool ChordsOverlap(const KeyChord& a, const KeyChord& b) noexcept
    {
        if (!a.IsValid() || !b.IsValid() || a.key != b.key)
        {
            return false;
        }
        // A chord without a hold key doesn't forbid one being held.
        if (a.holdKey != b.holdKey && a.holdKey != 0 && b.holdKey != 0)
        {
            return false;
        }
        return (AcceptedStates(a.modifiers.ctrl) & AcceptedStates(b.modifiers.ctrl)) &&
               (AcceptedStates(a.modifiers.alt) & AcceptedStates(b.modifiers.alt)) &&
               (AcceptedStates(a.modifiers.shift) & AcceptedStates(b.modifiers.shift)) &&
               (AcceptedStates(a.modifiers.win) & AcceptedStates(b.modifiers.win));
    }

    bool IsModifierKey(std::uint8_t vk) noexcept
    {
        switch (vk)
        {
        case VK_SHIFT:
        case VK_LSHIFT:
        case VK_RSHIFT:
        case VK_CONTROL:
        case VK_LCONTROL:
        case VK_RCONTROL:
        case VK_MENU:
        case VK_LMENU:
        case VK_RMENU:
        case VK_LWIN:
        case VK_RWIN:     return true;
        default:          return false;
        }
    }

    namespace
    {
        struct PositionalEntry
        {
            std::uint16_t scanCode;
            std::uint8_t vk; // what the US layout has there
        };

        // Scan codes (set 1, not extended) of the punctuation keys on a US/ISO keyboard.
        constexpr std::array<PositionalEntry, 12> kPositional = {{
            {0x29, VK_OEM_3},      // ` left of 1
            {0x0C, VK_OEM_MINUS},  // - right of 0
            {0x0D, VK_OEM_PLUS},   // =
            {0x1A, VK_OEM_4},      // [
            {0x1B, VK_OEM_6},      // ]
            {0x2B, VK_OEM_5},      // \ (# on ISO keyboards)
            {0x27, VK_OEM_1},      // ;
            {0x28, VK_OEM_7},      // '
            {0x33, VK_OEM_COMMA},  // ,
            {0x34, VK_OEM_PERIOD}, // .
            {0x35, VK_OEM_2},      // /
            {0x56, VK_OEM_102},    // the extra ISO key left of Z
        }};
    }

    bool IsOemKey(std::uint8_t vk) noexcept
    {
        return (vk >= VK_OEM_1 && vk <= VK_OEM_3) || (vk >= VK_OEM_4 && vk <= VK_OEM_8) ||
               (vk >= 0xE1 && vk <= 0xE4); // OEM_AX, OEM_102, ICO_HELP, ICO_00 (not our mask key, 0xE8)
    }

    std::uint8_t PositionalKey(std::uint8_t vk, std::uint16_t scanCode, bool extended) noexcept
    {
        if (extended || !IsOemKey(vk))
        {
            return vk; // e.g. NumpadDivide shares 0x35 with Slash, as an extended key
        }
        for (const auto& entry : kPositional)
        {
            if (entry.scanCode == scanCode)
            {
                return entry.vk;
            }
        }
        return vk; // injected without a scan code, or a key we don't know the place of
    }

    std::uint16_t PositionalScanCode(std::uint8_t vk) noexcept
    {
        for (const auto& entry : kPositional)
        {
            if (entry.vk == vk)
            {
                return entry.scanCode;
            }
        }
        return 0;
    }

    std::optional<std::uint8_t> ParseKeyName(std::string_view name)
    {
        const std::string token = Normalize(name);
        if (token.empty())
        {
            return std::nullopt;
        }
        auto found = KeyLookup().find(token);
        if (found != KeyLookup().end())
        {
            return found->second;
        }
        // Raw virtual-key codes for keys without a name: "VK_0xE8" or "0xE8".
        std::string_view hex = token;
        if (hex.starts_with("vk_"))
        {
            hex.remove_prefix(3);
        }
        if (hex.starts_with("0x"))
        {
            hex.remove_prefix(2);
            unsigned value = 0;
            auto [end, ec] = std::from_chars(hex.data(), hex.data() + hex.size(), value, 16);
            if (ec == std::errc() && end == hex.data() + hex.size() && value > 0 && value < 256)
            {
                return static_cast<std::uint8_t>(value);
            }
        }
        return std::nullopt;
    }

    std::string KeyName(std::uint8_t vk)
    {
        for (const auto& entry : KeyTable())
        {
            if (entry.vk == vk)
            {
                return entry.name;
            }
        }
        char buffer[16];
        std::snprintf(buffer, sizeof(buffer), "VK_0x%02X", vk);
        return buffer;
    }

    ChordParseResult ParseChord(std::string_view text)
    {
        ChordParseResult result;
        std::vector<std::string_view> tokens;
        std::size_t start = 0;
        for (std::size_t i = 0; i <= text.size(); ++i)
        {
            if (i == text.size() || text[i] == '+')
            {
                tokens.push_back(text.substr(start, i - start));
                start = i + 1;
            }
        }

        KeyChord chord;
        bool seen[4] = {};
        for (std::size_t i = 0; i < tokens.size(); ++i)
        {
            const std::string token = Normalize(tokens[i]);
            const bool last         = i + 1 == tokens.size();
            if (token.empty())
            {
                result.error = "Empty key name in \"" + std::string(text) + "\" (use \"Plus\" for the + key)";
                return result;
            }
            if (auto modifier = ParseModifier(token))
            {
                if (last)
                {
                    result.error = "\"" + std::string(text) + "\" has no main key; add one, e.g. Alt+Tab";
                    return result;
                }
                const int index = static_cast<int>(modifier->family);
                if (seen[index])
                {
                    result.error = "Modifier repeated in \"" + std::string(text) + "\"";
                    return result;
                }
                seen[index]                                   = true;
                FamilySide(chord.modifiers, modifier->family) = modifier->side;
                continue;
            }
            auto vk = ParseKeyName(token);
            if (!vk)
            {
                result.error = "Unknown key \"" + std::string(tokens[i]) + "\"";
                return result;
            }
            if (IsModifierKey(*vk))
            {
                result.error = "Use Ctrl/Alt/Shift/Win names for modifier keys";
                return result;
            }
            if (last)
            {
                if (*vk == chord.holdKey)
                {
                    result.error = "The main key can't also be the hold key";
                    return result;
                }
                chord.key = *vk;
            }
            else
            {
                if (chord.holdKey != 0)
                {
                    result.error = "Only one non-modifier hold key is allowed in \"" + std::string(text) + "\"";
                    return result;
                }
                chord.holdKey = *vk;
            }
        }
        result.chord = chord;
        return result;
    }

    std::string FormatChord(const KeyChord& chord)
    {
        std::string out;
        if (chord.holdKey != 0)
        {
            out += KeyName(chord.holdKey);
            out += '+';
        }
        AppendModifier(out, chord.modifiers.ctrl, "Ctrl");
        AppendModifier(out, chord.modifiers.alt, "Alt");
        AppendModifier(out, chord.modifiers.shift, "Shift");
        AppendModifier(out, chord.modifiers.win, "Win");
        out += chord.key != 0 ? KeyName(chord.key) : "?";
        return out;
    }
}
