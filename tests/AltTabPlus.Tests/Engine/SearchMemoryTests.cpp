#include <gtest/gtest.h>

#include "AltTabPlus.Engine/SearchMemory.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Engine;
using namespace std::chrono_literals;

namespace
{
    const SearchMemory::TimePoint kNow = SearchMemory::TimePoint{} + 24h * 20000;
}

TEST(SearchMemory, NormalizesQueries)
{
    EXPECT_EQ(SearchMemory::Normalize(L"  Résumé   Draft "), L"resume draft");
    EXPECT_EQ(SearchMemory::TitlePattern(L"Inbox (12) - Outlook"), L"Inbox () - Outlook");
}

TEST(SearchMemory, RemembersTheLatestChoicePerQuery)
{
    SearchMemory memory;
    memory.RememberChoice(L"mail", L"outlook.exe", L"Inbox (3)");
    memory.RememberChoice(L"MAIL ", L"thunderbird.exe", L"Inbox");
    const auto* choice = memory.ChoiceFor(L"mail");
    ASSERT_NE(choice, nullptr);
    EXPECT_EQ(choice->appKey, L"thunderbird.exe");
    EXPECT_EQ(memory.ChoiceCount(), 1u);
    EXPECT_EQ(memory.ChoiceFor(L"other"), nullptr);
}

TEST(SearchMemory, FitPrefersTheSameKindOfWindow)
{
    SearchMemory memory;
    memory.RememberChoice(L"in", L"outlook.exe", L"Inbox (3) - Outlook");
    const auto& choice = *memory.ChoiceFor(L"in");
    EXPECT_EQ(SearchMemory::Fit(choice, L"outlook.exe", L"Inbox (27) - Outlook"), 2) << "digits ignored";
    EXPECT_EQ(SearchMemory::Fit(choice, L"outlook.exe", L"Calendar - Outlook"), 1);
    EXPECT_EQ(SearchMemory::Fit(choice, L"word.exe", L"Inbox (3) - Outlook"), 0);
}

TEST(SearchMemory, KeepsAtMostFiveHundredChoices)
{
    SearchMemory memory;
    for (int i = 0; i < 600; ++i)
        memory.RememberChoice(L"q" + std::to_wstring(i), L"a.exe", L"t");
    EXPECT_EQ(memory.ChoiceCount(), SearchMemory::kMaxChoices);
    EXPECT_EQ(memory.ChoiceFor(L"q0"), nullptr) << "the oldest went first";
    EXPECT_NE(memory.ChoiceFor(L"q599"), nullptr);
}

TEST(SearchMemory, FrequencyDecaysAndIsForgotten)
{
    SearchMemory memory;
    for (int i = 0; i < 4; ++i)
        memory.NoteActivation(L"code.exe", kNow);
    EXPECT_NEAR(memory.Frequency(L"code.exe", kNow), 4.0, 1e-9);
    EXPECT_NEAR(memory.Frequency(L"code.exe", kNow + SearchMemory::kHalfLife), 2.0, 1e-6);
    EXPECT_EQ(memory.Frequency(L"code.exe", kNow + SearchMemory::kForgetAfter + 1h), 0.0);
    EXPECT_EQ(memory.Frequency(L"other.exe", kNow), 0.0);
}

TEST(SearchMemory, FrequencyWeightIsBoundedAndOffAtZero)
{
    SearchMemory memory;
    for (int i = 0; i < 1000; ++i)
        memory.NoteActivation(L"code.exe", kNow);
    EXPECT_DOUBLE_EQ(memory.FrequencyWeight(L"code.exe", kNow, 0.0), 1.0);
    const double weight = memory.FrequencyWeight(L"code.exe", kNow, 0.5);
    EXPECT_GT(weight, 1.4);
    EXPECT_LE(weight, 1.5);
    EXPECT_DOUBLE_EQ(memory.FrequencyWeight(L"new.exe", kNow, 0.5), 1.0);
}

