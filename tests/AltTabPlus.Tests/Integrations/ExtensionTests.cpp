#include <gtest/gtest.h>

#include <Windows.h>

#include <wincrypt.h>

#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <future>
#include <mutex>
#include <thread>
#include <vector>

#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Integrations/BrowserHost.h"
#include "AltTabPlus.Integrations/ExtensionBridge.h"
#include "AltTabPlus.Integrations/ExtensionProtocol.h"
#include "AltTabPlus.Integrations/NativeMessaging.h"
#include "AltTabPlus.Settings/Json.h"
#include "TestHelpers.h"

#pragma comment(lib, "crypt32.lib")

using namespace AltTabPlus::Integrations;
using namespace std::chrono_literals;
using AltTabPlus::Settings::ParseJson;

namespace
{
    HWND Handle(int n)
    {
        return reinterpret_cast<HWND>(static_cast<std::uintptr_t>(n));
    }

    std::filesystem::path RepoRoot()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path();
    }

    BrowserWindow Window(std::int64_t id, std::wstring activeTitle, int left = 0, int top = 0, int width = 800,
                         int height = 600)
    {
        BrowserWindow window;
        window.id     = id;
        window.left   = left;
        window.top    = top;
        window.width  = width;
        window.height = height;
        window.tabs   = {{id * 10, 0, activeTitle, true}};
        return window;
    }

    WindowCandidate Candidate(int hwnd, std::wstring title, RECT frame = {0, 0, 800, 600}, double scale = 1.0)
    {
        return {Handle(hwnd), std::move(title), frame, scale, false};
    }
}

// ---- Native messaging framing -------------------------------------------------------------

TEST(NativeMessaging, FramesWithANativeLengthPrefix)
{
    const std::string framed = FrameNativeMessage("{\"a\":1}");
    ASSERT_EQ(framed.size(), 4u + 7u);
    EXPECT_EQ(framed[0], 7);
    EXPECT_EQ(framed[1], 0);
    EXPECT_EQ(framed.substr(4), "{\"a\":1}");
}

TEST(NativeMessaging, ReaderSplitsAStreamInAnyChunks)
{
    const std::string stream = FrameNativeMessage("one") + FrameNativeMessage("") + FrameNativeMessage("three");
    for (std::size_t chunk : {1u, 2u, 5u, 100u})
    {
        NativeMessageReader reader;
        std::vector<std::string> messages;
        for (std::size_t i = 0; i < stream.size(); i += chunk)
        {
            reader.Append(stream.data() + i, std::min(chunk, stream.size() - i));
            while (auto message = reader.Next())
                messages.push_back(*message);
        }
        EXPECT_EQ(messages, (std::vector<std::string>{"one", "", "three"})) << "chunk " << chunk;
        EXPECT_FALSE(reader.Broken());
    }
}

TEST(NativeMessaging, ReaderStopsAtAMessageOverTheCap)
{
    NativeMessageReader reader(16);
    const std::string stream = FrameNativeMessage(std::string(17, 'x')) + FrameNativeMessage("after");
    reader.Append(stream.data(), stream.size());
    EXPECT_FALSE(reader.Next());
    EXPECT_TRUE(reader.Broken());
    reader.Append("more", 4);
    EXPECT_FALSE(reader.Next());
}

TEST(NativeMessaging, FindsTheBrowserBehindTheShell)
{
    // Chromium starts hosts through cmd.exe; Firefox starts them directly.
    const std::vector<ProcessEntry> chromium = {
        {4, 0, L"System"}, {100, 4, L"msedge.exe"}, {200, 100, L"cmd.exe"}, {300, 200, L"AltTabPlus.TabHost.exe"}};
    EXPECT_EQ(FindBrowserProcess(chromium, 300), 100u);
    const std::vector<ProcessEntry> firefox = {{100, 4, L"firefox.exe"}, {300, 100, L"AltTabPlus.TabHost.exe"}};
    EXPECT_EQ(FindBrowserProcess(firefox, 300), 100u);
    EXPECT_EQ(FindBrowserProcess(firefox, 999), 0u); // unknown host
    const std::vector<ProcessEntry> loop = {{200, 300, L"CMD.EXE"}, {300, 200, L"AltTabPlus.TabHost.exe"}};
    EXPECT_EQ(FindBrowserProcess(loop, 300), 0u); // a parent cycle (reused ids) ends the walk
}

