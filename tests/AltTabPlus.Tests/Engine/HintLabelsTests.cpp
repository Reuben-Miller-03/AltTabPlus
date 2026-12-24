#include <gtest/gtest.h>

#include <set>
#include <vector>

#include "AltTabPlus.Engine/HintLabels.h"

using AltTabPlus::Engine::HintLabels;

namespace
{
    HWND Window(std::uintptr_t n)
    {
        return reinterpret_cast<HWND>(n * 16);
    }

    std::vector<HWND> Windows(std::uintptr_t count)
    {
        std::vector<HWND> windows;
        for (std::uintptr_t i = 1; i <= count; ++i)
            windows.push_back(Window(i));
        return windows;
    }
}

TEST(HintLabels, OneLetterWhileTheWindowsFit)
{
    HintLabels hints;
    hints.Assign(Windows(3));
    EXPECT_EQ(hints.LabelFor(Window(1)), L"a");
    EXPECT_EQ(hints.LabelFor(Window(2)), L"s");
    EXPECT_EQ(hints.LabelFor(Window(3)), L"d");
    EXPECT_EQ(hints.Find(L"S"), Window(2)) << "case doesn't matter";
    EXPECT_FALSE(hints.Find(L"q"));
}

TEST(HintLabels, TwoLettersForMoreWindowsAndNoneIsAPrefixOfAnother)
{
    HintLabels hints;
    const auto windows = Windows(12);
    hints.Assign(windows);
    std::set<std::wstring> labels;
    for (const HWND window : windows)
    {
        const auto label = hints.LabelFor(window);
        EXPECT_EQ(label.size(), 2u);
        labels.emplace(label);
    }
    EXPECT_EQ(labels.size(), 12u) << "unique";
    EXPECT_TRUE(hints.IsPrefix(L"a"));
    EXPECT_FALSE(hints.Find(L"a")) << "a single letter isn't a whole label now";
}

TEST(HintLabels, LabelsStayWithTheirWindows)
{
    HintLabels hints;
    hints.Assign(std::vector<HWND>{Window(1), Window(2), Window(3)});
    const std::wstring third(hints.LabelFor(Window(3)));
    // Window 2 closes, a new one opens, and the order changes: window 3 keeps its label and the
    // newcomer takes the free one.
    hints.Assign(std::vector<HWND>{Window(3), Window(4), Window(1)});
    EXPECT_EQ(hints.LabelFor(Window(3)), third);
    EXPECT_EQ(hints.LabelFor(Window(1)), L"a");
    EXPECT_EQ(hints.LabelFor(Window(4)), L"s");
    EXPECT_EQ(hints.LabelFor(Window(2)), L"") << "closed";
}

TEST(HintLabels, CustomAlphabetIsCleanedUp)
{
    HintLabels hints(L"JKjk ");
    EXPECT_EQ(hints.Alphabet(), L"jk");
    hints.Assign(Windows(3));
    EXPECT_EQ(hints.LabelFor(Window(1)).size(), 2u) << "two letters can't label three windows alone";
    EXPECT_TRUE(hints.InAlphabet(L"KJ"));
    EXPECT_FALSE(hints.InAlphabet(L"jx"));
    EXPECT_EQ(HintLabels(L"x").Alphabet(), L"asdfghjkl") << "too short: the default";
}
