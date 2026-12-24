#include <gtest/gtest.h>

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <vector>

#include "AltTabPlus.Integrations/Backoff.h"
#include "AltTabPlus.Integrations/TabService.h"
#include "AltTabPlus.Integrations/TabStore.h"
#include "AltTabPlus.Integrations/UiaTabSource.h"
#include "AltTabPlus.Settings/Json.h"

using namespace AltTabPlus::Integrations;
using namespace std::chrono_literals;
using AltTabPlus::Settings::ParseJson;

namespace
{
    HWND Handle(int n)
    {
        return reinterpret_cast<HWND>(static_cast<std::uintptr_t>(n));
    }

    TabInfo Tab(const wchar_t* id, const wchar_t* title, int index, bool selected = false)
    {
        return {id, title, index, selected};
    }

    std::vector<std::wstring> Ids(const std::vector<TabStore::Tab>& tabs)
    {
        std::vector<std::wstring> ids;
        for (const auto& tab : tabs)
            ids.push_back(tab.info.id);
        return ids;
    }

    // Recorded with `AltTabPlus.Tests.exe --record-tabs <class>`.
    // Edge 156.0.4314.50, Windows 11 24H2, October 2026.
    constexpr const char* kEdge156 = R"({
      "app": "edge",
      "elements": [
        {"type": 50019, "class": "EdgeTab", "id": "42.6818788.4.0.0.1396", "selected": true,
         "name": "contoso/README.md at main · example/contoso - High memory usage - 930 MB"}
      ]})";
    // File Explorer, Windows 11 24H2 (26200), two tabs of the same folder.
    constexpr const char* kExplorer24H2 = R"({
      "app": "explorer",
      "elements": [
        {"type": 50019, "class": "ListViewItem", "name": "AltTab", "id": "42.67916.4.5", "selected": false},
        {"type": 50019, "class": "ListViewItem", "name": "AltTab", "id": "42.67916.4.10", "selected": true}
      ]})";
}

// ---- Titles and recorded strips --------------------------------------------------------------

TEST(CleanTabTitle, DropsBrowserStates)
{
    EXPECT_EQ(CleanTabTitle(L"Inbox - High memory usage - 930 MB"), L"Inbox");
    EXPECT_EQ(CleanTabTitle(L"Video - Audio playing"), L"Video");
    EXPECT_EQ(CleanTabTitle(L"Song - Audio playing - Memory usage - 1.2 GB"), L"Song");
    EXPECT_EQ(CleanTabTitle(L"A - B - C"), L"A - B - C") << "ordinary dashes stay";
    EXPECT_EQ(CleanTabTitle(L"Report - 2 MB"), L"Report") << "a bare size is a state too";
    EXPECT_EQ(CleanTabTitle(L"Plain"), L"Plain");
}

TEST(RecordedStrips, Edge156)
{
    const auto tabs = TabsFromRecords(RecordsFromJson(*ParseJson(kEdge156).value));
    ASSERT_EQ(tabs.size(), 1u);
    EXPECT_EQ(tabs[0].title, L"contoso/README.md at main · example/contoso");
    EXPECT_EQ(tabs[0].id, L"42.6818788.4.0.0.1396");
    EXPECT_TRUE(tabs[0].selected);
}

TEST(RecordedStrips, Explorer24H2)
{
    const auto tabs = TabsFromRecords(RecordsFromJson(*ParseJson(kExplorer24H2).value));
    ASSERT_EQ(tabs.size(), 2u);
    EXPECT_EQ(tabs[0].title, L"AltTab");
    EXPECT_FALSE(tabs[0].selected);
    EXPECT_TRUE(tabs[1].selected);
    EXPECT_EQ(tabs[1].index, 1);
}

TEST(RecordedStrips, OnlyTabItemsWithAnIdCount)
{
    std::vector<UiaRecord> records = {{kUiaTabItem, L"Tab", L"One", L"1.1", false},
                                      {50000, L"Button", L"Close", L"1.2", false}, // a button
                                      {kUiaTabItem, L"Tab", L"No id", L"", false},
                                      {kUiaTabItem, L"Tab", L"Two", L"1.3", true}};
    const auto tabs                = TabsFromRecords(records);
    ASSERT_EQ(tabs.size(), 2u);
    EXPECT_EQ(tabs[1].title, L"Two");
    EXPECT_EQ(tabs[1].index, 1);
    EXPECT_EQ(RecordsFromJson(RecordsToJson(records)), records) << "recordings round-trip";
}

