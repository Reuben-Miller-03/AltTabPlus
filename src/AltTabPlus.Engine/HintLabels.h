#pragma once

#include <Windows.h>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace AltTabPlus::Engine
{
    // Vimium-style hint labels: each window gets a short label from an
    // alphabet (home row by default), and typing it selects that window. A window keeps its
    // label for as long as it exists, so muscle memory works. All labels have the same length
    // (one letter while the windows fit the alphabet, two after that), so no label is the start
    // of another. Pure logic; single-threaded.
    class HintLabels
    {
    public:
        static constexpr std::wstring_view kDefaultAlphabet = L"asdfghjkl";

        explicit HintLabels(std::wstring alphabet = std::wstring(kDefaultAlphabet));

        // Labels `windows`, keeping the labels of windows seen before. Windows not in the list
        // lose theirs.
        void Assign(std::span<const HWND> windows);

        std::wstring_view LabelFor(HWND window) const;
        // The window whose label is exactly `typed` (case-insensitive).
        std::optional<HWND> Find(std::wstring_view typed) const;
        // Whether some label starts with `typed`.
        bool IsPrefix(std::wstring_view typed) const;
        // Whether every character of `text` is in the alphabet (so it's meant as a hint).
        bool InAlphabet(std::wstring_view text) const;

        const std::wstring& Alphabet() const noexcept { return m_alphabet; }

    private:
        std::wstring Label(std::size_t index, std::size_t length) const;

        std::wstring m_alphabet;
        std::size_t m_length = 1;
        std::unordered_map<HWND, std::wstring> m_labels;
    };
}