TEST(NativeMessaging, HelloIsValidJsonWhateverTheNames)
{
    const std::string hello = HostHelloMessage(42, L"m\"s\\edge\u00e9.exe", L"chrome-extension://abc/\n");
    const auto parsed       = ParseJson(hello);
    ASSERT_TRUE(parsed) << parsed.error;
    EXPECT_EQ((*parsed.value)["browserPid"], 42);
    EXPECT_EQ((*parsed.value)["browserExe"], "m\"s\\edge\xC3\xA9.exe");
    EXPECT_EQ((*parsed.value)["origin"], "chrome-extension://abc/\n");
    const auto message = ParseExtensionMessage(hello);
    EXPECT_EQ(message.kind, ExtensionMessage::Kind::Hello);
    EXPECT_EQ(message.browserPid, 42u);
}

TEST(NativeMessaging, BridgeNamesAreScopedToTheSession)
{
    const auto names = MakeBridgeNames(L"3");
    EXPECT_EQ(names.pipe, L"\\\\.\\pipe\\AltTabPlus.Tabs.3");
    EXPECT_EQ(names.ready, L"Local\\AltTabPlus.Tabs.Ready.3");
}

// ---- What the extension sends -------------------------------------------------------------

TEST(ExtensionProtocol, ParsesTheState)
{
    const auto message = ParseExtensionMessage(R"({"type":"state","windows":[
        {"id":1,"focused":true,"minimized":false,"left":10,"top":20,"width":800,"height":600,"tabs":[
            {"id":6,"index":1,"title":"Mail","active":false},
            {"id":5,"index":0,"title":"Docs \u00e9","active":true}]},
        {"id":2,"minimized":true,"tabs":[]}]})");
    ASSERT_EQ(message.kind, ExtensionMessage::Kind::State) << message.error;
    ASSERT_EQ(message.windows.size(), 2u);
    const auto& first = message.windows[0];
    EXPECT_TRUE(first.focused);
    EXPECT_EQ(first.left, 10);
    EXPECT_EQ(first.width, 800);
    ASSERT_EQ(first.tabs.size(), 2u);
    EXPECT_EQ(first.tabs[0].id, 5); // sorted by strip position
    EXPECT_EQ(first.tabs[0].title, L"Docs \u00e9");
    EXPECT_EQ(first.ActiveTitle(), L"Docs \u00e9");
    EXPECT_TRUE(message.windows[1].minimized);
}

TEST(ExtensionProtocol, IgnoresNonsenseAndCapsSizes)
{
    EXPECT_EQ(ParseExtensionMessage("not json").kind, ExtensionMessage::Kind::Invalid);
    EXPECT_EQ(ParseExtensionMessage("[1,2]").kind, ExtensionMessage::Kind::Invalid);
    EXPECT_EQ(ParseExtensionMessage(R"({"type":"navigate"})").kind, ExtensionMessage::Kind::Invalid);

    // Wrong types, missing ids and duplicate tabs are skipped; titles are capped.
    const std::string longTitle(5000, 'x');
    const auto message = ParseExtensionMessage(R"({"type":"state","windows":[
        "window", {"focused":true}, {"id":"3"},
        {"id":4,"left":"far","width":1e300,"tabs":[{"id":1,"title":")" +
                                               longTitle + R"("},{"id":1,"title":"again"},{"title":"no id"},7]}]})");
    ASSERT_EQ(message.kind, ExtensionMessage::Kind::State);
    ASSERT_EQ(message.windows.size(), 1u);
    EXPECT_EQ(message.windows[0].id, 4);
    EXPECT_EQ(message.windows[0].left, 0);
    ASSERT_EQ(message.windows[0].tabs.size(), 1u);
    EXPECT_EQ(message.windows[0].tabs[0].title.size(), kMaxTitleLength);

    std::string many = R"({"type":"state","windows":[{"id":1,"tabs":[)";
    for (int i = 0; i < 2100; ++i)
        many += (i ? "," : "") + std::string(R"({"id":)") + std::to_string(i) + "}";
    many += "]}]}";
    EXPECT_EQ(ParseExtensionMessage(many).windows[0].tabs.size(), kMaxTabsPerWindow);
}

