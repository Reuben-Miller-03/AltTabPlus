#include <gtest/gtest.h>

#include "AltTabPlus.Search/ScreenText.h"

using namespace AltTabPlus::Search;

namespace
{
    std::optional<std::wstring> Find(std::wstring_view text, std::wstring_view query)
    {
        return ScreenText(text).Find(Pattern(query, true));
    }
}

TEST(ScreenText, TidiesWhatTheRecogniserGives)
{
    EXPECT_EQ(ScreenText(L"  one\r\n two\t\tthree ").Text(), L"one two three");
    EXPECT_EQ(ScreenText(L"\u6587 \u5B57 \u8BC6 \u522B in Windows").Text(), L"\u6587\u5B57\u8BC6\u522B in Windows");
    EXPECT_EQ(ScreenText(std::wstring(50000, L'a')).Text().size(), ScreenText::kMaxLength);
}

TEST(ScreenText, FindsWordsByTheirStart)
{
    EXPECT_EQ(Find(L"Invoice 2291 is due on Friday", L"invoice"), L"Invoice 2291 is due on Friday");
    EXPECT_TRUE(Find(L"Invoice 2291 is due on Friday", L"fri inv")) << "every word, in any order";
    EXPECT_FALSE(Find(L"Invoice 2291 is due on Friday", L"invoice monday"));
    EXPECT_FALSE(Find(L"Restart the computer", L"start")) << "inside a word";
    EXPECT_TRUE(Find(L"R\u00E9sum\u00E9 (draft)", L"resume"));
    EXPECT_TRUE(Find(L"\u6253\u5F00\u6587\u4EF6\u5939\u7A97\u53E3", L"\u6587\u4EF6\u5939")) << "no spaces to go by";
    EXPECT_FALSE(Find(L"An apple", L"an")) << "too short to mean anything";
    EXPECT_FALSE(Find(L"", L"anything"));
}

TEST(ScreenText, ShowsAFewWordsAroundTheMatch)
{
    const std::wstring text = L"Dear all, please find the notes from the quarterly budget review attached to this "
                              L"message, along with last year's figures for comparison.";
    EXPECT_EQ(Find(text, L"quarterly budget"),
              L"\u2026the quarterly budget review attached to this message, along\u2026");
}
