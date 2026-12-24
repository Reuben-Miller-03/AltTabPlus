#include <gtest/gtest.h>

#include <set>

#include "AltTabPlus.Engine/OverlayModel.h"
#include "AltTabPlus.Engine/SampleData.h"

using namespace AltTabPlus::Engine;

TEST(SampleData, EverySetIsStableAndDistinct)
{
    for (const auto set : AllSampleSets())
    {
        const auto entries = SampleEntries(set);
        ASSERT_FALSE(entries.empty()) << static_cast<int>(set);
        EXPECT_FALSE(SampleSetName(set).empty());
        std::set<std::pair<HWND, std::wstring>> keys;
        for (const auto& entry : entries)
        {
            EXPECT_FALSE(entry.window.title.empty());
            EXPECT_TRUE(keys.insert({entry.window.hwnd, entry.tabId}).second)
                << "entries are told apart by window and tab";
        }
        EXPECT_EQ(entries.size(), SampleEntries(set).size()) << "the same every time";
    }
    EXPECT_EQ(SampleEntries(SampleSet::One).size(), 1u);
    EXPECT_EQ(SampleEntries(SampleSet::Eight).size(), 8u);
    EXPECT_EQ(SampleEntries(SampleSet::Sixty).size(), 60u);
}

TEST(SampleData, SetsCoverTheStatesTheDesignerShows)
{
    const auto states = SampleEntries(SampleSet::States);
    EXPECT_EQ(FieldValue(states[0], "state", 1), L"minimized");
    EXPECT_EQ(FieldValue(states[1], "state", 2), L"maximized");
    EXPECT_EQ(FieldValue(states[2], "hung", 3), L"true");
    EXPECT_EQ(FieldValue(states[3], "elevated", 4), L"true");
    EXPECT_EQ(FieldValue(states[4], "pinned", 5), L"true");

    const auto elsewhere = SampleEntries(SampleSet::Elsewhere);
    EXPECT_EQ(FieldValue(elsewhere[1], "monitor.name", 2), L"DELL U2720Q");
    EXPECT_EQ(FieldValue(elsewhere[2], "desktop.name", 3), L"Desktop 3");
    EXPECT_TRUE(elsewhere[2].window.onOtherDesktop);

    const auto tabs = SampleEntries(SampleSet::Tabs);
    EXPECT_EQ(FieldValue(tabs[0], "kind", 1), L"tab");
    EXPECT_EQ(FieldValue(tabs[0], "tab.parentTitle", 1), L"Microsoft Edge");

    const auto typical = SampleEntries(SampleSet::Typical);
    EXPECT_EQ(FieldValue(typical[0], "lastActivatedAgo", 1, SampleNow()), L"7 min");
    EXPECT_EQ(FieldValue(typical[1], "appName", 2), L"Word");
}
