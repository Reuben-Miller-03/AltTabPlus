// Integration tests: the whole engine with a REAL keyboard hook, real windows and real
// activation. They press Alt+Tab with SendInput and change which window is in front, so they
// only run with `--gtest_filter=*Integration*` (unlocked desktop; don't type meanwhile).

#include <gtest/gtest.h>

#include <Windows.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <mutex>
#include <vector>

#include "AltTabPlus.Common/PipeClient.h"
#include "AltTabPlus.Engine/Activator.h"
#include "AltTabPlus.Engine/AutomationServer.h"
#include "AltTabPlus.Engine/EngineCore.h"
#include "AltTabPlus.Settings/Json.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Engine;
using namespace std::chrono_literals;

namespace
{
    constexpr const wchar_t* kClass = L"AltTabPlus.EngineTestWindow";

    HWND CreateTestWindow(const wchar_t* title)
    {
        static bool registered = false;
        if (!registered)
        {
            WNDCLASSEXW windowClass{};
            windowClass.cbSize        = sizeof(windowClass);
            windowClass.lpfnWndProc   = DefWindowProcW;
            windowClass.hInstance     = GetModuleHandleW(nullptr);
            windowClass.lpszClassName = kClass;
            RegisterClassExW(&windowClass);
            registered = true;
        }
        HWND hwnd = CreateWindowExW(0, kClass, title, WS_OVERLAPPEDWINDOW, 100, 100, 400, 300, nullptr, nullptr,
                                    GetModuleHandleW(nullptr), nullptr);
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        return hwnd;
    }

    // Pumps this thread's messages (our test windows live here) until `done` or timeout.
    bool PumpUntil(const std::function<bool()>& done, std::chrono::milliseconds timeout = 3s)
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

    void Pump(std::chrono::milliseconds duration)
    {
        PumpUntil([] { return false; }, duration);
    }

    void SendKey(WORD vk, bool down)
    {
        INPUT input{};
        input.type       = INPUT_KEYBOARD;
        input.ki.wVk     = vk;
        input.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
        SendInput(1, &input, sizeof(INPUT));
    }

    class EngineIntegration : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            EngineCore::Options options;
            options.input.acceptInjectedInput = true;
            options.includeOwnWindows         = true;
            options.switcher.showDelay        = 150ms;
            ASSERT_TRUE(engine.Start(options));

            // A then B in front, so the MRU order starts B, A.
            a = CreateTestWindow(L"AltTabPlus engine test A");
            b = CreateTestWindow(L"AltTabPlus engine test B");
            ASSERT_TRUE(Bring(a));
            ASSERT_TRUE(Bring(b));
            // Let the engine see both activations.
            ASSERT_TRUE(PumpUntil(
                [&]
                {
                    const auto& entries = engine.Latest()->entries;
                    (void)entries;
                    return GetForegroundWindow() == b;
                }));
            Pump(200ms);
        }

        void TearDown() override
        {
            for (WORD vk : {static_cast<WORD>(VK_TAB), static_cast<WORD>(VK_MENU), static_cast<WORD>(VK_LMENU),
                            static_cast<WORD>(VK_CONTROL), static_cast<WORD>(VK_SHIFT)})
            {
                SendKey(vk, false);
            }
            Pump(100ms);
            engine.Stop();
            DestroyWindow(a);
            DestroyWindow(b);
        }

        bool Bring(HWND hwnd)
        {
            Win32ActivationApi api;
            Activate(api, hwnd);
            return PumpUntil([&] { return GetForegroundWindow() == hwnd; });
        }

        bool WaitForState(SwitcherState state)
        {
            return PumpUntil([&] { return engine.Latest()->state == state; });
        }

        EngineCore engine;
        HWND a = nullptr;
        HWND b = nullptr;
    };
}

TEST_F(EngineIntegration, QuickAltTabSwitchesToThePreviousWindow)
{
    SendKey(VK_MENU, true);
    SendKey(VK_TAB, true);
    SendKey(VK_TAB, false);
    SendKey(VK_MENU, false);
    EXPECT_TRUE(PumpUntil([&] { return GetForegroundWindow() == a; })) << "quick-switch back to A";
    EXPECT_EQ(engine.Latest()->state, SwitcherState::Idle);
}

