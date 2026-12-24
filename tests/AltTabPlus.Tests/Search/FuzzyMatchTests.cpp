#include <gtest/gtest.h>

#include <chrono>
#include <string>
#include <vector>

#include "AltTabPlus.Search/FuzzyMatch.h"

using namespace AltTabPlus::Search;

namespace
{
    std::optional<TermMatch> MatchOf(const wchar_t* term, const wchar_t* text)
    {
        Matcher matcher;
        return matcher.Match(Pattern(term).Terms().at(0), text);
    }

    int ScoreOf(const wchar_t* term, const wchar_t* text)
    {
        auto match = MatchOf(term, text);
        return match ? match->score : -1;
    }
}

TEST(FuzzyMatch, FoldsCaseAcrossScripts)
{
    EXPECT_EQ(FoldCase(L'A'), L'a');
    EXPECT_EQ(FoldCase(L'z'), L'z');
    EXPECT_EQ(FoldCase(L'É'), L'é'); // É → é
    EXPECT_EQ(FoldCase(L'Ł'), L'ł'); // Ł → ł
    EXPECT_EQ(FoldCase(L'Α'), L'α'); // Α → α
    EXPECT_EQ(FoldCase(L'П'), L'п'); // П → п
    EXPECT_EQ(FoldCase(L'Ё'), L'ё'); // Ё → ё
    EXPECT_EQ(FoldCase(L'×'), L'×'); // × has no case
}

TEST(FuzzyMatch, NeedsASubsequence)
{
    EXPECT_TRUE(MatchOf(L"ntpd", L"Notepad"));
    EXPECT_FALSE(MatchOf(L"dap", L"Notepad")) << "order matters";
    EXPECT_FALSE(MatchOf(L"notepadd", L"Notepad"));
}

TEST(FuzzyMatch, PatternSplitsTermsAndFoldsThem)
{
    const Pattern pattern(L"  Visual  STUDIO ");
    ASSERT_EQ(pattern.Terms().size(), 2u);
    EXPECT_EQ(pattern.Terms()[0], L"visual");
    EXPECT_EQ(pattern.Terms()[1], L"studio");
    EXPECT_TRUE(Pattern(L"   ").Empty());
}

TEST(FuzzyMatch, WordStartsBeatTheMiddleOfWords)
{
    EXPECT_GT(ScoreOf(L"ch", L"Chrome"), ScoreOf(L"ch", L"Research"));
    EXPECT_GT(ScoreOf(L"term", L"Windows Terminal"), ScoreOf(L"term", L"Determined"));
}

TEST(FuzzyMatch, CamelCaseHumpsCount)
{
    const auto match = MatchOf(L"vs", L"VisualStudio");
    ASSERT_TRUE(match);
    EXPECT_EQ(match->positions, (std::vector<int>{0, 6}));
}

TEST(FuzzyMatch, PicksTheBestAlignmentNotTheFirst)
{
    // "a" at the very start then "b" after a gap, or the consecutive "ab" after a space.
    const auto match = MatchOf(L"ab", L"a_b ab");
    ASSERT_TRUE(match);
    EXPECT_EQ(match->positions, (std::vector<int>{4, 5}));
}

TEST(FuzzyMatch, ConsecutiveRunsBeatScatteredLetters)
{
    EXPECT_GT(ScoreOf(L"note", L"Notepad"), ScoreOf(L"note", L"No other text here"));
}

TEST(FuzzyMatch, NonLatinText)
{
    const auto match = MatchOf(L"поч", L"Входящие — Почта");
    ASSERT_TRUE(match);
    EXPECT_EQ(match->positions.front(), 11);
    EXPECT_TRUE(MatchOf(L"東京", L"天気 東京 - Browser"));
}

TEST(FuzzyMatch, RangesMergeAdjacentPositions)
{
    EXPECT_EQ(ToRanges({5, 0, 1, 2, 7, 6}), (std::vector<Range>{{0, 3}, {5, 3}}));
    EXPECT_TRUE(ToRanges({}).empty());
}