TEST(TabSources, MatchByExeAndWindowClass)
{
    const auto sources = BuiltInTabSources();
    AltTabPlus::WindowModel::WindowInfo edge;
    edge.exePath   = L"C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe";
    edge.className = L"Chrome_WidgetWin_1";
    AltTabPlus::WindowModel::WindowInfo taskbar;
    taskbar.exePath                            = L"C:\\Windows\\explorer.exe";
    taskbar.className                          = L"Shell_TrayWnd";
    AltTabPlus::WindowModel::WindowInfo folder = taskbar;
    folder.className                           = L"CabinetWClass";
    int edgeMatches = 0, taskbarMatches = 0, folderMatches = 0;
    for (const auto& source : sources)
    {
        edgeMatches += source->AppliesTo(edge) ? 1 : 0;
        taskbarMatches += source->AppliesTo(taskbar) ? 1 : 0;
        folderMatches += source->AppliesTo(folder) ? 1 : 0;
    }
    EXPECT_EQ(edgeMatches, 1);
    EXPECT_EQ(taskbarMatches, 0) << "only folder windows have tabs";
    EXPECT_EQ(folderMatches, 1);
    EXPECT_EQ(sources.front()->Info().id, "edge");
    EXPECT_TRUE(sources.front()->Info().verified);
}

// ---- TabStore: most-recently-used tabs -------------------------------------------------------

TEST(TabStore, RecentTabsAreTheOnesSeenSelectedNewestFirst)
{
    TabStore store;
    const auto now = TabStore::Clock::now();
    const HWND a   = Handle(1);
    // The user used tab 1, then 2, then 3 of window A (each read when A lost the foreground).
    store.Update(a, {Tab(L"1", L"One", 0, true), Tab(L"2", L"Two", 1), Tab(L"3", L"Three", 2)}, true, now);
    store.Update(a, {Tab(L"1", L"One", 0), Tab(L"2", L"Two", 1, true), Tab(L"3", L"Three", 2)}, true, now);
    store.Update(a, {Tab(L"1", L"One", 0), Tab(L"2", L"Two", 1), Tab(L"3", L"Three", 2, true)}, true, now);
    EXPECT_EQ(Ids(store.RecentTabs({a}, 5)), (std::vector<std::wstring>{L"2", L"1"}))
        << "the selected tab is the window itself";
    EXPECT_EQ(Ids(store.RecentTabs({a}, 1)), (std::vector<std::wstring>{L"2"}));
}

TEST(TabStore, ReadingABackgroundWindowDoesntMakeItsTabRecent)
{
    TabStore store;
    const auto now = TabStore::Clock::now();
    store.Update(Handle(1), {Tab(L"1", L"One", 0, true), Tab(L"2", L"Two", 1)}, false, now);
    EXPECT_TRUE(store.RecentTabs({Handle(1)}, 3).empty());
    // …but a changed selection since the last read means the user picked it.
    store.Update(Handle(1), {Tab(L"1", L"One", 0), Tab(L"2", L"Two", 1, true)}, false, now);
    EXPECT_EQ(Ids(store.RecentTabs({Handle(1)}, 3)), (std::vector<std::wstring>{}))
        << "tab 2 is selected (the window); tab 1 was never seen in use";
    EXPECT_EQ(Ids(store.OtherTabs(Handle(1))), (std::vector<std::wstring>{L"1"}));
}

TEST(TabStore, OtherTabsPutUsedOnesFirstThenStripOrder)
{
    TabStore store;
    const auto now = TabStore::Clock::now();
    const HWND a   = Handle(1);
    store.Update(a, {Tab(L"1", L"", 0), Tab(L"2", L"", 1), Tab(L"3", L"", 2, true), Tab(L"4", L"", 3)}, true, now);
    store.Update(a, {Tab(L"1", L"", 0), Tab(L"2", L"", 1), Tab(L"3", L"", 2), Tab(L"4", L"", 3, true)}, true, now);
    EXPECT_EQ(Ids(store.OtherTabs(a)), (std::vector<std::wstring>{L"3", L"1", L"2"}));
    EXPECT_EQ(store.AllTabs(a).size(), 4u);
}

TEST(TabStore, ClosedTabsAndWindowsDisappear)
{
    TabStore store;
    const auto now = TabStore::Clock::now();
    store.Update(Handle(1), {Tab(L"1", L"", 0, true), Tab(L"2", L"", 1)}, true, now);
    store.Update(Handle(1), {Tab(L"2", L"", 0, true)}, true, now);
    EXPECT_TRUE(store.OtherTabs(Handle(1)).empty()) << "tab 1 was closed";
    store.Update(Handle(2), {Tab(L"x", L"", 0, true)}, true, now);
    store.Retain({Handle(2)});
    EXPECT_FALSE(store.Has(Handle(1)));
    EXPECT_TRUE(store.Has(Handle(2)));
}

