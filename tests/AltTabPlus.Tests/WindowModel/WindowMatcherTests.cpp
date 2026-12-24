#include <gtest/gtest.h>

#include "AltTabPlus.WindowModel/WindowMatcher.h"

using namespace AltTabPlus::WindowModel;

namespace
{
    WindowInfo Window(const wchar_t* title, const wchar_t* exePath, const wchar_t* className = L"Chrome_WidgetWin_1",
                      const wchar_t* aumid = L"")
    {
        WindowInfo info;
        info.title   = title;
        info.exePath = exePath;
        const std::wstring path(exePath);
        info.processName    = path.substr(path.find_last_of(L'\\') + 1);
        info.className      = className;
        info.appUserModelId = aumid;
        return info;
    }

    WindowMatcher Make(WindowMatchSpec spec)
    {
        auto result = WindowMatcher::Create(std::move(spec));
        EXPECT_TRUE(result.matcher.has_value()) << result.error;
        return *result.matcher;
    }

    const WindowInfo chrome =
        Window(L"Inbox (3) - Gmail - Google Chrome", L"C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe");
    const WindowInfo game = Window(L"Elden Ring", L"D:\\Games\\EldenRing\\eldenring.exe", L"ELDEN RING");
    const WindowInfo calc = Window(L"Calculator", L"C:\\Program Files\\WindowsApps\\CalculatorApp.exe",
                                   L"ApplicationFrameWindow", L"Microsoft.WindowsCalculator_8wekyb3d8bbwe!App");
}

TEST(WildcardMatch, Basics)
{
    EXPECT_TRUE(WildcardMatch(L"chrome.exe", L"chrome.exe"));
    EXPECT_TRUE(WildcardMatch(L"CHROME.EXE", L"chrome.exe")) << "case-insensitive";
    EXPECT_FALSE(WildcardMatch(L"chrome.exe", L"chrome.exe.bak"));
    EXPECT_TRUE(WildcardMatch(L"*", L""));
    EXPECT_TRUE(WildcardMatch(L"*", L"anything"));
    EXPECT_FALSE(WildcardMatch(L"", L"x"));
    EXPECT_TRUE(WildcardMatch(L"", L""));
    EXPECT_TRUE(WildcardMatch(L"*code*.exe", L"VSCode-Insiders.exe"));
    EXPECT_TRUE(WildcardMatch(L"c?lc.exe", L"calc.exe"));
    EXPECT_FALSE(WildcardMatch(L"c?lc.exe", L"clc.exe"));
    EXPECT_TRUE(WildcardMatch(L"D:\\Games\\*", L"d:\\games\\EldenRing\\eldenring.exe"));
    EXPECT_TRUE(WildcardMatch(L"a*b*c", L"aXXbYYbZZc")) << "backtracking";
    EXPECT_FALSE(WildcardMatch(L"a*b*c", L"aXXbYYbZZ"));
    EXPECT_TRUE(WildcardMatch(L"\u00c9DITEUR*", L"\u00e9diteur.exe")) << "non-ASCII case folding";
}

TEST(WindowMatcher, ProcessNameRule)
{
    const auto matcher = Make({.processName = L"chrome.exe"});
    EXPECT_TRUE(matcher.Matches(chrome));
    EXPECT_FALSE(matcher.Matches(game));
}

TEST(WindowMatcher, ExePathWildcardRule)
{
    const auto matcher = Make({.exePath = L"D:\\Games\\*"});
    EXPECT_TRUE(matcher.Matches(game));
    EXPECT_FALSE(matcher.Matches(chrome));
}

TEST(WindowMatcher, AumidAndClassRules)
{
    EXPECT_TRUE(Make({.appUserModelId = L"Microsoft.WindowsCalculator_*"}).Matches(calc));
    EXPECT_FALSE(Make({.appUserModelId = L"Microsoft.WindowsCalculator_*"}).Matches(chrome));
    EXPECT_TRUE(Make({.className = L"elden ring"}).Matches(game));
}

TEST(WindowMatcher, TitleRegexIsCaseInsensitiveAndSearchesAnywhere)
{
    const auto matcher = Make({.titleRegex = L"gmail"});
    EXPECT_TRUE(matcher.Matches(chrome));
    EXPECT_FALSE(matcher.Matches(game));
    EXPECT_TRUE(Make({.titleRegex = L"^inbox \\(\\d+\\)"}).Matches(chrome));
    EXPECT_FALSE(Make({.titleRegex = L"^Gmail"}).Matches(chrome)) << "anchored";
}

TEST(WindowMatcher, AllConditionsMustMatch)
{
    const auto matcher = Make({.processName = L"chrome.exe", .titleRegex = L"YouTube"});
    EXPECT_FALSE(matcher.Matches(chrome));
    auto youtube  = chrome;
    youtube.title = L"Music - YouTube - Google Chrome";
    EXPECT_TRUE(matcher.Matches(youtube));
}

TEST(WindowMatcher, RejectsEmptySpecAndBadRegex)
{
    auto empty = WindowMatcher::Create({});
    EXPECT_FALSE(empty.matcher.has_value());
    EXPECT_FALSE(empty.error.empty());

    auto bad = WindowMatcher::Create({.titleRegex = L"(unclosed"});
    EXPECT_FALSE(bad.matcher.has_value());
    EXPECT_NE(bad.error.find("(unclosed"), std::string::npos);
}

TEST(WindowMatcherSet, FirstMatchWins)
{
    WindowMatcherSet set;
    set.Add(Make({.exePath = L"D:\\Games\\*"}));
    set.Add(Make({.processName = L"*.exe"}));
    EXPECT_EQ(set.FirstMatch(game), 0u);
    EXPECT_EQ(set.FirstMatch(chrome), 1u);
    EXPECT_TRUE(set.AnyMatch(calc));
    EXPECT_EQ(set.Size(), 2u);
    EXPECT_FALSE(WindowMatcherSet{}.AnyMatch(chrome));
}
