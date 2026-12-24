// TabsIntegration: the real UI Automation path against the
// TabFixture app (a Win32 window with a tab control), and a read-only check of Edge when it's
// running. Skipped unless integration tests are asked for.
#include <gtest/gtest.h>

#include <Windows.h>
#include <CommCtrl.h>

#include <chrono>
#include <filesystem>
#include <future>
#include <mutex>
#include <thread>

#include "AltTabPlus.Integrations/TabService.h"
#include "AltTabPlus.Integrations/UiaTabSource.h"

using namespace AltTabPlus::Integrations;
using namespace std::chrono_literals;

namespace
{
    std::filesystem::path ExeFolder()
    {
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        return std::filesystem::path(path).parent_path();
    }

    AltTabPlus::WindowModel::WindowInfo InfoFor(HWND window)
    {
        AltTabPlus::WindowModel::WindowInfo info;
        info.hwnd = window;
        wchar_t name[256]{};
        GetClassNameW(window, name, 256);
        info.className = name;
        DWORD pid      = 0;
        GetWindowThreadProcessId(window, &pid);
        if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid))
        {
            wchar_t exe[MAX_PATH]{};
            DWORD size = MAX_PATH;
            if (QueryFullProcessImageNameW(process, 0, exe, &size))
                info.exePath = exe;
            CloseHandle(process);
        }
        return info;
    }

    // A TabService reading through `source`, with results collected for the test.
    struct Reader
    {
        TabService service;
        std::mutex mutex;
        std::promise<TabReadResult> next;

        explicit Reader(std::unique_ptr<ITabSource> source) : service(Sources(std::move(source)), {.deadline = 2000ms})
        {
            service.Start(
                [this](HWND, TabReadResult result, bool)
                {
                    std::lock_guard lock(mutex);
                    next.set_value(std::move(result));
                });
        }
        static std::vector<std::unique_ptr<ITabSource>> Sources(std::unique_ptr<ITabSource> source)
        {
            std::vector<std::unique_ptr<ITabSource>> sources;
            sources.push_back(std::move(source));
            return sources;
        }
        TabReadResult Read(const AltTabPlus::WindowModel::WindowInfo& window)
        {
            std::future<TabReadResult> result;
            {
                std::lock_guard lock(mutex);
                next   = {};
                result = next.get_future();
            }
            service.Read(window, true);
            EXPECT_EQ(result.wait_for(5s), std::future_status::ready);
            return result.get();
        }
    };

    class TabsIntegration : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            const auto fixture = ExeFolder() / L"TabFixture.exe";
            if (!std::filesystem::exists(fixture))
                GTEST_SKIP() << "TabFixture.exe wasn't built";
            std::wstring commandLine = L"\"" + fixture.wstring() + L"\" 5";
            STARTUPINFOW startup{sizeof(startup)};
            ASSERT_TRUE(CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                                       &startup, &m_process));
            WaitForInputIdle(m_process.hProcess, 5000);
            for (int i = 0; i < 100 && !m_window; ++i)
            {
                m_window = FindWindowW(L"AltTabPlusTabFixture", nullptr);
                if (!m_window)
                    std::this_thread::sleep_for(50ms);
            }
            ASSERT_NE(m_window, nullptr);
            m_tabs = FindWindowExW(m_window, nullptr, WC_TABCONTROLW, nullptr);
            ASSERT_NE(m_tabs, nullptr);
        }

        void TearDown() override
        {
            if (m_window)
                PostMessageW(m_window, WM_CLOSE, 0, 0);
            if (m_process.hProcess)
            {
                if (WaitForSingleObject(m_process.hProcess, 5000) != WAIT_OBJECT_0)
                    TerminateProcess(m_process.hProcess, 1);
                CloseHandle(m_process.hProcess);
                CloseHandle(m_process.hThread);
            }
        }

        static std::unique_ptr<ITabSource> FixtureSource()
        {
            return GenericTabSource({"fixture", L"TabFixture", {L"tabfixture.exe"}, {L"AltTabPlusTabFixture"}, true});
        }

        PROCESS_INFORMATION m_process{};
        HWND m_window = nullptr;
        HWND m_tabs   = nullptr;
    };
}

TEST_F(TabsIntegration, ReadsTheFixturesTabs)
{
    Reader reader(FixtureSource());
    const auto info = InfoFor(m_window);
    ASSERT_NE(reader.service.SourceFor(info), nullptr);
    const auto result = reader.Read(info);
    ASSERT_EQ(result.status, TabReadStatus::Ok) << result.error;
    ASSERT_EQ(result.tabs.size(), 5u);
    EXPECT_EQ(result.tabs[0].title, L"Tab 1");
    EXPECT_EQ(result.tabs[4].title, L"Tab 5");
    EXPECT_TRUE(result.tabs[0].selected);
    EXPECT_FALSE(result.tabs[2].selected);
    EXPECT_FALSE(result.tabs[2].id.empty());
}

TEST_F(TabsIntegration, SelectsATab)
{
    Reader reader(FixtureSource());
    const auto info  = InfoFor(m_window);
    const auto first = reader.Read(info);
    ASSERT_EQ(first.tabs.size(), 5u);
    reader.service.Activate(info, first.tabs[2].id);
    reader.service.Flush();
    EXPECT_EQ(SendMessageW(m_tabs, TCM_GETCURSEL, 0, 0), 2) << "Tab 3 is selected in the app";
    const auto again = reader.Read(info);
    ASSERT_EQ(again.tabs.size(), 5u);
    EXPECT_TRUE(again.tabs[2].selected);
    EXPECT_EQ(again.tabs[2].id, first.tabs[2].id) << "ids are stable";
}

// Read-only: lists the tabs of an Edge window if one is open (nothing is clicked or changed).
TEST(TabsIntegrationEdge, ReadsAnOpenEdgeWindow)
{
    HWND edge = nullptr;
    for (HWND window = GetTopWindow(nullptr); window && !edge; window = GetWindow(window, GW_HWNDNEXT))
    {
        if (!IsWindowVisible(window))
            continue;
        const auto info = InfoFor(window);
        if (info.className == L"Chrome_WidgetWin_1" && ExeName(info.exePath) == L"msedge.exe" &&
            GetWindowTextLengthW(window) > 0)
            edge = window;
    }
    if (!edge)
        GTEST_SKIP() << "Edge isn't open";
    auto sources = BuiltInTabSources();
    Reader reader(std::move(sources.front())); // Edge
    const auto start  = std::chrono::steady_clock::now();
    const auto result = reader.Read(InfoFor(edge));
    const auto took   = std::chrono::steady_clock::now() - start;
    ASSERT_EQ(result.status, TabReadStatus::Ok) << result.error;
    EXPECT_FALSE(result.tabs.empty());
    EXPECT_LT(took, 1s);
    std::printf("Edge: %zu tab(s) in %lld ms\n", result.tabs.size(),
                static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(took).count()));
}