TEST(ExtensionProtocol, CommandsAreJson)
{
    const auto activate = ParseJson(ActivateTabCommand(7, 12));
    ASSERT_TRUE(activate);
    EXPECT_EQ((*activate.value)["type"], "activate");
    EXPECT_EQ((*activate.value)["windowId"], 7);
    EXPECT_EQ((*activate.value)["tabId"], 12);
    const auto close = ParseJson(CloseTabCommand(12));
    ASSERT_TRUE(close);
    EXPECT_EQ((*close.value)["type"], "close");
}

// ---- Pairing the extension's windows with real ones -----------------------------------------

TEST(BrowserWindowMatch, TitleStartsWithTheSelectedTab)
{
    const auto match = MatchBrowserWindows({Window(1, L"Docs"), Window(2, L"Mail")},
                                           {Candidate(10, L"Mail and 3 more pages - Personal - Microsoft\u200b Edge"),
                                            Candidate(11, L"Docs - Google Chrome")},
                                           {});
    EXPECT_EQ(match.at(1), Handle(11));
    EXPECT_EQ(match.at(2), Handle(10));
}

TEST(BrowserWindowMatch, BoundsSettleWindowsWithTheSameTitle)
{
    // Two "New tab" windows: size and position decide, at 150 % scaling too.
    const auto match =
        MatchBrowserWindows({Window(1, L"New tab", 0, 0, 800, 600), Window(2, L"New tab", 900, 100, 600, 400)},
                            {Candidate(10, L"New tab - Browser", {1350, 150, 2250, 750}, 1.5),
                             Candidate(11, L"New tab - Browser", {0, 0, 1200, 900}, 1.5)},
                            {});
    EXPECT_EQ(match.at(1), Handle(11));
    EXPECT_EQ(match.at(2), Handle(10));
}

TEST(BrowserWindowMatch, LeavesOutWhatItCantPair)
{
    // A window the browser reports whose title doesn't fit and whose size is different.
    const auto match = MatchBrowserWindows(
        {Window(1, L"Docs"), Window(2, L"Elsewhere", 0, 0, 300, 200)},
        {Candidate(10, L"Docs - Browser"), Candidate(11, L"Settings - Browser", {0, 0, 1000, 900})}, {});
    EXPECT_EQ(match.size(), 1u);
    EXPECT_EQ(match.at(1), Handle(10));
}

TEST(BrowserWindowMatch, KeepsTheEarlierPairWhenUnsure)
{
    // The title just changed and the window caption hasn't caught up: the earlier pair holds.
    const std::map<std::int64_t, HWND> previous = {{1, Handle(11)}, {2, Handle(10)}};
    const auto match =
        MatchBrowserWindows({Window(1, L"Loading"), Window(2, L"Loading")},
                            {Candidate(10, L"Old A - Browser"), Candidate(11, L"Old B - Browser")}, previous);
    EXPECT_EQ(match.at(1), Handle(11));
    EXPECT_EQ(match.at(2), Handle(10));
}

