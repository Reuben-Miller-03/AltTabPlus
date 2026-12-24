#include "Query.h"

#include <cwctype>

namespace AltTabPlus::Search
{
    namespace
    {
        bool IsSpace(wchar_t c) noexcept
        {
            return c == L' ' || c == L'\t' || c == 0x3000;
        }

        // Whitespace-separated tokens; a double quote keeps spaces inside a token until the next one.
        std::vector<std::wstring_view> Tokens(std::wstring_view input)
        {
            std::vector<std::wstring_view> tokens;
            std::size_t i = 0;
            while (i < input.size())
            {
                while (i < input.size() && IsSpace(input[i]))
                    ++i;
                if (i >= input.size())
                    break;
                const std::size_t start = i;
                bool quoted             = false;
                while (i < input.size() && (quoted || !IsSpace(input[i])))
                {
                    if (input[i] == L'"')
                        quoted = !quoted;
                    ++i;
                }
                tokens.push_back(input.substr(start, i - start));
            }
            return tokens;
        }

        bool StartsWithKey(std::wstring_view token, std::wstring_view key) noexcept
        {
            if (token.size() < key.size())
                return false;
            for (std::size_t i = 0; i < key.size(); ++i)
            {
                if (std::towlower(token[i]) != key[i])
                    return false;
            }
            return true;
        }

        std::wstring Unquote(std::wstring_view value)
        {
            std::wstring result;
            for (const wchar_t c : value)
            {
                if (c != L'"')
                    result.push_back(c);
            }
            return result;
        }

        bool AllDigits(std::wstring_view text) noexcept
        {
            if (text.empty() || text.size() > 3)
                return false;
            for (const wchar_t c : text)
            {
                if (c < L'0' || c > L'9')
                    return false;
            }
            return true;
        }

        // A token as a filter, if it is one. `rest` gets text glued to a valueless prefix ("tab:git").
        bool Classify(std::wstring_view token, QueryFilter& filter, std::wstring_view& rest)
        {
            rest = {};
            if (token.size() > 1 && token.front() == L'@' && AllDigits(token.substr(1)))
            {
                filter.kind   = FilterKind::Monitor;
                filter.number = std::stoi(std::wstring(token.substr(1)));
                return true;
            }
            if (token.size() > 1 && token.front() == L'#')
            {
                filter.kind  = FilterKind::Desktop;
                filter.value = Unquote(token.substr(1));
                if (filter.value.empty())
                    return false;
                filter.number = AllDigits(filter.value) ? std::stoi(filter.value) : 0;
                return true;
            }
            if (StartsWithKey(token, L"app:"))
            {
                filter.kind  = FilterKind::App;
                filter.value = Unquote(token.substr(4));
                return !filter.value.empty();
            }
            for (const auto& [key, kind] : {std::pair{std::wstring_view(L"tabs:"), FilterKind::Tabs},
                                            std::pair{std::wstring_view(L"tab:"), FilterKind::Tabs},
                                            std::pair{std::wstring_view(L"closed:"), FilterKind::Closed}})
            {
                if (StartsWithKey(token, key))
                {
                    filter.kind = kind;
                    rest        = token.substr(key.size());
                    return true;
                }
            }
            return false;
        }

        void Append(std::wstring& text, std::wstring_view word)
        {
            if (word.empty())
                return;
            if (!text.empty())
                text.push_back(L' ');
            text += word;
        }
    }

    bool ParsedQuery::Has(FilterKind kind) const noexcept
    {
        return Find(kind) != nullptr;
    }

    const QueryFilter* ParsedQuery::Find(FilterKind kind) const noexcept
    {
        for (const auto& filter : filters)
        {
            if (filter.kind == kind)
                return &filter;
        }
        return nullptr;
    }

    ParsedQuery ParseQuery(std::wstring_view input)
    {
        ParsedQuery query;
        std::size_t start = 0;
        while (start < input.size() && IsSpace(input[start]))
            ++start;
        if (start < input.size() && input[start] == L'>')
        {
            query.palette = true;
            for (const auto token : Tokens(input.substr(start + 1)))
                Append(query.text, token);
            return query;
        }

        const auto tokens = Tokens(input);
        std::vector<int> filterOf(tokens.size(), -1);
        std::vector<std::wstring_view> rests(tokens.size());
        for (std::size_t i = 0; i < tokens.size(); ++i)
        {
            QueryFilter filter;
            if (Classify(tokens[i], filter, rests[i]))
            {
                filterOf[i] = static_cast<int>(query.filters.size());
                query.filters.push_back(std::move(filter));
                Append(query.text, rests[i]);
            }
            else
            {
                Append(query.text, tokens[i]);
            }
        }
        // Each filter's "without": every other token as typed, and this one's glued text.
        for (std::size_t f = 0; f < query.filters.size(); ++f)
        {
            std::wstring without;
            for (std::size_t i = 0; i < tokens.size(); ++i)
                Append(without, filterOf[i] == static_cast<int>(f) ? rests[i] : tokens[i]);
            if (!without.empty())
                without.push_back(L' ');
            query.filters[f].without = std::move(without);
        }
        return query;
    }

    std::wstring FilterToken(FilterKind kind, std::wstring_view value)
    {
        const bool spaced    = value.find_first_of(L" \t\x3000") != std::wstring_view::npos;
        const std::wstring v = spaced ? L"\"" + std::wstring(value) + L"\"" : std::wstring(value);
        switch (kind)
        {
        case FilterKind::Monitor: return L"@" + std::wstring(value);
        case FilterKind::Desktop: return L"#" + v;
        case FilterKind::App:     return L"app:" + v;
        case FilterKind::Tabs:    return L"tab:";
        case FilterKind::Closed:  return L"closed:";
        }
        return {};
    }

    std::wstring SetFilter(std::wstring_view input, FilterKind kind, std::wstring_view token)
    {
        std::wstring result(token);
        std::wstring rest;
        for (const auto t : Tokens(input))
        {
            QueryFilter filter;
            std::wstring_view glued;
            if (Classify(t, filter, glued) && filter.kind == kind)
                Append(rest, glued);
            else
                Append(rest, t);
        }
        Append(result, rest);
        if (!result.empty())
            result.push_back(L' '); // ready for more typing
        return result;
    }
}