TEST_F(EngineIntegration, HoldingAltShowsTheSwitcherThenReleaseSwitches)
{
    SendKey(VK_MENU, true);
    SendKey(VK_TAB, true);
    SendKey(VK_TAB, false);
    ASSERT_TRUE(WaitForState(SwitcherState::Visible)) << "overlay state after the show delay";
    const auto snapshot = engine.Latest();
    ASSERT_NE(snapshot->Selected(), nullptr);
    EXPECT_EQ(snapshot->Selected()->window.hwnd, a);
    EXPECT_EQ(snapshot->entries.front().window.hwnd, b);

    SendKey(VK_MENU, false);
    EXPECT_TRUE(PumpUntil([&] { return GetForegroundWindow() == a; }));
    EXPECT_TRUE(WaitForState(SwitcherState::Idle));
}

TEST_F(EngineIntegration, EscapeCancels)
{
    SendKey(VK_MENU, true);
    SendKey(VK_TAB, true);
    SendKey(VK_TAB, false);
    ASSERT_TRUE(WaitForState(SwitcherState::Visible));
    SendKey(VK_ESCAPE, true);
    SendKey(VK_ESCAPE, false);
    ASSERT_TRUE(WaitForState(SwitcherState::Idle));
    SendKey(VK_MENU, false);
    Pump(200ms);
    EXPECT_EQ(GetForegroundWindow(), b) << "still on B";
}

TEST_F(EngineIntegration, SwitchingToAMinimisedWindowRestoresIt)
{
    SendKey(VK_MENU, true);
    SendKey(VK_TAB, true);
    SendKey(VK_TAB, false);
    ASSERT_TRUE(WaitForState(SwitcherState::Visible));
    SendKey(VK_CONTROL, true); // Ctrl+M minimises the selection (A)
    SendKey('M', true);
    SendKey('M', false);
    SendKey(VK_CONTROL, false);
    ASSERT_TRUE(PumpUntil([&] { return IsIconic(a) != FALSE; })) << "A minimised";
    SendKey(VK_MENU, false);
    EXPECT_TRUE(PumpUntil([&] { return GetForegroundWindow() == a && !IsIconic(a); })) << "restored and active";
}

TEST_F(EngineIntegration, PostedCommandsDriveTheSwitcher)
{
    ASSERT_TRUE(engine.PostCommand("switcher.openSticky"));
    ASSERT_TRUE(PumpUntil([&] { return engine.Latest()->state != SwitcherState::Idle; }));
    EXPECT_TRUE(engine.Latest()->sticky);
    ASSERT_TRUE(engine.PostCommand("switcher.activate"));
    EXPECT_TRUE(PumpUntil([&] { return GetForegroundWindow() == a; }));
    EXPECT_FALSE(engine.PostCommand("no.such.command"));
}

TEST_F(EngineIntegration, PauseHandsAltTabBackAndResumeRestoresIt)
{
    ASSERT_TRUE(engine.Pause());
    EXPECT_TRUE(engine.IsPaused());
    ASSERT_TRUE(engine.Resume());
    EXPECT_FALSE(engine.IsPaused());
}

TEST_F(EngineIntegration, OnlyOneEngineAtATime)
{
    EngineCore second;
    EXPECT_FALSE(second.Start({}));
}

// The layout designer's "Your windows": the windows the switcher would list, most recent first.
TEST_F(EngineIntegration, CurrentEntriesListsTheWindowsInMruOrder)
{
    auto future = engine.CurrentEntries();
    ASSERT_TRUE(PumpUntil([&] { return future.wait_for(0ms) == std::future_status::ready; }));
    const auto entries = future.get();
    const auto at      = [&](HWND hwnd)
    {
        for (std::size_t i = 0; i < entries.size(); ++i)
        {
            if (entries[i].window.hwnd == hwnd)
                return static_cast<int>(i);
        }
        return -1;
    };
    ASSERT_GE(at(a), 0);
    ASSERT_GE(at(b), 0);
    EXPECT_LT(at(b), at(a));
    EXPECT_EQ(entries[static_cast<std::size_t>(at(b))].window.title, L"AltTabPlus engine test B");
}