TEST(BrowserWindowMatch, AMinimisedWindowPairsOnlyWithAMinimisedOne)
{
    BrowserWindow minimised = Window(1, L"Docs");
    minimised.minimized     = true;
    WindowCandidate shown   = Candidate(10, L"Docs - Browser");
    WindowCandidate iconic  = Candidate(11, L"Docs - Browser", {-32000, -32000, -31840, -31972});
    iconic.minimized        = true;
    const auto match        = MatchBrowserWindows({minimised, Window(2, L"Docs")}, {shown, iconic}, {});
    EXPECT_EQ(match.at(1), Handle(11));
    EXPECT_EQ(match.at(2), Handle(10));
}

// ---- Registration -------------------------------------------------------------------------

TEST(BrowserHost, ManifestKeyGivesTheRegisteredExtensionId)
{
    // The unpacked extension's id comes from the "key" in its manifest; the host manifest must
    // allow exactly that id, or Chromium refuses to start the host.
    const auto text     = AltTabPlus::Tests::ReadFile(RepoRoot() / "extensions" / "browser" / "manifest.json");
    const auto manifest = ParseJson(text);
    ASSERT_TRUE(manifest) << manifest.error;
    const std::string key = (*manifest.value)["key"];
    DWORD size            = 0;
    ASSERT_TRUE(CryptStringToBinaryA(key.c_str(), 0, CRYPT_STRING_BASE64, nullptr, &size, nullptr, nullptr));
    std::vector<std::uint8_t> der(size);
    ASSERT_TRUE(CryptStringToBinaryA(key.c_str(), 0, CRYPT_STRING_BASE64, der.data(), &size, nullptr, nullptr));
    EXPECT_EQ(ChromiumExtensionIdFromKey(der), kChromiumExtensionId);
    EXPECT_EQ((*manifest.value)["browser_specific_settings"]["gecko"]["id"], kFirefoxExtensionId);
}

TEST(BrowserHost, ManifestsNameTheHostAndTheExtension)
{
    const auto chromium = ParseJson(ChromiumHostManifest(L"C:\\App\\AltTabPlus.TabHost.exe"));
    ASSERT_TRUE(chromium);
    EXPECT_EQ((*chromium.value)["name"], "com.alttabplus.tabs");
    EXPECT_EQ((*chromium.value)["type"], "stdio");
    EXPECT_EQ((*chromium.value)["path"], "C:\\App\\AltTabPlus.TabHost.exe");
    EXPECT_EQ((*chromium.value)["allowed_origins"][0], std::string("chrome-extension://") + kChromiumExtensionId + "/");
    const auto firefox = ParseJson(FirefoxHostManifest(L"C:\\App\\AltTabPlus.TabHost.exe"));
    ASSERT_TRUE(firefox);
    EXPECT_EQ((*firefox.value)["allowed_extensions"][0], kFirefoxExtensionId);
    EXPECT_FALSE(firefox.value->contains("allowed_origins"));
}

TEST(BrowserHost, EveryBrowserFamilyHasAKey)
{
    int firefox = 0;
    for (const auto& entry : BrowserHostRegistryKeys())
    {
        EXPECT_TRUE(entry.key.ends_with(L"\\NativeMessagingHosts\\com.alttabplus.tabs"));
        firefox += entry.firefox ? 1 : 0;
    }
    EXPECT_EQ(BrowserHostRegistryKeys().size(), 4u);
    EXPECT_EQ(firefox, 1);
}

TEST(ExtensionTabSource, AppliesOnlyToReportedWindows)
{
    ExtensionTabSource source(std::make_shared<ExtensionBridge>(ExtensionBridge::Options{MakeBridgeNames(L"unused")}));
    AltTabPlus::WindowModel::WindowInfo window;
    window.hwnd = Handle(5);
    EXPECT_FALSE(source.AppliesTo(window));
    EXPECT_EQ(source.ReadTabs(window.hwnd, 10ms).status, TabReadStatus::Unsupported);
    EXPECT_FALSE(source.Activate(window.hwnd, L"1", 10ms));
    EXPECT_EQ(source.Info().id, "extension");
}

// ---- The real host and pipe (integration: a real window and a child process) ---------------

namespace
{
    std::filesystem::path HostExe()
    {
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        return std::filesystem::path(path).parent_path() / L"AltTabPlus.UI" / kNativeHostExe;
    }

