#include "WindowMatcher.h"

#include <Windows.h>

#include "AltTabPlus.Common/StringConvert.h"

namespace AltTabPlus::WindowModel
{
    namespace
    {
        // Upper-cases with the OS's locale-independent rules (handles non-ASCII letters).
        std::wstring Fold(std::wstring_view text)
        {
            std::wstring folded(text);
            if (!folded.empty())
            {
                CharUpperBuffW(folded.data(), static_cast<DWORD>(folded.size()));
            }
            return folded;
        }

        bool WildcardMatchFolded(std::wstring_view pattern, std::wstring_view text)
        {
            // Iterative match with single-star backtracking: linear in practice, no recursion.
            std::size_t p = 0, t = 0;
            std::size_t starPattern = std::wstring_view::npos, starText = 0;
            while (t < text.size())
            {
                if (p < pattern.size() && (pattern[p] == L'?' || pattern[p] == text[t]))
                {
                    ++p;
                    ++t;
                }
                else if (p < pattern.size() && pattern[p] == L'*')
                {
                    starPattern = p++;
                    starText    = t;
                }
                else if (starPattern != std::wstring_view::npos)
                {
                    p = starPattern + 1;
                    t = ++starText;
                }
                else
                {
                    return false;
                }
            }
            while (p < pattern.size() && pattern[p] == L'*')
            {
                ++p;
            }
            return p == pattern.size();
        }

        bool FieldMatches(const std::wstring& pattern, const std::wstring& value)
        {
            return pattern.empty() || WildcardMatchFolded(Fold(pattern), Fold(value));
        }
    }

    bool WildcardMatch(std::wstring_view pattern, std::wstring_view text)
    {
        return WildcardMatchFolded(Fold(pattern), Fold(text));
    }

    WindowMatcherResult WindowMatcher::Create(WindowMatchSpec spec)
    {
        WindowMatcherResult result;
        if (spec.processName.empty() && spec.exePath.empty() && spec.appUserModelId.empty() && spec.className.empty() &&
            spec.titleRegex.empty())
        {
            result.error = "A window rule needs at least one condition";
            return result;
        }
        WindowMatcher matcher;
        if (!spec.titleRegex.empty())
        {
            try
            {
                matcher.m_title = std::make_shared<const std::wregex>(
                    spec.titleRegex, std::regex_constants::ECMAScript | std::regex_constants::icase);
            }
            catch (const std::regex_error& e)
            {
                result.error = "Invalid title pattern \"" + Common::ToUtf8(spec.titleRegex) + "\": " + e.what();
                return result;
            }
        }
        matcher.m_spec = std::move(spec);
        result.matcher = std::move(matcher);
        return result;
    }

    bool WindowMatcher::Matches(const WindowInfo& window) const
    {
        if (!FieldMatches(m_spec.processName, window.processName) || !FieldMatches(m_spec.exePath, window.exePath) ||
            !FieldMatches(m_spec.appUserModelId, window.appUserModelId) ||
            !FieldMatches(m_spec.className, window.className))
        {
            return false;
        }
        if (m_title)
        {
            try
            {
                return std::regex_search(window.title, *m_title);
            }
            catch (const std::regex_error&)
            {
                return false; // pathological pattern (e.g. too complex for this title)
            }
        }
        return true;
    }

    std::optional<std::size_t> WindowMatcherSet::FirstMatch(const WindowInfo& window) const
    {
        for (std::size_t i = 0; i < m_matchers.size(); ++i)
        {
            if (m_matchers[i].Matches(window))
            {
                return i;
            }
        }
        return std::nullopt;
    }
}
