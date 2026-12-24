#include <gtest/gtest.h>

#include "AltTabPlus.Search/Query.h"

using namespace AltTabPlus::Search;

TEST(Query, PlainTextHasNoFilters)
{
    const auto query = ParseQuery(L"  visual   studio ");
    EXPECT_EQ(query.text, L"visual studio");
    EXPECT_TRUE(query.filters.empty());
    EXPECT_FALSE(query.palette);
}

TEST(Query, ReadsEveryPrefix)
{
    const auto query = ParseQuery(L"@2 #work app:code tab: closed: report");
    EXPECT_EQ(query.text, L"report");
    ASSERT_EQ(query.filters.size(), 5u);
    EXPECT_EQ(query.filters[0].kind, FilterKind::Monitor);
    EXPECT_EQ(query.filters[0].number, 2);
    EXPECT_EQ(query.filters[1].kind, FilterKind::Desktop);
    EXPECT_EQ(query.filters[1].value, L"work");
    EXPECT_EQ(query.filters[1].number, 0);
    EXPECT_EQ(query.filters[2].kind, FilterKind::App);
    EXPECT_EQ(query.filters[2].value, L"code");
    EXPECT_EQ(query.filters[3].kind, FilterKind::Tabs);
    EXPECT_EQ(query.filters[4].kind, FilterKind::Closed);
}

TEST(Query, FiltersCanGoAnywhereAndKeysIgnoreCase)
{
    const auto query = ParseQuery(L"inbox APP:Outlook mail");
    EXPECT_EQ(query.text, L"inbox mail");
    ASSERT_EQ(query.filters.size(), 1u);
    EXPECT_EQ(query.filters[0].value, L"Outlook");
}

TEST(Query, QuotedValuesKeepTheirSpaces)
{
    const auto query = ParseQuery(L"app:\"Visual Studio Code\" #\"My desk\" main");
    ASSERT_EQ(query.filters.size(), 2u);
    EXPECT_EQ(query.filters[0].value, L"Visual Studio Code");
    EXPECT_EQ(query.filters[1].value, L"My desk");
    EXPECT_EQ(query.text, L"main");
}

TEST(Query, DesktopByNumber)
{
    const auto query = ParseQuery(L"#3");
    ASSERT_EQ(query.filters.size(), 1u);
    EXPECT_EQ(query.filters[0].number, 3);
}

TEST(Query, TextGluedToTabIsSearchText)
{
    const auto query = ParseQuery(L"tab:github");
    EXPECT_EQ(query.text, L"github");
    ASSERT_EQ(query.filters.size(), 1u);
    EXPECT_EQ(query.filters[0].kind, FilterKind::Tabs);
    EXPECT_EQ(query.filters[0].without, L"github ");
}

TEST(Query, IncompletePrefixesAreText)
{
    for (const wchar_t* text : {L"@", L"@x", L"#", L"app:", L"C#", L"me@work"})
    {
        const auto query = ParseQuery(text);
        EXPECT_TRUE(query.filters.empty()) << text;
        EXPECT_EQ(query.text, text);
    }
}

TEST(Query, LeadingGreaterThanIsThePalette)
{
    const auto query = ParseQuery(L">  close  app:code");
    EXPECT_TRUE(query.palette);
    EXPECT_EQ(query.text, L"close app:code") << "no filters in the palette";
    EXPECT_TRUE(query.filters.empty());
}

TEST(Query, EachFilterKnowsTheSearchWithoutIt)
{
    const auto query = ParseQuery(L"@2 report app:code");
    ASSERT_EQ(query.filters.size(), 2u);
    EXPECT_EQ(query.filters[0].without, L"report app:code ");
    EXPECT_EQ(query.filters[1].without, L"@2 report ");
    EXPECT_EQ(ParseQuery(L"@2").filters[0].without, L"");
}

TEST(Query, SetFilterAddsReplacesAndRemoves)
{
    EXPECT_EQ(SetFilter(L"report", FilterKind::App, L"app:code"), L"app:code report ");
    EXPECT_EQ(SetFilter(L"app:word report", FilterKind::App, L"app:code"), L"app:code report ");
    EXPECT_EQ(SetFilter(L"app:word report @2", FilterKind::App, L""), L"report @2 ");
    EXPECT_EQ(SetFilter(L"", FilterKind::Tabs, L"tab:"), L"tab: ");
    EXPECT_EQ(SetFilter(L"tab:git", FilterKind::Tabs, L""), L"git ");
}

TEST(Query, FilterTokensQuoteSpaces)
{
    EXPECT_EQ(FilterToken(FilterKind::App, L"Visual Studio Code"), L"app:\"Visual Studio Code\"");
    EXPECT_EQ(FilterToken(FilterKind::App, L"code"), L"app:code");
    EXPECT_EQ(FilterToken(FilterKind::Desktop, L"2"), L"#2");
    EXPECT_EQ(FilterToken(FilterKind::Monitor, L"2"), L"@2");
    const auto query = ParseQuery(FilterToken(FilterKind::App, L"Visual Studio Code"));
    ASSERT_EQ(query.filters.size(), 1u);
    EXPECT_EQ(query.filters[0].value, L"Visual Studio Code") << "round trip";
}