TEST(TabStore, StaleAfterMaxAge)
{
    TabStore store;
    const auto now = TabStore::Clock::now();
    EXPECT_TRUE(store.Stale(Handle(1), now, 30s)) << "never read";
    store.Clear(Handle(1), now);
    EXPECT_FALSE(store.Stale(Handle(1), now + 10s, 30s));
    EXPECT_TRUE(store.Stale(Handle(1), now + 31s, 30s));
}

// ---- Back-off ---------------------------------------------------------------------------------

TEST(Backoff, ThreeFailuresInARowPauseTheApp)
{
    Backoff backoff(3, 300s);
    const auto now = Backoff::Clock::now();
    EXPECT_FALSE(backoff.Failed(L"edge", now));
    EXPECT_FALSE(backoff.Failed(L"edge", now));
    EXPECT_TRUE(backoff.Allowed(L"edge", now));
    EXPECT_TRUE(backoff.Failed(L"edge", now));
    EXPECT_FALSE(backoff.Allowed(L"edge", now + 299s));
    EXPECT_TRUE(backoff.Allowed(L"chrome", now)) << "per app";
    EXPECT_TRUE(backoff.Allowed(L"edge", now + 300s));
}

TEST(Backoff, ASuccessResetsTheCount)
{
    Backoff backoff(3, 300s);
    const auto now = Backoff::Clock::now();
    backoff.Failed(L"edge", now);
    backoff.Failed(L"edge", now);
    backoff.Succeeded(L"edge");
    EXPECT_FALSE(backoff.Failed(L"edge", now));
    EXPECT_TRUE(backoff.Allowed(L"edge", now));
}

// ---- TabService (the Integrations thread) ------------------------------------------------------

namespace
{
    struct ServiceFixture
    {
        FakeTabSource* fake = nullptr;
        std::unique_ptr<TabService> service;
        std::mutex mutex;
        std::vector<std::pair<HWND, TabReadResult>> results;

        explicit ServiceFixture(TabService::Options options = {})
        {
            auto source = std::make_unique<FakeTabSource>(TabSourceInfo{"fake", L"Fake", {L"fake.exe"}, {}, true});
            fake        = source.get();
            std::vector<std::unique_ptr<ITabSource>> sources;
            sources.push_back(std::move(source));
            service = std::make_unique<TabService>(std::move(sources), options);
            service->Start(
                [this](HWND window, TabReadResult result, bool)
                {
                    std::lock_guard lock(mutex);
                    results.emplace_back(window, std::move(result));
                });
        }
        static AltTabPlus::WindowModel::WindowInfo Window(int n, const wchar_t* exe = L"C:\\fake.exe")
        {
            AltTabPlus::WindowModel::WindowInfo window;
            window.hwnd    = Handle(n);
            window.exePath = exe;
            return window;
        }
    };
}

TEST(TabService, ReadsOffTheCallersThreadAndReportsBack)
{
    ServiceFixture f;
    f.fake->SetTabs(Handle(1), {Tab(L"1", L"One", 0, true)});
    f.service->Read(ServiceFixture::Window(1), true);
    f.service->Read(ServiceFixture::Window(2, L"C:\\other.exe"), true); // no source: ignored
    f.service->Flush();
    std::lock_guard lock(f.mutex);
    ASSERT_EQ(f.results.size(), 1u);
    EXPECT_EQ(f.results[0].first, Handle(1));
    EXPECT_EQ(f.results[0].second.status, TabReadStatus::Ok);
    ASSERT_EQ(f.results[0].second.tabs.size(), 1u);
}

TEST(TabService, AppThatKeepsTimingOutIsSkipped)
{
    ServiceFixture f({.deadline = 150ms, .failuresAllowed = 3, .pause = 300s});
    f.fake->SetResult(TabReadStatus::TimedOut);
    for (int i = 0; i < 5; ++i)
    {
        f.service->Read(ServiceFixture::Window(1), true);
        f.service->Flush();
    }
    EXPECT_EQ(f.fake->Calls().size(), 3u) << "the 4th and 5th reads were skipped";
}

TEST(TabService, ActivateAndCloseGoToTheSource)
{
    ServiceFixture f;
    f.service->Activate(ServiceFixture::Window(1), L"7");
    f.service->Close(ServiceFixture::Window(1), L"8");
    f.service->Flush();
    EXPECT_EQ(f.fake->Calls(), (std::vector<std::string>{"activate 7", "close 8"}));
}

