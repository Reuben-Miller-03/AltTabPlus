#pragma once

#include <string>
#include <string_view>

namespace AltTabPlus::Search
{
    // Accent and width folding for search: "é" matches "e", full-width
    // "Ａ" matches "a", Greek tonos and dialytika are dropped, "ё" matches "е". One character in,
    // one character out, so match positions still index the original text. A precomputed table:
    // no locale calls on the search path. Case is folded too (FoldCase).
    wchar_t FoldAccent(wchar_t c) noexcept;

    // What the matcher compares: FoldCase, plus FoldAccent when `accents` is on.
    wchar_t FoldForSearch(wchar_t c, bool accents) noexcept;

    // A whole string folded the same way (same length as `text`).
    std::wstring FoldText(std::wstring_view text, bool accents);
}