TEST(SearchMemory, RoundTripsThroughAFile)
{
    AltTabPlus::Tests::TempDirectory folder;
    SearchMemory memory;
    memory.RememberChoice(L"mail", L"outlook.exe", L"Inbox");
    memory.NoteActivation(L"outlook.exe", kNow);
    const auto file = folder.Path() / L"search-history.json";
    ASSERT_TRUE(memory.Save(file, kNow));
    const auto loaded = SearchMemory::Load(file);
    ASSERT_NE(loaded.ChoiceFor(L"mail"), nullptr);
    EXPECT_EQ(*loaded.ChoiceFor(L"mail"), *memory.ChoiceFor(L"mail"));
    EXPECT_NEAR(loaded.Frequency(L"outlook.exe", kNow), 1.0, 1e-6);
}

TEST(SearchMemory, BrokenOrMissingFilesLoadEmpty)
{
    AltTabPlus::Tests::TempDirectory folder;
    EXPECT_TRUE(SearchMemory::Load(folder.Path() / L"missing.json").Empty());
    const auto file = folder.Path() / L"broken.json";
    AltTabPlus::Settings::WriteTextFileAtomic(file, "{ not json");
    EXPECT_TRUE(SearchMemory::Load(file).Empty());
}

TEST(SearchMemory, ClearForgetsEverything)
{
    SearchMemory memory;
    memory.RememberChoice(L"mail", L"outlook.exe", L"Inbox");
    memory.NoteActivation(L"outlook.exe", kNow);
    memory.Clear();
    EXPECT_TRUE(memory.Empty());
}

TEST(Prediction, NeedsAClearHabit)
{
    const auto now = SearchMemory::TimePoint{} + std::chrono::hours(24 * 20000);
    SearchMemory memory;
    memory.NoteSwitch(L"mail", L"", L"browser", now);
    memory.NoteSwitch(L"mail", L"", L"browser", now);
    EXPECT_EQ(memory.PredictNext(L"mail", L"", now), L"") << "twice isn't a habit";
    memory.NoteSwitch(L"mail", L"", L"browser", now);
    EXPECT_EQ(memory.PredictNext(L"mail", L"", now), L"browser");
    memory.NoteSwitch(L"mail", L"", L"editor", now);
    memory.NoteSwitch(L"mail", L"", L"editor", now);
    memory.NoteSwitch(L"mail", L"", L"editor", now);
    EXPECT_EQ(memory.PredictNext(L"mail", L"", now), L"") << "half and half isn't clear";
    EXPECT_EQ(memory.PredictNext(L"other", L"", now), L"");
    EXPECT_EQ(memory.PredictNext(L"mail", L"", now + std::chrono::hours(24 * 90)), L"") << "forgotten";
}

TEST(Prediction, WhatCameBeforeCountsFirst)
{
    const auto now = SearchMemory::TimePoint{} + std::chrono::hours(24 * 20000);
    SearchMemory memory;
    for (int i = 0; i < 3; ++i)
        memory.NoteSwitch(L"browser", L"editor", L"editor", now);
    for (int i = 0; i < 9; ++i)
        memory.NoteSwitch(L"browser", L"mail", L"mail", now);
    EXPECT_EQ(memory.PredictNext(L"browser", L"editor", now), L"editor");
    EXPECT_EQ(memory.PredictNext(L"browser", L"mail", now), L"mail");
    EXPECT_EQ(memory.PredictNext(L"browser", L"notes", now), L"mail") << "a new situation: the usual one";
}

TEST(Prediction, IsSavedBoundedAndCleared)
{
    const auto now = SearchMemory::TimePoint{} + std::chrono::hours(24 * 20000);
    SearchMemory memory;
    for (int i = 0; i < 3; ++i)
        memory.NoteSwitch(L"a", L"b", L"c", now);
    auto loaded = SearchMemory::FromJson(memory.ToJson(now));
    EXPECT_EQ(loaded.PredictNext(L"a", L"b", now), L"c");
    for (int i = 0; i < 1000; ++i)
        loaded.NoteSwitch(L"app" + std::to_wstring(i), L"", L"x", now + std::chrono::seconds(i + 1));
    EXPECT_LE(loaded.ToJson(now)["switches"].size(), SearchMemory::kMaxSituations);
    loaded.Clear();
    EXPECT_TRUE(loaded.Empty());
    EXPECT_TRUE(SearchMemory::FromJson({{"switches", {{"a", 5}, {"b", {{"c", "x"}}}}}}).Empty());
}