    // The host as a browser starts it: stdin/stdout are pipes to us.
    class HostProcess
    {
    public:
        explicit HostProcess(const std::wstring& suffix)
        {
            SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
            HANDLE childIn = nullptr, childOut = nullptr;
            CreatePipe(&childIn, &m_toHost, &inherit, 0);
            CreatePipe(&m_fromHost, &childOut, &inherit, 0);
            SetHandleInformation(m_toHost, HANDLE_FLAG_INHERIT, 0);
            SetHandleInformation(m_fromHost, HANDLE_FLAG_INHERIT, 0);
            STARTUPINFOW startup{sizeof(startup)};
            startup.dwFlags      = STARTF_USESTDHANDLES;
            startup.hStdInput    = childIn;
            startup.hStdOutput   = childOut;
            startup.hStdError    = GetStdHandle(STD_ERROR_HANDLE);
            std::wstring command = L"\"" + HostExe().wstring() + L"\" chrome-extension://" +
                                   AltTabPlus::Common::ToUtf16(kChromiumExtensionId) + L"/ --bridge " + suffix;
            PROCESS_INFORMATION info{};
            if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr,
                               &startup, &info))
            {
                m_process = info.hProcess;
                CloseHandle(info.hThread);
            }
            CloseHandle(childIn);
            CloseHandle(childOut);
        }
        ~HostProcess()
        {
            CloseInput();
            if (m_process)
            {
                if (WaitForSingleObject(m_process, 5000) != WAIT_OBJECT_0)
                    TerminateProcess(m_process, 1);
                CloseHandle(m_process);
            }
            if (m_fromHost)
                CloseHandle(m_fromHost);
        }
        bool Started() const { return m_process != nullptr; }
        HANDLE Process() const { return m_process; }

        void Send(const std::string& json)
        {
            const std::string framed = FrameNativeMessage(json);
            DWORD written            = 0;
            WriteFile(m_toHost, framed.data(), static_cast<DWORD>(framed.size()), &written, nullptr);
        }
        // The browser closing the port.
        void CloseInput()
        {
            if (m_toHost)
            {
                CloseHandle(m_toHost);
                m_toHost = nullptr;
            }
        }
        // The next message the host writes to the browser, or "" after 5 s.
        std::string Receive()
        {
            auto read = std::async(std::launch::async,
                                   [this]
                                   {
                                       NativeMessageReader reader;
                                       char buffer[4096];
                                       for (;;)
                                       {
                                           if (auto message = reader.Next())
                                               return *message;
                                           DWORD got = 0;
                                           if (!ReadFile(m_fromHost, buffer, sizeof(buffer), &got, nullptr) || !got)
                                               return std::string{};
                                           reader.Append(buffer, got);
                                       }
                                   });
            if (read.wait_for(5s) != std::future_status::ready)
            {
                CancelSynchronousIo(nullptr);
                return {};
            }
            return read.get();
        }

    private:
        HANDLE m_process  = nullptr;
        HANDLE m_toHost   = nullptr;
        HANDLE m_fromHost = nullptr;
    };

    // Collects the bridge's change reports.
    struct Changes
    {
        std::mutex mutex;
        std::condition_variable changed;
        std::vector<HWND> windows;

        void Add(std::vector<HWND> more)
        {
            std::lock_guard lock(mutex);
            windows.insert(windows.end(), more.begin(), more.end());
            changed.notify_all();
        }
        bool WaitFor(HWND window)
        {
            std::unique_lock lock(mutex);
            const bool seen = changed.wait_for(
                lock, 5s, [&] { return std::find(windows.begin(), windows.end(), window) != windows.end(); });
            windows.clear();
            return seen;
        }
    };

    // A visible top-level window titled like a browser's, on its own message-loop thread.
    class TestWindow
    {
    public:
        TestWindow()
        {
            std::promise<HWND> created;
            auto handle = created.get_future();
            m_thread    = std::thread(
                [&created]
                {
                    WNDCLASSW windowClass{};
                    windowClass.lpfnWndProc   = DefWindowProcW;
                    windowClass.hInstance     = GetModuleHandleW(nullptr);
                    windowClass.lpszClassName = L"AltTabPlusExtensionTestWindow";
                    RegisterClassW(&windowClass);
                    HWND hwnd = CreateWindowExW(0, windowClass.lpszClassName, L"Example page - Test Browser",
                                                WS_OVERLAPPEDWINDOW, 100, 100, 640, 480, nullptr, nullptr,
                                                windowClass.hInstance, nullptr);
                    if (hwnd)
                        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
                    created.set_value(hwnd);
                    MSG message;
                    while (GetMessageW(&message, nullptr, 0, 0) > 0)
                    {
                        if (message.message == WM_APP)
                        {
                            DestroyWindow(hwnd);
                            break;
                        }
                        DispatchMessageW(&message);
                    }
                    UnregisterClassW(windowClass.lpszClassName, windowClass.hInstance);
                });
            m_hwnd     = handle.get();
            m_threadId = GetThreadId(m_thread.native_handle());
        }
        ~TestWindow()
        {
            PostThreadMessageW(m_threadId, WM_APP, 0, 0);
            m_thread.join();
        }
        HWND Handle() const { return m_hwnd; }

    private:
        std::thread m_thread;
        DWORD m_threadId = 0;
        HWND m_hwnd      = nullptr;
    };
}

