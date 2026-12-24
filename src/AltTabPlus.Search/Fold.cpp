#include "Fold.h"

#include <array>

#include "FuzzyMatch.h"

namespace AltTabPlus::Search
{
    namespace
    {
        constexpr wchar_t kTableEnd = 0x250; // Latin-1, Latin Extended-A and -B

        struct FoldRange
        {
            wchar_t first;
            wchar_t last;
            wchar_t base;
        };

        // Letters with diacritics and the letter they're folded to. Ligatures (æ, œ, ĳ) and
        // letters that aren't a base letter with a mark (ß, þ, ð is kept as d) stay themselves
        // where there's no one-character equivalent.
        constexpr FoldRange kRanges[] = {
            // Latin-1 Supplement
            {0xC0, 0xC5, L'a'},
            {0xC7, 0xC7, L'c'},
            {0xC8, 0xCB, L'e'},
            {0xCC, 0xCF, L'i'},
            {0xD0, 0xD0, L'd'},
            {0xD1, 0xD1, L'n'},
            {0xD2, 0xD6, L'o'},
            {0xD8, 0xD8, L'o'},
            {0xD9, 0xDC, L'u'},
            {0xDD, 0xDD, L'y'},
            {0xE0, 0xE5, L'a'},
            {0xE7, 0xE7, L'c'},
            {0xE8, 0xEB, L'e'},
            {0xEC, 0xEF, L'i'},
            {0xF0, 0xF0, L'd'},
            {0xF1, 0xF1, L'n'},
            {0xF2, 0xF6, L'o'},
            {0xF8, 0xF8, L'o'},
            {0xF9, 0xFC, L'u'},
            {0xFD, 0xFD, L'y'},
            {0xFF, 0xFF, L'y'},
            // Latin Extended-A
            {0x100, 0x105, L'a'},
            {0x106, 0x10D, L'c'},
            {0x10E, 0x111, L'd'},
            {0x112, 0x11B, L'e'},
            {0x11C, 0x123, L'g'},
            {0x124, 0x127, L'h'},
            {0x128, 0x131, L'i'},
            {0x134, 0x135, L'j'},
            {0x136, 0x138, L'k'},
            {0x139, 0x142, L'l'},
            {0x143, 0x149, L'n'},
            {0x14C, 0x151, L'o'},
            {0x154, 0x159, L'r'},
            {0x15A, 0x161, L's'},
            {0x162, 0x167, L't'},
            {0x168, 0x173, L'u'},
            {0x174, 0x175, L'w'},
            {0x176, 0x178, L'y'},
            {0x179, 0x17E, L'z'},
            {0x17F, 0x17F, L's'},
            // Latin Extended-B: the ones in everyday use (Pinyin tones, Romanian, Vietnamese bases)
            {0x180, 0x180, L'b'},
            {0x1A0, 0x1A1, L'o'},
            {0x1AF, 0x1B0, L'u'},
            {0x1CD, 0x1CE, L'a'},
            {0x1CF, 0x1D0, L'i'},
            {0x1D1, 0x1D2, L'o'},
            {0x1D3, 0x1DC, L'u'},
            {0x1E6, 0x1E7, L'g'},
            {0x1E8, 0x1E9, L'k'},
            {0x1EA, 0x1ED, L'o'},
            {0x1F8, 0x1F9, L'n'},
            {0x200, 0x203, L'a'},
            {0x204, 0x207, L'e'},
            {0x208, 0x20B, L'i'},
            {0x20C, 0x20F, L'o'},
            {0x210, 0x213, L'r'},
            {0x214, 0x217, L'u'},
            {0x218, 0x219, L's'},
            {0x21A, 0x21B, L't'},
        };

        constexpr std::array<wchar_t, kTableEnd> BuildTable()
        {
            std::array<wchar_t, kTableEnd> table{};
            for (wchar_t c = 0; c < kTableEnd; ++c)
                table[c] = c;
            for (const auto& range : kRanges)
            {
                for (wchar_t c = range.first; c <= range.last; ++c)
                    table[c] = range.base;
            }
            return table;
        }

        constexpr auto kTable = BuildTable();

        // Greek letters with tonos or dialytika → the plain lower-case letter.
        wchar_t FoldGreek(wchar_t c) noexcept
        {
            switch (c)
            {
            case 0x386:
            case 0x3AC: return 0x3B1; // α
            case 0x388:
            case 0x3AD: return 0x3B5; // ε
            case 0x389:
            case 0x3AE: return 0x3B7; // η
            case 0x38A:
            case 0x390:
            case 0x3AA:
            case 0x3AF:
            case 0x3CA: return 0x3B9; // ι
            case 0x38C:
            case 0x3CC: return 0x3BF; // ο
            case 0x38E:
            case 0x3AB:
            case 0x3B0:
            case 0x3CB:
            case 0x3CD: return 0x3C5; // υ
            case 0x38F:
            case 0x3CE: return 0x3C9; // ω
            case 0x3C2: return 0x3C3; // final sigma
            default:    return c;
            }
        }
    }

    wchar_t FoldAccent(wchar_t c) noexcept
    {
        if (c < kTableEnd)
            return kTable[c];
        if (c >= 0x386 && c <= 0x3CE)
            return FoldGreek(c);
        if (c == 0x401 || c == 0x451)
            return 0x435; // ё → е
        if (c >= 0xFF01 && c <= 0xFF5E)
            return FoldAccent(static_cast<wchar_t>(c - 0xFEE0)); // full-width ASCII
        if (c == 0x3000)
            return L' '; // ideographic space
        return c;
    }

    wchar_t FoldForSearch(wchar_t c, bool accents) noexcept
    {
        return FoldCase(accents ? FoldAccent(c) : c);
    }

    std::wstring FoldText(std::wstring_view text, bool accents)
    {
        std::wstring folded(text.size(), L'\0');
        for (std::size_t i = 0; i < text.size(); ++i)
            folded[i] = FoldForSearch(text[i], accents);
        return folded;
    }
}
