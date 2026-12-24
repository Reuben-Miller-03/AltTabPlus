#include <gtest/gtest.h>

#include "AltTabPlus.Engine/History.h"
#include "TestHelpers.h"

using namespace AltTabPlus;
using namespace AltTabPlus::Engine;
using namespace std::chrono_literals;

namespace
{
    const auto kNow = std::chrono::system_clock::time_point{} + std::chrono::seconds(1'800'000'000);

    ClosedWindow Closed(const std::wstring& title, const std::wstring& exe = L"C:\\Tools\\app.exe")
    {
        WindowModel::WindowInfo window;
        window.title         = title;
        window.exePath       = exe;
        window.processName   = L"app.exe";
        window.monitorNumber = 2;
        window.bounds        = {10, 20, 810, 620};
        return ToClosedWindow(window, L"App", kNow);
    }
}

TEST(ClosedHistory, NewestFirstAndCapped)
{
    ClosedHistory history;
    for (int i = 0; i < 40; ++i)
        history.Add(Closed(L"Doc " + std::to_wstring(i)));
    ASSERT_EQ(history.Items().size(), ClosedHistory::kCapacity);
    EXPECT_EQ(history.Items().front().title, L"Doc 39");
    EXPECT_EQ(history.Items().back().title, L"Doc 10");
}

TEST(ClosedHistory, ClosingTheSameWindowAgainReplacesIt)
{
    ClosedHistory history;
    history.Add(Closed(L"Notes"));
    history.Add(Closed(L"Other"));
    history.Add(Closed(L"Notes"));
    ASSERT_EQ(history.Items().size(), 2u);
    EXPECT_EQ(history.Items().front().title, L"Notes");
}

TEST(ClosedHistory, SkipsWindowsWhoseAppCantStartAgain)
{
    ClosedHistory history;
    history.Add(Closed(L"Ghost", L""));
    EXPECT_TRUE(history.Empty());
}

TEST(ClosedHistory, KeepsWhereTheWindowWas)
{
    const auto closed = Closed(L"Notes");
    EXPECT_EQ(closed.appKey, L"C:\\Tools\\app.exe");
    EXPECT_EQ(closed.monitorNumber, 2);
    EXPECT_EQ(closed.bounds.right, 810);
    EXPECT_EQ(closed.closedAt, kNow);
}

TEST(ClosedHistory, RoundTripsThroughAFile)
{
    Tests::TempDirectory folder;
    ClosedHistory history;
    history.Add(Closed(L"Notes – ünïcode"));
    history.Add(Closed(L"Report", L"C:\\Office\\winword.exe"));
    const auto file = folder.Path() / L"history.json";
    ASSERT_TRUE(history.Save(file));
    const auto loaded = ClosedHistory::Load(file);
    EXPECT_EQ(loaded.Items(), history.Items());
}

TEST(ClosedHistory, BrokenFilesLoadEmpty)
{
    Tests::TempDirectory folder;
    const auto file = folder.Path() / L"history.json";
    Settings::WriteTextFileAtomic(file, "[1, 2");
    EXPECT_TRUE(ClosedHistory::Load(file).Empty());
    EXPECT_TRUE(ClosedHistory::FromJson(Settings::Json::parse(R"({"closed": [{"title": "x"}, 4]})")).Empty());
}

TEST(ClosedHistory, EntriesStartTheApp)
{
    ClosedHistory history;
    history.Add(Closed(L"Notes"));
    const auto entries = BuildClosedEntries(history);
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_EQ(entries[0].kind, EntryKind::Closed);
    EXPECT_EQ(entries[0].window.title, L"Notes");
    EXPECT_EQ(entries[0].displayName, L"Start App");
    EXPECT_FALSE(entries[0].IsWindowLike());
    ASSERT_TRUE(entries[0].palette);
    EXPECT_EQ(entries[0].palette->kind, PaletteKind::Launch);
    EXPECT_EQ(entries[0].palette->app, L"C:\\Tools\\app.exe");
}