TEST(ExtensionBridgeIntegration, TabsFlowFromTheHostAndCommandsFlowBack)
{
    if (!std::filesystem::exists(HostExe()))
        GTEST_SKIP() << "AltTabPlus.TabHost.exe wasn't built";
    const std::wstring suffix = L"test-" + std::to_wstring(GetCurrentProcessId());

    // A "browser window" of this process: the host's parent is this test, so its windows are
    // the candidates. It has its own thread pumping messages: reading the caption of a window
    // of your own process sends it WM_GETTEXT (another process's is read without a message).
    TestWindow window;
    HWND hwnd = window.Handle();
    ASSERT_NE(hwnd, nullptr);

    // The host starts before the app: it keeps the extension's message and waits on the
    // "ready" event (no polling) until the bridge listens.
    HostProcess host(suffix);
    ASSERT_TRUE(host.Started());
    host.Send(R"({"type":"state","windows":[{"id":7,"focused":true,"tabs":[
        {"id":11,"index":0,"title":"Example page","active":true},
        {"id":12,"index":1,"title":"Other page","active":false}]}]})");

    Changes changes;
    auto bridge = std::make_shared<ExtensionBridge>(ExtensionBridge::Options{MakeBridgeNames(suffix)});
    ASSERT_TRUE(bridge->Start([&](std::vector<HWND> windows) { changes.Add(std::move(windows)); }));
    ASSERT_TRUE(changes.WaitFor(hwnd)) << "the bridge never reported the window";
    EXPECT_EQ(bridge->Connections(), 1u);
    // The app says what it wants besides titles as soon as a browser connects.
    const auto options = ParseJson(host.Receive());
    ASSERT_TRUE(options);
    EXPECT_EQ((*options.value)["type"], "options");
    EXPECT_EQ((*options.value)["addresses"], false);

    ExtensionTabSource source(bridge);
    AltTabPlus::WindowModel::WindowInfo info;
    info.hwnd = hwnd;
    EXPECT_TRUE(source.AppliesTo(info));
    const auto tabs = source.ReadTabs(hwnd, 10ms);
    ASSERT_EQ(tabs.status, TabReadStatus::Ok);
    ASSERT_EQ(tabs.tabs.size(), 2u);
    EXPECT_EQ(tabs.tabs[0].id, L"11");
    EXPECT_TRUE(tabs.tabs[0].selected);
    EXPECT_EQ(tabs.tabs[1].title, L"Other page");

    // A tab change arrives as a new state.
    host.Send(R"({"type":"state","windows":[{"id":7,"tabs":[
        {"id":12,"index":0,"title":"Other page","active":false},
        {"id":11,"index":1,"title":"Example page","active":true},
        {"id":13,"index":2,"title":"New","active":false}]}]})");
    ASSERT_TRUE(changes.WaitFor(hwnd));
    EXPECT_EQ(source.ReadTabs(hwnd, 10ms).tabs.size(), 3u);

    // Icons come first, then a state that names them; addresses count only while asked for.
    const std::string blue = [] // one 32 x 32 picture, all (0, 0, 255, 255)
    {
        std::string base64;
        for (int i = 0; i < 32 * 32 / 3; ++i)
            base64 += "AAD/"
                      "/wAA"
                      "//8A"
                      "AP//"; // 12 bytes: three pixels
        return base64 + "AAD//w==";
    }();
    host.Send(R"({"type":"icons","icons":[{"key":"k1","rgba":")" + blue + R"("}]})");
    host.Send(R"({"type":"state","windows":[{"id":7,"tabs":[
        {"id":12,"index":0,"title":"Other page","icon":"k1","url":"https://example.com/a"},
        {"id":11,"index":1,"title":"Example page","active":true,"icon":"unknown"},
        {"id":13,"index":2,"title":"New"}]}]})");
    ASSERT_TRUE(changes.WaitFor(hwnd));
    const auto withIcons = source.ReadTabs(hwnd, 10ms).tabs;
    ASSERT_EQ(withIcons.size(), 3u);
    ASSERT_TRUE(withIcons[0].icon);
    EXPECT_EQ(withIcons[0].icon->image.At(31, 31), 0xFF0000FFu);
    EXPECT_FALSE(withIcons[1].icon);
    EXPECT_TRUE(bridge->Addresses(hwnd).empty()) << "nobody asked";
    bridge->SetOptions(true, true);
    EXPECT_EQ(ParseJson(host.Receive()).value.value_or(nullptr)["addresses"], true);

    // Commands reach the browser side framed, and only for tabs the window has.
    ASSERT_TRUE(source.Activate(hwnd, L"12", 100ms));
    const auto activate = ParseJson(host.Receive());
    ASSERT_TRUE(activate);
    EXPECT_EQ((*activate.value)["type"], "activate");
    EXPECT_EQ((*activate.value)["windowId"], 7);
    EXPECT_EQ((*activate.value)["tabId"], 12);
    EXPECT_FALSE(source.Activate(hwnd, L"99", 100ms));
    EXPECT_FALSE(source.Close(hwnd, L"12; rm", 100ms));
    ASSERT_TRUE(source.Close(hwnd, L"13", 100ms));
    EXPECT_EQ(ParseJson(host.Receive()).value.value_or(nullptr)["type"], "close");

    // The browser closes the port: the host exits and the window's tabs go.
    host.CloseInput();
    EXPECT_EQ(WaitForSingleObject(host.Process(), 5000), WAIT_OBJECT_0);
    ASSERT_TRUE(changes.WaitFor(hwnd));
    EXPECT_FALSE(source.AppliesTo(info));

    bridge->Stop();
}

