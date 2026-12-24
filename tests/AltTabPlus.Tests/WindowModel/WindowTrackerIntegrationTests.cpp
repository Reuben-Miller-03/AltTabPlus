// Integration tests: real windows, real Win32WindowSystem and real WinEvent hooks.
// They create small offscreen windows (which may flash on the taskbar), so they only run with
// `--gtest_filter=WindowTrackerIntegration.*`.

#include <gtest/gtest.h>

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "AltTabPlus.WindowModel/Eligibility.h"
#include "AltTabPlus.WindowModel/Icons.h"
#include "AltTabPlus.WindowModel/WinEventSource.h"
#include "AltTabPlus.WindowModel/Win32WindowSystem.h"
#include "AltTabPlus.WindowModel/WindowTracker.h"

using namespace AltTabPlus::WindowModel;
using namespace std::chrono_literals;

namespace
{
    constexpr const wchar_t* kClass = L"AltTabPlus.IntegrationTestWindow";

    void RegisterTestClass()
    {
        static bool registered = false;
        if (!registered)
        {
            WNDCLASSEXW windowClass{};
            windowClass.cbSize        = sizeof(windowClass);
            windowClass.lpfnWndProc   = DefWindowProcW;
            windowClass.hInstance     = GetModuleHandleW(nullptr);
            windowClass.lpszClassName = kClass;
            windowClass.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
            RegisterClassExW(&windowClass);
            registered = true;
        }
    }

    // Creates a visible but offscreen top-level window without activating it.
    HWND CreateTestWindow(const wchar_t* title, DWORD exStyle = 0, HWND owner = nullptr)
    {
        RegisterTestClass();
        HWND hwnd = CreateWindowExW(exStyle, kClass, title, WS_OVERLAPPEDWINDOW, -20000, -20000, 300, 200, owner,
                                    nullptr, GetModuleHandleW(nullptr), nullptr);
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        return hwnd;
    }

    // Pumps this thread's messages (WinEvent callbacks arrive here) until `done` or timeout.
    bool PumpUntil(const std::function<bool()>& done, std::chrono::milliseconds timeout = 2s)
    {
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        while (std::chrono::steady_clock::now() < deadline)
        {
            MSG msg;
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            if (done())
            {
                return true;
            }
            Sleep(5);
        }
        return done();
    }

    class WindowTrackerIntegration : public ::testing::Test
    {
    protected:
        void TearDown() override
        {
            events.Stop();
            for (HWND hwnd : created)
            {
                if (IsWindow(hwnd))
                {
                    DestroyWindow(hwnd);
                }
            }
        }

        HWND Create(const wchar_t* title, DWORD exStyle = 0, HWND owner = nullptr)
        {
            HWND hwnd = CreateTestWindow(title, exStyle, owner);
            created.push_back(hwnd);
            return hwnd;
        }

        void StartLive()
        {
            tracker.Rescan();
            ASSERT_TRUE(events.Start([this](WindowEvent e, HWND h) { tracker.OnEvent(e, h); },
                                     /*includeOwnProcess*/ true));
        }

        Win32WindowSystem system;
        WindowTracker tracker{system, {}}; // ownProcessId 0: our test windows count
        WinEventSource events;
        std::vector<HWND> created;
    };
}

TEST_F(WindowTrackerIntegration, ScanFindsARealWindowWithDetails)
{
    const HWND hwnd = Create(L"AltTabPlus test: scan");
    tracker.Rescan();
    const WindowInfo* info = tracker.Find(hwnd);
    ASSERT_NE(info, nullptr);
    EXPECT_EQ(info->title, L"AltTabPlus test: scan");
    EXPECT_EQ(info->className, kClass);
    EXPECT_EQ(info->processId, GetCurrentProcessId());
    EXPECT_EQ(info->processName, L"AltTabPlus.Tests.exe");
    EXPECT_NE(info->monitor, nullptr);
    EXPECT_FALSE(info->uwp);
}

TEST_F(WindowTrackerIntegration, ScanSkipsToolAndOwnedWindows)
{
    const HWND main   = Create(L"AltTabPlus test: main");
    const HWND tool   = Create(L"AltTabPlus test: tool", WS_EX_TOOLWINDOW);
    const HWND dialog = Create(L"AltTabPlus test: dialog", 0, main);
    tracker.Rescan();
    EXPECT_NE(tracker.Find(main), nullptr);
    EXPECT_EQ(tracker.Find(tool), nullptr);
    EXPECT_EQ(tracker.Find(dialog), nullptr);
    EXPECT_EQ(CheckEligibility(system, dialog, {}), Eligibility::OwnedByVisibleWindow);
}