// Last-frame previews: the engine asks for a picture of the window the user leaves and of a
// window starting to minimise, and lets it go when the window closes.
TEST_F(EngineIntegration, AsksForPicturesOfWindowsTheUserLeavesOrMinimises)
{
    std::mutex mutex;
    std::vector<std::pair<HWND, EngineCore::PictureEvent>> events;
    engine.SetPictureHandler(
        [&](HWND hwnd, EngineCore::PictureEvent event)
        {
            std::lock_guard lock(mutex);
            events.emplace_back(hwnd, event);
        });
    const auto saw = [&](HWND hwnd, EngineCore::PictureEvent event)
    {
        std::lock_guard lock(mutex);
        return std::find(events.begin(), events.end(), std::make_pair(hwnd, event)) != events.end();
    };

    ASSERT_TRUE(Bring(a));
    EXPECT_TRUE(PumpUntil([&] { return saw(b, EngineCore::PictureEvent::Keep); })) << "B was left";

    ShowWindow(b, SW_MINIMIZE); // B isn't in front: only the minimise can ask for its picture
    {
        std::lock_guard lock(mutex);
        events.clear();
    }
    ShowWindow(b, SW_RESTORE);
    Pump(100ms);
    ShowWindow(a, SW_MINIMIZE);
    EXPECT_TRUE(PumpUntil([&] { return saw(a, EngineCore::PictureEvent::Keep); })) << "A started minimising";

    HWND c = CreateTestWindow(L"AltTabPlus engine test C");
    ASSERT_TRUE(Bring(c));
    Pump(100ms);
    DestroyWindow(c);
    EXPECT_TRUE(PumpUntil([&] { return saw(c, EngineCore::PictureEvent::Forget); })) << "C closed";
    engine.SetPictureHandler(nullptr);
}

// The automation API on the real engine: windows, activation, commands,
// events and a plugin action run through its command. Requests go out on another thread while
// this one pumps, since the test windows live here.
TEST_F(EngineIntegration, AutomationDrivesTheEngineAndRunsPluginActions)
{
    using AltTabPlus::Settings::Json;
    AutomationServer::Options options;
    options.names = MakeAutomationNames(L"EngineTest." + std::to_wstring(GetCurrentProcessId()));
    EngineAutomation automation(engine, options);
    ASSERT_TRUE(automation.Start());

    AltTabPlus::Common::PipeClient client;
    ASSERT_TRUE(client.Connect(options.names.pipe));
    int nextId = 0;
    std::vector<Json> events; // events that arrived while waiting for a response
    const auto ask = [&](const std::string& method, Json params) -> Json
    {
        const int id = ++nextId;
        auto future  = std::async(std::launch::async,
                                  [&, id, request = Json{{"id", id}, {"method", method}, {"params", params}}.dump()]
                                  {
                                     if (!client.Write(request))
                                         return Json();
                                     for (;;)
                                     {
                                         std::string text;
                                         if (!client.Read(text, 5s))
                                             return Json();
                                         auto message = Json::parse(text);
                                         if (message.contains("event"))
                                             events.push_back(std::move(message));
                                         else if (message.value("id", 0) == id)
                                             return message;
                                     }
                                  });
        PumpUntil([&] { return future.wait_for(0ms) == std::future_status::ready; }, 8s);
        return future.get();
    };
    const auto next = [&]() -> Json
    {
        if (!events.empty())
        {
            Json event = events.front();
            events.erase(events.begin());
            return event;
        }
        auto future = std::async(std::launch::async,
                                 [&]
                                 {
                                     std::string text;
                                     return client.Read(text, 5s) ? Json::parse(text) : Json();
                                 });
        PumpUntil([&] { return future.wait_for(0ms) == std::future_status::ready; }, 8s);
        return future.get();
    };
    const auto handle = [](HWND hwnd) { return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(hwnd)); };

    const auto windows = ask("windows.list", Json::object());
    ASSERT_TRUE(windows.contains("result")) << windows.dump();
    bool listedA = false;
    for (const auto& window : windows["result"])
        listedA = listedA || (window["hwnd"] == handle(a) && window["title"] == "AltTabPlus engine test A");
    EXPECT_TRUE(listedA) << windows.dump();

    ASSERT_FALSE(ask("events.subscribe", {{"events", {"foreground"}}}).contains("error"));
    EXPECT_EQ(ask("windows.activate", {{"hwnd", handle(a)}})["result"]["ok"], true);
    EXPECT_TRUE(PumpUntil([&] { return GetForegroundWindow() == a; }));
    const auto foreground = next();
    EXPECT_EQ(foreground["event"], "foreground");
    EXPECT_EQ(foreground["window"]["hwnd"], handle(a));
    EXPECT_EQ(ask("windows.activate", {{"hwnd", handle(GetDesktopWindow())}})["error"]["code"], "notFound");

    ASSERT_FALSE(ask("hello", {{"plugin", "test"}}).contains("error"));
    EXPECT_EQ(ask("actions.register", {{"action", "ping"}, {"name", "Ping"}})["result"]["command"],
              "plugin.run:test.ping");
    // The engine registers the command on its thread; then running it reaches the plugin.
    ASSERT_TRUE(PumpUntil([&] { return engine.Commands().Find("plugin.run:test.ping").has_value(); }));
    EXPECT_EQ(ask("commands.run", {{"command", "plugin.run:test.ping"}})["result"]["ok"], true);
    const auto action = next();
    EXPECT_EQ(action["event"], "action");
    EXPECT_EQ(action["action"], "ping");
    EXPECT_EQ(action["window"]["hwnd"], handle(a));

    client.Close();
    automation.Stop();
}

