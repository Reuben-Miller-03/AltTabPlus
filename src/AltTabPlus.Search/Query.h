#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace AltTabPlus::Search
{
    // Filter prefixes typed into the search.
    enum class FilterKind
    {
        Monitor, // "@2": windows on monitor 2
        Desktop, // "#work" or "#2": windows on that virtual desktop (name contains, or number)
        App,     // "app:code" or app:"Visual Studio Code": one app (its name or process contains)
        Tabs,    // "tab:": tabs only
        Closed,  // "closed:": recently closed windows only
    };

    struct QueryFilter
    {
        FilterKind kind = FilterKind::Tabs;
        std::wstring value; // Desktop/App: what was typed after the prefix, unquoted
        int number = 0;     // Monitor: its number; Desktop: the number if the value is one, else 0
        // The search text without this filter (removing its chip types this).
        std::wstring without;
    };

    // What the search box holds, split into filters and the text to match. Filters can go
    // anywhere; a value with spaces is quoted (app:"Visual Studio Code"). `tab:` and `closed:`
    // take no value: text right after them ("tab:github") is search text. A leading ">" is the
    // command palette, not a filter: `palette` is set and the rest is `text`. Keys are matched
    // without regard to case. Pure.
    struct ParsedQuery
    {
        std::wstring text; // the words that aren't filters, single-spaced
        std::vector<QueryFilter> filters;
        bool palette = false;

        bool Has(FilterKind kind) const noexcept;
        const QueryFilter* Find(FilterKind kind) const noexcept;
    };
    ParsedQuery ParseQuery(std::wstring_view input);

    // The search text with `token` (e.g. L"app:code") added, replacing a filter of the same kind;
    // with `token` empty, the filters of that kind removed.
    std::wstring SetFilter(std::wstring_view input, FilterKind kind, std::wstring_view token);

    // The token that filters for `value` ("app:" + value, quoted if it has spaces).
    std::wstring FilterToken(FilterKind kind, std::wstring_view value);
}
