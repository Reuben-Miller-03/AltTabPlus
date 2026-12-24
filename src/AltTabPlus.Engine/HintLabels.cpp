#include "HintLabels.h"

#include <algorithm>
#include <unordered_set>

#include "AltTabPlus.Search/FuzzyMatch.h"

namespace AltTabPlus::Engine
{
    namespace
    {
        std::wstring Fold(std::wstring_view text)
        {
            std::wstring folded(text);
            for (auto& c : folded)
                c = Search::FoldCase(c);
            return folded;
        }
    }

    HintLabels::HintLabels(std::wstring alphabet)
    {
        // Lower-case, no duplicates, at least two letters (one letter can't label two windows).
        for (const wchar_t c : Fold(alphabet))
        {
            if (c > L' ' && m_alphabet.find(c) == std::wstring::npos)
                m_alphabet.push_back(c);
        }
        if (m_alphabet.size() < 2)
        {
            m_alphabet = std::wstring(kDefaultAlphabet);
        }
    }

    std::wstring HintLabels::Label(std::size_t index, std::size_t length) const
    {
        std::wstring label(length, L' ');
        for (std::size_t i = length; i-- > 0;)
        {
            label[i] = m_alphabet[index % m_alphabet.size()];
            index /= m_alphabet.size();
        }
        return label;
    }

    void HintLabels::Assign(std::span<const HWND> windows)
    {
        std::size_t length   = 1;
        std::size_t capacity = m_alphabet.size();
        while (capacity < windows.size())
        {
            ++length;
            capacity *= m_alphabet.size();
        }
        if (length != m_length)
        {
            m_labels.clear(); // every label changes length
            m_length = length;
        }

        std::unordered_map<HWND, std::wstring> kept;
        std::unordered_set<std::wstring> used;
        for (const HWND window : windows)
        {
            if (auto found = m_labels.find(window); found != m_labels.end())
            {
                used.insert(found->second);
                kept.emplace(window, found->second);
            }
        }
        std::size_t next = 0;
        for (const HWND window : windows)
        {
            if (kept.count(window))
                continue;
            std::wstring label;
            do
            {
                label = Label(next++, m_length);
            } while (used.count(label));
            used.insert(label);
            kept.emplace(window, std::move(label));
        }
        m_labels = std::move(kept);
    }

    std::wstring_view HintLabels::LabelFor(HWND window) const
    {
        const auto found = m_labels.find(window);
        return found == m_labels.end() ? std::wstring_view() : std::wstring_view(found->second);
    }

    std::optional<HWND> HintLabels::Find(std::wstring_view typed) const
    {
        const std::wstring folded = Fold(typed);
        for (const auto& [window, label] : m_labels)
        {
            if (label == folded)
                return window;
        }
        return std::nullopt;
    }

    bool HintLabels::IsPrefix(std::wstring_view typed) const
    {
        const std::wstring folded = Fold(typed);
        return std::any_of(m_labels.begin(), m_labels.end(),
                           [&](const auto& entry) { return entry.second.starts_with(folded); });
    }

    bool HintLabels::InAlphabet(std::wstring_view text) const
    {
        const std::wstring folded = Fold(text);
        return !folded.empty() && std::all_of(folded.begin(), folded.end(),
                                              [&](wchar_t c) { return m_alphabet.find(c) != std::wstring::npos; });
    }
}