TEST(Rank, EveryTermMustMatchTitleOrApp)
{
    const std::vector<Candidate> candidates = {
        {L"README.md - Visual Studio Code", L"Code", 0},
        {L"Inbox - Outlook", L"OUTLOOK", 1},
        {L"Visual Studio 2026", L"devenv", 2},
    };
    const auto hits = Rank(Pattern(L"vis code"), candidates);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits[0].index, 0);
    EXPECT_FALSE(hits[0].title.empty());

    const auto byApp = Rank(Pattern(L"devenv"), candidates);
    ASSERT_EQ(byApp.size(), 1u);
    EXPECT_EQ(byApp[0].index, 2);
    EXPECT_TRUE(byApp[0].title.empty());
    EXPECT_EQ(byApp[0].appName, (std::vector<Range>{{0, 6}}));
}

TEST(Rank, BetterMatchesFirstAndRecencyBreaksTies)
{
    const std::vector<Candidate> candidates = {
        {L"Terminal", L"wt", 5},
        {L"Terminal", L"wt", 1},
        {L"Determined", L"app", 0},
    };
    const auto hits = Rank(Pattern(L"term"), candidates);
    ASSERT_EQ(hits.size(), 3u);
    EXPECT_EQ(hits[0].index, 1) << "same match, more recent";
    EXPECT_EQ(hits[1].index, 0);
    EXPECT_EQ(hits[2].index, 2) << "a weak match loses even when most recent";
    EXPECT_GT(RecencyWeight(0), RecencyWeight(1));
    EXPECT_GE(RecencyWeight(100), 1.0);
}

TEST(Rank, EmptyPatternKeepsEverythingInOrder)
{
    const std::vector<Candidate> candidates = {{L"b", L"", 3}, {L"a", L"", 0}};
    const auto hits                         = Rank(Pattern(L""), candidates);
    ASSERT_EQ(hits.size(), 2u);
    EXPECT_EQ(hits[0].index, 0);
    EXPECT_EQ(hits[1].index, 1);
}

TEST(Rank, FiveHundredWindowsInUnderAMillisecond)
{
    // Search filter over 500 windows < 1 ms (Release).
    const std::vector<std::wstring> words = {L"Document", L"Project", L"Inbox",    L"Visual", L"Studio",
                                             L"Terminal", L"Notes",   L"Report",   L"Chrome", L"Settings",
                                             L"Explorer", L"Music",   L"Calendar", L"Budget", L"Photos"};
    std::vector<std::wstring> titles;
    std::vector<std::wstring> apps;
    for (int i = 0; i < 500; ++i)
    {
        titles.push_back(words[i % words.size()] + L" " + std::to_wstring(i) + L" - " + words[(i * 7) % words.size()] +
                         L" " + words[(i * 3) % words.size()] + L" window title");
        apps.push_back(words[(i * 11) % words.size()] + L".exe");
    }
    std::vector<Candidate> candidates;
    for (int i = 0; i < 500; ++i)
    {
        candidates.push_back({titles[i], apps[i], i});
    }

    for (const wchar_t* query : {L"vsc", L"term 4", L"budget report", L"zzz"})
    {
        const Pattern pattern(query);
        Rank(pattern, candidates); // warm up
        const auto start    = std::chrono::steady_clock::now();
        constexpr int kRuns = 20;
        for (int run = 0; run < kRuns; ++run)
        {
            Rank(pattern, candidates);
        }
        const auto each = (std::chrono::steady_clock::now() - start) / kRuns;
#ifdef NDEBUG
        EXPECT_LT(each, std::chrono::milliseconds(1)) << "query " << query;
#else
        EXPECT_LT(each, std::chrono::milliseconds(50)) << "Debug builds are slower; Release must be < 1 ms";
#endif
    }
}

TEST(MatchModes, WordPrefixNeedsWordStarts)
{
    Matcher matcher;
    const MatchOptions words{MatchMode::WordPrefix};
    EXPECT_TRUE(matcher.Match(Pattern(L"stu").Terms()[0], L"Visual Studio", words));
    EXPECT_TRUE(matcher.Match(Pattern(L"vis").Terms()[0], L"Visual Studio", words));
    EXPECT_FALSE(matcher.Match(Pattern(L"tud").Terms()[0], L"Visual Studio", words));
    EXPECT_FALSE(matcher.Match(Pattern(L"vs").Terms()[0], L"Visual Studio", words)) << "not fuzzy";
}

