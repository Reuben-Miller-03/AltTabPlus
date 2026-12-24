#include <gtest/gtest.h>

#include <string>

#include "AltTabPlus.Search/Fold.h"
#include "AltTabPlus.Search/FuzzyMatch.h"

using namespace AltTabPlus::Search;

TEST(Fold, DropsLatinAccents)
{
    EXPECT_EQ(FoldText(L"Café Résumé", true), L"cafe resume");
    EXPECT_EQ(FoldText(L"ÀÉÎÕÜÇÑ", true), L"aeiouc"
                                          L"n");
    EXPECT_EQ(FoldText(L"Łódź Kraków", true), L"lodz krakow");
    EXPECT_EQ(FoldText(L"Ștefan Țară", true), L"stefan tara"); // Romanian comma-below
    EXPECT_EQ(FoldText(L"ǎǐǒǔ", true), L"aiou");               // Pinyin tones
}

TEST(Fold, KeepsLettersThatAreNotAccentedBaseLetters)
{
    EXPECT_EQ(FoldText(L"Straße", true), L"straße");
    EXPECT_EQ(FoldText(L"Æsir Œuvre", true), L"æsir œuvre");
}

TEST(Fold, FoldsFullWidthToHalfWidth)
{
    EXPECT_EQ(FoldText(L"ＡＢＣ１２３", true), L"abc123");
    EXPECT_EQ(FoldText(L"Ｃａｆé", true), L"cafe");
    EXPECT_EQ(FoldAccent(0x3000), L' ');
}

TEST(Fold, FoldsGreekTonosAndCyrillicYo)
{
    EXPECT_EQ(FoldText(L"Ελληνικά", true), L"ελληνικα");
    EXPECT_EQ(FoldText(L"όλα", true), L"ολα");
    EXPECT_EQ(FoldText(L"Ёлка", true), L"елка");
}

TEST(Fold, LeavesOtherScriptsAlone)
{
    // CJK, kana and Hangul have no case or accents to fold; IME input matches as typed.
    EXPECT_EQ(FoldText(L"日本語のメモ", true), L"日本語のメモ");
    EXPECT_EQ(FoldText(L"한국어", true), L"한국어");
}

TEST(Fold, OffKeepsAccentsButStillFoldsCase)
{
    EXPECT_EQ(FoldText(L"Café", false), L"café");
    EXPECT_EQ(FoldText(L"ＡＢＣ", false), L"ＡＢＣ") << "full-width has no case of its own here";
}

TEST(Fold, KeepsOneCharacterPerCharacter)
{
    const std::wstring text = L"Ünïcödé ＷＩＤＥ 日本 Ёж";
    EXPECT_EQ(FoldText(text, true).size(), text.size()) << "highlight positions index the original text";
}

TEST(Fold, SearchMatchesAcrossAccentsBothWays)
{
    Matcher matcher;
    EXPECT_TRUE(matcher.Match(Pattern(L"resume").Terms()[0], L"Résumé.docx"));
    EXPECT_TRUE(matcher.Match(Pattern(L"résumé").Terms()[0], L"Resume.docx"));
    EXPECT_TRUE(matcher.Match(Pattern(L"ｃｏｄｅ").Terms()[0], L"Visual Studio Code"));
    EXPECT_FALSE(matcher.Match(Pattern(L"resume", false).Terms()[0], L"Résumé.docx", {MatchMode::Fuzzy, false}))
        << "folding off: accents must match";
}

TEST(Fold, HighlightsTheOriginalCharacters)
{
    const std::vector<Candidate> candidates = {{L"Café Noir", L"app.exe", 0}};
    const auto hits                         = Rank(Pattern(L"cafe"), candidates);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits[0].title, (std::vector<Range>{{0, 4}}));
}

TEST(Fold, MatchesJapaneseAndKoreanTitles)
{
    const std::vector<Candidate> candidates = {{L"会議メモ - メモ帳", L"notepad.exe", 0},
                                               {L"보고서 - Word", L"winword.exe", 1},
                                               {L"Inbox", L"outlook.exe", 2}};
    auto hits                               = Rank(Pattern(L"メモ"), candidates);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits[0].index, 0);
    hits = Rank(Pattern(L"보고"), candidates);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits[0].index, 1);
}
