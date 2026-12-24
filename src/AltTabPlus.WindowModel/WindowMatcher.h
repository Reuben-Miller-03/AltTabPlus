#pragma once

#include <memory>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <vector>

#include "WindowInfo.h"

namespace AltTabPlus::WindowModel
{
    // Conditions for matching a window (per-app rules). Empty fields
    // match anything; every non-empty field must match.
    struct WindowMatchSpec
    {
        std::wstring processName;    // wildcard, e.g. L"chrome.exe", L"*code*.exe"
        std::wstring exePath;        // wildcard, e.g. L"C:\\Games\\*"
        std::wstring appUserModelId; // wildcard
        std::wstring className;      // wildcard
        std::wstring titleRegex;     // ECMAScript regex, searched anywhere in the title
    };

    // Case-insensitive wildcard match: '*' = any run of characters, '?' = one character.
    bool WildcardMatch(std::wstring_view pattern, std::wstring_view text);

    struct WindowMatcherResult;

    // A compiled WindowMatchSpec. Matching is case-insensitive throughout.
    class WindowMatcher
    {
    public:
        // Fails if the spec has no conditions or the title regex doesn't compile.
        static WindowMatcherResult Create(WindowMatchSpec spec);

        bool Matches(const WindowInfo& window) const;
        const WindowMatchSpec& Spec() const noexcept { return m_spec; }

    private:
        WindowMatchSpec m_spec;
        std::shared_ptr<const std::wregex> m_title; // shared: matchers are copied into rule sets
    };

    struct WindowMatcherResult
    {
        std::optional<WindowMatcher> matcher;
        std::string error; // set when matcher is empty
    };

    // Ordered list of matchers; the first match wins (later rules can't override earlier ones).
    class WindowMatcherSet
    {
    public:
        void Add(WindowMatcher matcher) { m_matchers.push_back(std::move(matcher)); }
        std::optional<std::size_t> FirstMatch(const WindowInfo& window) const;
        bool AnyMatch(const WindowInfo& window) const { return FirstMatch(window).has_value(); }
        std::size_t Size() const noexcept { return m_matchers.size(); }

    private:
        std::vector<WindowMatcher> m_matchers;
    };
}