TEST(MatchModes, SubstringNeedsAContiguousRun)
{
    Matcher matcher;
    const MatchOptions substring{MatchMode::Substring};
    EXPECT_TRUE(matcher.Match(Pattern(L"tud").Terms()[0], L"Visual Studio", substring));
    EXPECT_FALSE(matcher.Match(Pattern(L"vs").Terms()[0], L"Visual Studio", substring));
    const auto match = matcher.Match(Pattern(L"tud").Terms()[0], L"Visual Studio", substring);
    ASSERT_TRUE(match);
    EXPECT_EQ(match->positions, (std::vector<int>{8, 9, 10}));
}

TEST(RankOptions, ExtraFieldsMatchButScoreLower)
{
    const std::vector<std::wstring_view> extras = {L"devenv.exe"};
    std::vector<Candidate> candidates = {{L"Solution1", L"Visual Studio", 0}, {L"devenv notes", L"Notepad", 1}};
    candidates[0].extras              = extras;
    const auto hits                   = Rank(Pattern(L"devenv"), candidates);
    ASSERT_EQ(hits.size(), 2u);
    EXPECT_EQ(hits[0].index, 1) << "the title match wins";
    EXPECT_EQ(hits[1].index, 0) << "found through the process name";
    EXPECT_TRUE(hits[1].title.empty()) << "nothing to highlight in the title";
}

TEST(RankOptions, ExactMatchesComeFirstThenPriority)
{
    std::vector<Candidate> candidates = {
        {L"Mail - Outlook", L"Outlook", 0}, {L"mail", L"Notes", 5}, {L"Mailbox cleanup", L"Word", 1}};
    candidates[2].priority = 1;
    const auto hits        = Rank(Pattern(L"mail"), candidates);
    ASSERT_EQ(hits.size(), 3u);
    EXPECT_EQ(hits[0].index, 1);
    EXPECT_TRUE(hits[0].exact);
    EXPECT_EQ(hits[1].index, 2) << "learned shortcut";
    EXPECT_EQ(hits[2].index, 0);
}

TEST(RankOptions, WeightAndRecencyStrength)
{
    std::vector<Candidate> candidates = {{L"Report", L"Word", 0}, {L"Report", L"Word", 10}};
    auto hits                         = Rank(Pattern(L"rep"), candidates);
    ASSERT_EQ(hits.size(), 2u);
    EXPECT_EQ(hits[0].index, 0) << "more recent";
    candidates[1].weight = 3.0;
    hits                 = Rank(Pattern(L"rep"), candidates);
    EXPECT_EQ(hits[0].index, 1) << "frequency outweighs recency";
    candidates[1].weight = 1.0;
    hits                 = Rank(Pattern(L"rep"), candidates, {MatchMode::Fuzzy, 0.0});
    EXPECT_DOUBLE_EQ(hits[0].score, hits[1].score) << "recency off";
}

TEST(Rank, FiveHundredWindowsAndFiveHundredTabsInUnderTwoMilliseconds)
{
    // 500 windows + 500 tabs, every search field on, < 2 ms (Release).
    const std::vector<std::wstring> words = {L"Document", L"Project", L"Inbox",    L"Visual", L"Studio",
                                             L"Terminal", L"Notes",   L"Report",   L"Chrome", L"Settings",
                                             L"Explorer", L"Music",   L"Calendar", L"Budget", L"Photos"};
    std::vector<std::wstring> titles, apps;
    std::vector<std::vector<std::wstring>> extraText;
    for (int i = 0; i < 1000; ++i)
    {
        titles.push_back(words[i % words.size()] + L" " + std::to_wstring(i) + L" - " + words[(i * 7) % words.size()] +
                         L" " + words[(i * 3) % words.size()] + (i < 500 ? L" window title" : L" – tab"));
        apps.push_back(words[(i * 11) % words.size()]);
        extraText.push_back({words[(i * 11) % words.size()] + L".exe",
                             L"C:\\Program Files\\" + words[(i * 11) % words.size()] + L"\\app.exe",
                             L"Display " + std::to_wstring(i % 3 + 1), L"Desktop " + std::to_wstring(i % 4 + 1)});
    }
    std::vector<std::vector<std::wstring_view>> extras(1000);
    std::vector<Candidate> candidates;
    for (int i = 0; i < 1000; ++i)
    {
        for (const auto& text : extraText[i])
            extras[i].push_back(text);
        Candidate candidate{titles[i], apps[i], i};
        candidate.extras = extras[i];
        candidates.push_back(candidate);
    }
    for (const wchar_t* query : {L"vsc", L"term 4", L"budget report", L"zzz", L"display 2"})
    {
        const Pattern pattern(query);
        Rank(pattern, candidates);
        const auto start    = std::chrono::steady_clock::now();
        constexpr int kRuns = 10;
        for (int run = 0; run < kRuns; ++run)
            Rank(pattern, candidates);
        const auto each = (std::chrono::steady_clock::now() - start) / kRuns;
#ifdef NDEBUG
        EXPECT_LT(each, std::chrono::milliseconds(2)) << "query " << query;
#else
        EXPECT_LT(each, std::chrono::milliseconds(100)) << "Debug builds are slower; Release must be < 2 ms";
#endif
    }
}

