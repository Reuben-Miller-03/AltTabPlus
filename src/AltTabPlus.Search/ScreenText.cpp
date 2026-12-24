#include "ScreenText.h"

#include <algorithm>
#include <cwctype>

#include "Fold.h"

namespace AltTabPlus::Search
{
    namespace
    {
        // Scripts written without spaces between words: kana, CJK ideographs, full-width forms.
        bool Unspaced(wchar_t c) noexcept
        {
            return (c >= 0x3000 && c <= 0x30FF) || (c >= 0x3400 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF) ||
                   (c >= 0xFF00 && c <= 0xFFEF);
        }

        bool WordChar(wchar_t c) noexcept
        {
            return std::iswalnum(c) != 0;
        }
    }

    ScreenText::ScreenText(std::wstring_view recognised)
    {
        m_text.reserve(std::min(recognised.size(), kMaxLength));
        bool space = false;
        for (const wchar_t c : recognised)
        {
            if (std::iswspace(c) || c < 0x20)
            {
                space = !m_text.empty();
                continue;
            }
            if (space && !(Unspaced(m_text.back()) && Unspaced(c)))
                m_text += L' ';
            space = false;
            m_text += c;
            if (m_text.size() >= kMaxLength)
                break;
        }
        m_folded = FoldText(m_text, true);
    }

    std::optional<std::wstring> ScreenText::Find(const Pattern& pattern) const
    {
        if (pattern.Whole().size() < kMinPattern || m_folded.empty())
            return std::nullopt;
        std::size_t first = std::wstring::npos, length = 0;
        const auto find = [&](const std::wstring& term)
        {
            for (std::size_t at = m_folded.find(term); at != std::wstring::npos; at = m_folded.find(term, at + 1))
            {
                if (at == 0 || Unspaced(m_folded[at]) || !WordChar(m_folded[at]) || !WordChar(m_folded[at - 1]))
                    return at;
            }
            return std::wstring::npos;
        };
        // The words as typed, one after the other, make the best excerpt.
        const std::wstring whole = FoldText(pattern.Whole(), true);
        if (const auto at = find(whole); at != std::wstring::npos)
        {
            first  = at;
            length = whole.size();
        }
        else
        {
            for (const auto& term : pattern.Terms())
            {
                const std::wstring folded = FoldText(term, true);
                const auto found          = find(folded);
                if (found == std::wstring::npos)
                    return std::nullopt;
                if (folded.size() > length) // the longest word says the most
                {
                    first  = found;
                    length = folded.size();
                }
            }
        }

        constexpr std::size_t kBefore = 8, kNearStart = 16, kAfter = 40;
        std::size_t start = first > kNearStart ? first - kBefore : 0;
        std::size_t end   = std::min(m_text.size(), first + length + kAfter);
        if (start > 0 && !Unspaced(m_text[start]))
        {
            const auto gap = m_text.find(L' ', start);
            start          = gap < first ? gap + 1 : first;
        }
        if (end < m_text.size() && !Unspaced(m_text[end]))
        {
            const auto gap = m_text.rfind(L' ', end);
            if (gap != std::wstring::npos && gap >= first + length)
                end = gap;
        }
        return (start > 0 ? L"…" : L"") + m_text.substr(start, end - start) + (end < m_text.size() ? L"…" : L"");
    }
}
