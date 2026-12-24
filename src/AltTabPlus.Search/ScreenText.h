#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "FuzzyMatch.h"

namespace AltTabPlus::Search
{
    // The words read off a window's picture (setting search.fields.screenText), ready to search.
    // Kept in memory only. Pure; no Win32.
    class ScreenText
    {
    public:
        static constexpr std::size_t kMaxLength  = 20000; // characters kept of one window
        static constexpr std::size_t kMinPattern = 3;     // shorter searches would match nearly everything

        ScreenText() = default;
        // Tidies what the text recogniser gives: one space between words, none between Chinese or
        // Japanese characters (it puts one after each).
        explicit ScreenText(std::wstring_view recognised);

        const std::wstring& Text() const noexcept { return m_text; }

        // A few words around the match when every term of `pattern` starts a word somewhere in the
        // text (in Chinese and Japanese: is anywhere in it). Exact but for case and accents: the
        // text is long, so fuzzy matching would find anything.
        std::optional<std::wstring> Find(const Pattern& pattern) const;

    private:
        std::wstring m_text;
        std::wstring m_folded; // same length
    };
}