TEST(TabService, StopsCleanly)
{
    ServiceFixture f;
    EXPECT_TRUE(f.service->IsRunning());
    f.service->Stop();
    EXPECT_FALSE(f.service->IsRunning());
    f.service->Read(ServiceFixture::Window(1), true); // after Stop: dropped, no crash
}

TEST(TabService, StatusFollowsTheLastRead)
{
    ServiceFixture f;
    EXPECT_EQ(f.service->Status().at(0).state, TabSourceState::NotReadYet);
    f.fake->SetTabs(Handle(1), {Tab(L"1", L"One", 0, true)});
    f.service->Read(ServiceFixture::Window(1), true);
    f.service->Flush();
    EXPECT_EQ(f.service->Status().at(0).state, TabSourceState::Working);
    f.fake->SetResult(TabReadStatus::TimedOut);
    f.service->Read(ServiceFixture::Window(1), true);
    f.service->Flush();
    const auto status = f.service->Status().at(0);
    EXPECT_EQ(status.state, TabSourceState::Failed);
    EXPECT_EQ(status.lastError, "timed out");
}

TEST(TabService, OlderVersionsThanCheckedArentRead)
{
    wchar_t system[MAX_PATH]{};
    GetSystemDirectoryW(system, MAX_PATH);
    const std::wstring kernel = std::wstring(system) + L"\\kernel32.dll";
    ASSERT_GT(ExeMajorVersion(kernel), 0); // (Windows may report 6 to programs without a Windows 10 manifest)

    auto source = std::make_unique<FakeTabSource>(TabSourceInfo{"old", L"Old", {L"kernel32.dll"}, {}, true, 99});
    auto* fake  = source.get();
    std::vector<std::unique_ptr<ITabSource>> sources;
    sources.push_back(std::move(source));
    TabService service(std::move(sources));
    std::vector<TabReadStatus> results;
    service.Start([&](HWND, TabReadResult result, bool) { results.push_back(result.status); });
    AltTabPlus::WindowModel::WindowInfo window;
    window.hwnd    = Handle(1);
    window.exePath = kernel;
    service.Read(window, true);
    service.Flush();
    EXPECT_TRUE(fake->Calls().empty()) << "not read at all";
    ASSERT_EQ(results.size(), 1u);
    EXPECT_EQ(results[0], TabReadStatus::Unsupported);
    const auto status = service.Status().at(0);
    EXPECT_EQ(status.state, TabSourceState::NeedsNewerVersion);
    EXPECT_GT(status.version, 0);
    service.Stop();
}

// Integration recovery: off for that app until restart, windows carry on.
TEST(TabService, ASourceThatThrowsIsTurnedOff)
{
    ServiceFixture f;
    f.fake->throwOnRead = true;
    f.service->Read(ServiceFixture::Window(1), true);
    f.service->Flush();
    EXPECT_EQ(f.service->Status().at(0).state, TabSourceState::Disabled);
    EXPECT_EQ(f.service->SourceFor(ServiceFixture::Window(1)), nullptr) << "no more reads";
    f.fake->throwOnRead = false;
    f.service->Read(ServiceFixture::Window(1), true);
    f.service->Flush();
    EXPECT_EQ(f.fake->Calls().size(), 1u);
}

TEST(TabService, NonsenseIsTurnedOff)
{
    ServiceFixture f;
    f.fake->SetTabs(Handle(1), {Tab(L"1", L"One", 0, true), Tab(L"1", L"Again", 1)});
    f.service->Read(ServiceFixture::Window(1), true);
    f.service->Flush();
    const auto status = f.service->Status().at(0);
    EXPECT_EQ(status.state, TabSourceState::Disabled);
    EXPECT_EQ(status.lastError, "returned the same tab twice");
}

TEST(TabService, KeepsFailingMeansTurnedOff)
{
    ServiceFixture f({.deadline = 150ms, .failuresAllowed = 1, .pause = 0s});
    f.fake->SetResult(TabReadStatus::TimedOut);
    f.service->Read(ServiceFixture::Window(1), true);
    f.service->Flush();
    EXPECT_EQ(f.service->Status().at(0).state, TabSourceState::Failed) << "one pause: maybe a hiccup";
    f.service->Read(ServiceFixture::Window(1), true);
    f.service->Flush();
    EXPECT_EQ(f.service->Status().at(0).state, TabSourceState::Disabled);
}