TEST(ExtensionBridgeIntegration, RefusesAClientThatIsntTheHost)
{
    const auto names = MakeBridgeNames(L"refuse-" + std::to_wstring(GetCurrentProcessId()));
    ExtensionBridge bridge(ExtensionBridge::Options{names});
    ASSERT_TRUE(bridge.Start(nullptr));
    HANDLE ready = OpenEventW(SYNCHRONIZE, FALSE, names.ready.c_str());
    ASSERT_NE(ready, nullptr);
    EXPECT_EQ(WaitForSingleObject(ready, 5000), WAIT_OBJECT_0);

    // This test exe isn't AltTabPlus.TabHost.exe: the bridge disconnects it.
    HANDLE pipe = CreateFileW(names.pipe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    ASSERT_NE(pipe, INVALID_HANDLE_VALUE);
    char buffer[16];
    DWORD read = 0;
    EXPECT_FALSE(ReadFile(pipe, buffer, sizeof(buffer), &read, nullptr)); // returns once refused
    EXPECT_EQ(bridge.Connections(), 0u);
    CloseHandle(pipe);

    // A second bridge can't take the same name while the first listens.
    ExtensionBridge squatter(ExtensionBridge::Options{names});
    EXPECT_FALSE(squatter.Start(nullptr));

    bridge.Stop();
    EXPECT_EQ(WaitForSingleObject(ready, 0), WAIT_TIMEOUT); // reset: hosts stop trying
    CloseHandle(ready);
}

TEST(ExtensionProtocol, IconsAreExactPicturesOrNothing)
{
    const std::string clear(5464, 'A'); // 32 x 32 transparent pixels: 4096 zero bytes
    const auto read = [](const std::string& rgba, const std::string& key = "k")
    {
        return ParseExtensionMessage(R"({"type":"icons","icons":[{"key":")" + key + R"(","rgba":")" + rgba + R"("}]})");
    };
    EXPECT_EQ(read("AAAA").kind, ExtensionMessage::Kind::Icons);
    EXPECT_TRUE(read("AAAA").icons.empty()) << "too small";
    EXPECT_TRUE(read(std::string(20000, 'A')).icons.empty()) << "too big";
    EXPECT_TRUE(read("not base64 !!").icons.empty());
    EXPECT_TRUE(read(clear.substr(0, 5460) + "AA==").icons.empty()) << "nothing to see";
    std::string solid(5460, '/');
    EXPECT_EQ(read(solid + "/w==").icons.size(), 1u);
    EXPECT_TRUE(read(solid + "/w==", std::string(65, 'k')).icons.empty()) << "a key is short";
}

TEST(ExtensionProtocol, OnlyPlainWebAddressesPass)
{
    EXPECT_TRUE(IsWebAddress("https://example.com/a?b=c%20d#e"));
    EXPECT_TRUE(IsWebAddress("http://localhost:8080/"));
    for (const char* bad : {"", "file:///C:/x", "javascript:alert(1)", "https://a b", "https://a\" --flag", "--flag",
                            "https://a\\b", "https://a\nb",
                            "https://b\xC3\xBC"
                            "cher.de"})
        EXPECT_FALSE(IsWebAddress(bad)) << bad;
    EXPECT_FALSE(IsWebAddress("https://" + std::string(3000, 'a')));
}

TEST(NativeMessaging, AnEditorsWindowsBelongToItsMainProcess)
{
    const std::vector<ProcessEntry> processes = {
        {10, 1, L"explorer.exe"}, {20, 10, L"Code.exe"}, {30, 20, L"Code.exe"}, {40, 30, L"AltTabPlus.TabHost.exe"}};
    EXPECT_EQ(FindBrowserProcess(processes, 40), 30u);
    EXPECT_EQ(FindBrowserProcess(processes, 40, true), 20u);
    EXPECT_EQ((*ParseJson(HostHelloMessage(20, L"Code.exe", L"vscode", true)).value)["editor"], true);
}

TEST(BrowserWindowMatch, AnEditorsWindowIsFoundByItsFolder)
{
    BrowserWindow window                          = Window(1, L"main.cpp", 0, 0, 0, 0);
    window.name                                   = L"alttab";
    const std::vector<WindowCandidate> candidates = {Candidate(1, L"main.cpp - website - Visual Studio Code"),
                                                     Candidate(2, L"\u25CF main.cpp - alttab - Visual Studio Code")};
    EXPECT_EQ(MatchBrowserWindows({window}, candidates, {}).at(1), Handle(2));
    // The title follows a moment after the tab: the window seen before stays.
    window.tabs[0].title = L"other.h";
    EXPECT_EQ(MatchBrowserWindows({window}, candidates, {{1, Handle(2)}}).at(1), Handle(2));
}