// ---- Reloading without a restart (no key presses) -----------------------------------------------

namespace
{
    class EngineReloadIntegration : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            Write(L"themes", R"({"basedOn": "no-such-theme"})");
            Write(L"keymaps", R"({"basedOn": "windows", "bindings": [{"keys": "Alt+Q", "command": "no.such"}]})");
            std::ofstream(folder.Path() / "rules.json") << "[]";
            options.customizationFolder = folder.Path();
            options.themeName           = "mine";
            options.keymapName          = "mine";
            options.includeOwnWindows   = true;
            ASSERT_TRUE(engine.Start(options));
            window = CreateTestWindow(L"");
        }
        void TearDown() override
        {
            engine.Stop();
            DestroyWindow(window);
        }

        void Write(const wchar_t* kind, const char* text)
        {
            std::filesystem::create_directories(folder.Path() / kind);
            std::ofstream(folder.Path() / kind / "mine.json") << text;
        }

        AltTabPlus::Settings::Json Report()
        {
            auto future = std::async(std::launch::async, [this] { return engine.DiagnosticsJson(); });
            PumpUntil([&] { return future.wait_for(0ms) == std::future_status::ready; });
            return future.get();
        }

        bool Lists(HWND hwnd)
        {
            // The engine reads our own window's title through its messages, so keep handling them.
            auto future = engine.CurrentEntries();
            if (!PumpUntil([&] { return future.wait_for(0ms) == std::future_status::ready; }))
                return false;
            const auto entries = future.get();
            return std::any_of(entries.begin(), entries.end(), [&](const auto& e) { return e.window.hwnd == hwnd; });
        }

        AltTabPlus::Tests::TempDirectory folder;
        EngineCore::Options options;
        EngineCore engine;
        HWND window = nullptr;
    };
}

TEST_F(EngineReloadIntegration, DiagnosticsForgetProblemsThatWereFixed)
{
    auto report = Report();
    EXPECT_FALSE(report["appearance"]["issues"].empty());
    EXPECT_FALSE(report["keymap"]["problems"].empty()) << report.dump(2);

    Write(L"themes", R"({"basedOn": "dark"})");
    Write(L"keymaps", R"({"basedOn": "windows"})");
    std::ofstream(folder.Path() / "rules.json") << R"({"rules": []})";
    engine.ReloadAppearance("grid", "mine", std::nullopt);
    engine.ReloadKeymap("mine");
    engine.ReloadRules();
    report = Report();
    EXPECT_TRUE(report["appearance"]["issues"].empty()) << report.dump(2);
    EXPECT_TRUE(report["keymap"]["problems"].empty()) << report.dump(2);

    // And a problem made later shows up.
    Write(L"themes", R"({"basedOn": "no-such-theme"})");
    engine.ReloadAppearance("grid", "mine", std::nullopt);
    EXPECT_FALSE(Report()["appearance"]["issues"].empty());
}

TEST_F(EngineReloadIntegration, UntitledWindowsAreListedAsSoonAsTheSettingIsOn)
{
    Pump(200ms);
    EXPECT_FALSE(Lists(window));
    options.eligibility.includeUntitled = true;
    engine.SetBehaviour(options);
    EXPECT_TRUE(Lists(window));
    options.eligibility.includeUntitled = false;
    engine.SetBehaviour(options);
    EXPECT_FALSE(Lists(window));
}