namespace
{
    std::vector<int> TypoHits(const wchar_t* query, const std::vector<std::wstring>& titles, bool typos = true)
    {
        std::vector<Candidate> candidates;
        for (const auto& title : titles)
            candidates.push_back({title, L"", 0});
        RankOptions options;
        options.typos = typos;
        std::vector<int> found;
        for (const auto& hit : Rank(Pattern(query), candidates, options))
            found.push_back(hit.index);
        return found;
    }
}

TEST(Typos, SmallMistakesFindTheWord)
{
    const std::vector<std::wstring> titles = {L"Inbox - Outlook", L"New tab - Google Chrome", L"Visual Studio Code",
                                              L"Spotify"};
    EXPECT_EQ(TypoHits(L"chorme", titles), std::vector<int>{1}) << "swapped letters";
    EXPECT_EQ(TypoHits(L"chrpme", titles), std::vector<int>{1}) << "a wrong letter";
    EXPECT_EQ(TypoHits(L"chrrome", titles), std::vector<int>{1}) << "an extra letter";
    EXPECT_EQ(TypoHits(L"psotify", titles), std::vector<int>{3}) << "the first two swapped";
    EXPECT_EQ(TypoHits(L"spotifi", titles), std::vector<int>{3});
    EXPECT_EQ(TypoHits(L"visual stduio", titles), std::vector<int>{2}) << "other terms still match as typed";
}

TEST(Typos, OnlySensibleGuesses)
{
    const std::vector<std::wstring> titles = {L"Chrome", L"Calendar"};
    EXPECT_TRUE(TypoHits(L"chorme", titles, false).empty()) << "off";
    EXPECT_TRUE(TypoHits(L"xhrome", titles).empty()) << "the first letter has to be right";
    EXPECT_TRUE(TypoHits(L"cxz", titles).empty()) << "too short to guess";
    EXPECT_TRUE(TypoHits(L"cxxxme", titles).empty()) << "too many mistakes";
}

TEST(Typos, NeverPushAsideWhatMatchesAsTyped)
{
    EXPECT_EQ(TypoHits(L"form", {L"Fomr", L"Platform"}), std::vector<int>{1});
}

TEST(Typos, HighlightTheWordTheyMeant)
{
    const std::vector<Candidate> candidates = {{L"Google Chrome", L"", 0}};
    RankOptions options;
    options.typos   = true;
    const auto hits = Rank(Pattern(L"chorme"), candidates, options);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits[0].title, (std::vector<Range>{{7, 6}}));
}

TEST(Typos, AThousandEntriesInUnderTwoMilliseconds)
{
    std::vector<std::wstring> titles;
    for (int i = 0; i < 1000; ++i)
        titles.push_back(L"Chart comparison " + std::to_wstring(i) + L" - Company Chat - Calendar Client");
    std::vector<Candidate> candidates;
    for (const auto& title : titles)
        candidates.push_back({title, L"Chromium", 0});
    RankOptions options;
    options.typos       = true;
    const auto start    = std::chrono::steady_clock::now();
    constexpr int kRuns = 5;
    for (int run = 0; run < kRuns; ++run)
        EXPECT_FALSE(Rank(Pattern(L"calemdar"), candidates, options).empty());
    const auto each = (std::chrono::steady_clock::now() - start) / kRuns;
#ifdef NDEBUG
    EXPECT_LT(each, std::chrono::milliseconds(2));
#else
    EXPECT_LT(each, std::chrono::milliseconds(150));
#endif
}