TEST_F(WindowTrackerIntegration, LiveEventsAddRetitleMinimiseAndRemove)
{
    StartLive();
    const HWND hwnd = Create(L"AltTabPlus test: live");
    ASSERT_TRUE(PumpUntil([&] { return tracker.Find(hwnd) != nullptr; })) << "show event";

    SetWindowTextW(hwnd, L"AltTabPlus test: renamed");
    // Titles aren't followed by events (too noisy); a snapshot reads them fresh.
    const auto snapshot = tracker.Snapshot();
    const auto renamed =
        std::find_if(snapshot.begin(), snapshot.end(), [&](const WindowInfo& w) { return w.hwnd == hwnd; });
    ASSERT_NE(renamed, snapshot.end());
    EXPECT_EQ(renamed->title, L"AltTabPlus test: renamed") << "fresh title in the snapshot";

    ShowWindow(hwnd, SW_SHOWMINNOACTIVE);
    ASSERT_TRUE(PumpUntil([&] { return tracker.Find(hwnd)->state == WindowState::Minimized; })) << "minimise event";

    DestroyWindow(hwnd);
    EXPECT_TRUE(PumpUntil([&] { return tracker.Find(hwnd) == nullptr; })) << "destroy event";
}

TEST_F(WindowTrackerIntegration, HidingRemovesAndShowingRestores)
{
    StartLive();
    const HWND hwnd = Create(L"AltTabPlus test: hide");
    ASSERT_TRUE(PumpUntil([&] { return tracker.Find(hwnd) != nullptr; }));
    ShowWindow(hwnd, SW_HIDE);
    ASSERT_TRUE(PumpUntil([&] { return tracker.Find(hwnd) == nullptr; }));
    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    EXPECT_TRUE(PumpUntil([&] { return tracker.Find(hwnd) != nullptr; }));
}

TEST_F(WindowTrackerIntegration, RealDesktopScanIsSane)
{
    WindowTracker desktop(system, {{GetCurrentProcessId()}, {}});
    desktop.Rescan();
    for (const auto& info : desktop.Snapshot())
    {
        EXPECT_FALSE(info.title.empty());
        EXPECT_NE(info.className, L"Progman");
        EXPECT_NE(info.className, L"Shell_TrayWnd");
        EXPECT_EQ(CheckEligibility(system, info.hwnd, {GetCurrentProcessId()}), Eligibility::Eligible);
    }
}

TEST_F(WindowTrackerIntegration, IconLoadsForARealWindow)
{
    const HWND hwnd = Create(L"AltTabPlus test: icon");
    tracker.Rescan();
    ASSERT_NE(tracker.Find(hwnd), nullptr);
    IconCache cache;
    const auto icon = GetOrLoadIcon(cache, *tracker.Find(hwnd), 32);
    ASSERT_NE(icon, nullptr);
    EXPECT_FALSE(icon->image.Empty());
    EXPECT_EQ(cache.Size(), 1u);
    EXPECT_EQ(GetOrLoadIcon(cache, *tracker.Find(hwnd), 32), icon) << "second call comes from the cache";
}

// The settings window belongs to this process: the engine must never wait for a busy UI thread.
TEST_F(WindowTrackerIntegration, ReadsTheTitleOfAWindowOfThisProcessThatIsBusy)
{
    const HWND hwnd = CreateTestWindow(L"Busy window");
    std::wstring title;
    std::atomic<bool> read{false};
    std::thread engine(
        [&]
        {
            Win32WindowSystem system;
            title = system.Title(hwnd);
            read  = true;
        });
    // This thread owns the window and handles no messages meanwhile.
    for (int i = 0; i < 100 && !read; ++i)
        std::this_thread::sleep_for(10ms);
    EXPECT_TRUE(read) << "it waited for this thread";
    PumpUntil([&] { return read.load(); }); // lets it finish either way
    engine.join();
    EXPECT_EQ(title, L"Busy window");
    DestroyWindow(hwnd);
}
