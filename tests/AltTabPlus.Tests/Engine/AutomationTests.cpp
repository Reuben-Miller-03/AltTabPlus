#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <mutex>
#include <thread>

#include "AltTabPlus.Common/PipeClient.h"
#include "AltTabPlus.Common/PipeServer.h"
#include "AltTabPlus.Engine/Automation.h"
#include "AltTabPlus.Engine/AutomationServer.h"
#include "AltTabPlus.Engine/Palette.h"
#include "AltTabPlus.Engine/StateSnapshot.h"
#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Input/Keymap.h"
#include "AltTabPlus.Settings/Json.h"

using namespace AltTabPlus;
using namespace AltTabPlus::Engine;
using Settings::Json;

namespace
{
    HWND Handle(std::uintptr_t n)
    {
        return reinterpret_cast<HWND>(n);
    }

    // Records what the API asked of the app. Thread-safe: the server calls it on its own thread.
    class FakeTarget final : public IAutomationTarget
    {
    public:
        std::vector<AutomationCommand> Commands() override
        {
            return {{"switcher.open", "Open the switcher", "Opens it", true},
                    {"window.close", "Close window", "Closes the selected window", false}};
        }
        bool RunCommand(const std::string& id) override
        {
            std::lock_guard lock(m_mutex);
            if (id != "switcher.open" && id != "window.close")
                return false;
            ran.push_back(id);
            return true;
        }
        std::vector<AutomationWindow> Windows() override
        {
            AutomationWindow a;
            a.hwnd    = Handle(0x1234);
            a.title   = L"Notes – Ünïcode";
            a.app     = L"Notepad";
            a.exePath = L"C:\\Windows\\notepad.exe";
            a.monitor = 1;
            AutomationWindow b;
            b.hwnd      = Handle(0x5678);
            b.title     = L"Inbox";
            b.app       = L"Mail";
            b.minimized = true;
            return {a, b};
        }
        bool Activate(HWND window) override
        {
            std::lock_guard lock(m_mutex);
            activated.push_back(window);
            return true;
        }
        bool SwitcherOpen() override { return false; }
        bool AddAction(const PluginAction& action) override
        {
            std::lock_guard lock(m_mutex);
            added.push_back(action.CommandId());
            return true;
        }
        void RemoveAction(const std::string& commandId) override
        {
            std::lock_guard lock(m_mutex);
            removed.push_back(commandId);
        }
        bool IsElevatedWindow(HWND window) override { return window == elevated; }
        std::vector<std::string> Removed()
        {
            std::lock_guard lock(m_mutex);
            return removed;
        }

        std::mutex m_mutex;
        std::vector<std::string> ran, added, removed;
        std::vector<HWND> activated;
        HWND elevated = nullptr;
    };

    Json Call(AutomationDispatcher& dispatcher, std::uint64_t client, const std::string& request)
    {
        return Json::parse(dispatcher.Handle(client, request));
    }
}

// ---- Command ids -----------------------------------------------------------------------------

TEST(PluginCommands, TargetNeedsAPluginAndAnAction)
{
    EXPECT_EQ(Input::PluginRunTarget("plugin.run:notes.new"), "notes.new");
    EXPECT_FALSE(Input::PluginRunTarget("plugin.run:notes"));
    EXPECT_FALSE(Input::PluginRunTarget("plugin.run:.new"));
    EXPECT_FALSE(Input::PluginRunTarget("plugin.run:notes."));
    EXPECT_FALSE(Input::PluginRunTarget("app.focus:notes.new"));
    EXPECT_EQ((PluginAction{"notes", "new", {}, {}}.CommandId()), "plugin.run:notes.new");
}

TEST(PluginCommands, RegisteringTwiceFindsTheFirst)
{
    Input::CommandRegistry registry;
    const auto first = Input::RegisterPluginCommand(registry, "plugin.run:notes.new", "New note", "");
    ASSERT_NE(first, Input::kNoCommand);
    EXPECT_EQ(Input::RegisterPluginCommand(registry, "plugin.run:notes.new", "Other", ""), first);
    EXPECT_EQ(registry.Info(first).displayName, "New note");
    EXPECT_EQ(registry.Info(first).scope, Input::CommandScope::Global);
    EXPECT_EQ(Input::RegisterPluginCommand(registry, "window.close", "x", ""), Input::kNoCommand);
}

TEST(PluginCommands, AKeymapBindingRegistersTheCommandBeforeThePluginConnects)
{
    Input::CommandRegistry registry;
    Input::RegisterBuiltInCommands(registry);
    Input::Keymap keymap;
    keymap.bindings.push_back({*Input::ParseChord("Ctrl+Alt+N").chord, "plugin.run:notes.new"});
    Input::RegisterAppCommands(registry, keymap);
    const auto index = registry.Find("plugin.run:notes.new");
    ASSERT_TRUE(index);
    EXPECT_EQ(registry.Info(*index).displayName, "Plugin action notes.new");
    std::vector<Input::KeymapProblem> problems;
    Input::CompiledKeymap::Compile(keymap, registry, &problems);
    EXPECT_TRUE(problems.empty());
}

TEST(PluginCommands, PaletteListsOfferedActionsThatAreRegistered)
{
    Input::CommandRegistry registry;
    Input::RegisterBuiltInCommands(registry);
    Input::RegisterPluginCommand(registry, "plugin.run:notes.new", "New note", "");
    PaletteInput input;
    input.commands     = &registry;
    input.actions      = {{"plugin.run:notes.new", L"New note", L"notes"},
                          {"plugin.run:gone.x", L"Not registered", L"gone"}};
    const auto entries = BuildPaletteEntries(input);
    int found          = 0;
    for (const auto& entry : entries)
    {
        if (entry.palette && entry.palette->command.starts_with("plugin.run:"))
        {
            ++found;
            EXPECT_EQ(entry.window.title, L"New note");
            EXPECT_EQ(entry.palette->command, "plugin.run:notes.new");
            EXPECT_EQ(entry.palette->window, nullptr);
        }
    }
    EXPECT_EQ(found, 1);
}

// ---- Dispatcher --------------------------------------------------------------------------------

TEST(AutomationDispatcher, HelloReportsTheApiVersionAndEchoesTheId)
{
    FakeTarget target;
    AutomationDispatcher dispatcher(target);
    const auto response = Call(dispatcher, 1, R"({"id": 7, "method": "hello"})");
    EXPECT_EQ(response["id"], 7);
    EXPECT_EQ(response["result"]["api"], kAutomationApiVersion);
    EXPECT_EQ(response["result"]["app"], "AltTabPlus");
    EXPECT_FALSE(response.contains("error"));
}

TEST(AutomationDispatcher, NonsenseGetsAnErrorNotACrash)
{
    FakeTarget target;
    AutomationDispatcher dispatcher(target);
    for (const char* request : {"", "not json", "[1,2]", R"({"id": "a"})", R"({"method": 5})",
                                R"({"id": {"x":1}, "method": "windows.activate", "params": {"hwnd": "x"}})",
                                R"({"method": "commands.run", "params": []})", "\xff\xfe"})
    {
        const auto response = Call(dispatcher, 1, request);
        ASSERT_TRUE(response.contains("error")) << request;
        EXPECT_TRUE(response["error"]["code"].is_string());
        EXPECT_TRUE(response["error"]["message"].is_string());
    }
    EXPECT_EQ(Call(dispatcher, 1, R"({"id": "a"})")["id"], "a");
    EXPECT_EQ(Call(dispatcher, 1, R"({"id": 1, "method": "fly"})")["error"]["code"], "unknownMethod");
}

TEST(AutomationDispatcher, ListsAndRunsCommands)
{
    FakeTarget target;
    AutomationDispatcher dispatcher(target);
    const auto list = Call(dispatcher, 1, R"({"method": "commands.list"})")["result"];
    ASSERT_EQ(list.size(), 2u);
    EXPECT_EQ(list[0]["id"], "switcher.open");
    EXPECT_EQ(list[0]["global"], true);
    EXPECT_EQ(
        Call(dispatcher, 1, R"({"method": "commands.run", "params": {"command": "switcher.open"}})")["result"]["ok"],
        true);
    EXPECT_EQ(Call(dispatcher, 1, R"({"method": "commands.run", "params": {"command": "nope"}})")["error"]["code"],
              "unknownCommand");
    EXPECT_EQ(target.ran, std::vector<std::string>{"switcher.open"});
}

TEST(AutomationDispatcher, WindowsAsJson)
{
    FakeTarget target;
    AutomationDispatcher dispatcher(target);
    const auto windows = Call(dispatcher, 1, R"({"method": "windows.list"})")["result"];
    ASSERT_EQ(windows.size(), 2u);
    EXPECT_EQ(windows[0]["hwnd"], 0x1234);
    EXPECT_EQ(windows[0]["title"], "Notes \xE2\x80\x93 \xC3\x9C\x6E\xC3\xAF\x63ode");
    EXPECT_EQ(windows[0]["app"], "Notepad");
    EXPECT_EQ(windows[0]["monitor"], 1);
    EXPECT_FALSE(windows[0].contains("desktop")) << "unknown numbers are left out";
    EXPECT_EQ(windows[1]["minimized"], true);
}

TEST(AutomationDispatcher, ActivatesOnlyListedWindows)
{
    FakeTarget target;
    AutomationDispatcher dispatcher(target);
    EXPECT_EQ(Call(dispatcher, 1, R"({"method": "windows.activate", "params": {"hwnd": 22136}})")["result"]["ok"],
              true); // 0x5678
    EXPECT_EQ(Call(dispatcher, 1, R"({"method": "windows.activate", "params": {"hwnd": 65552}})")["error"]["code"],
              "notFound");
    EXPECT_EQ(Call(dispatcher, 1, R"({"method": "windows.activate", "params": {"hwnd": -1}})")["error"]["code"],
              "badRequest");
    EXPECT_EQ(target.activated, std::vector<HWND>{Handle(0x5678)});
}

TEST(AutomationDispatcher, ClientsWithoutAdministratorRightsLeaveAdministratorsWindowsAlone)
{
    FakeTarget target;
    AutomationDispatcher dispatcher(target);
    dispatcher.Restrict(1);
    const std::string close    = R"({"id": 1, "method": "commands.run", "params": {"command": "window.close"}})";
    const std::string open     = R"({"id": 1, "method": "commands.run", "params": {"command": "switcher.open"}})";
    const std::string activate = R"({"id": 1, "method": "windows.activate", "params": {"hwnd": 4660}})";

    EXPECT_TRUE(Call(dispatcher, 1, close).contains("result")); // no such window: nothing to protect
    target.elevated = Handle(0x1234);
    EXPECT_EQ(Call(dispatcher, 1, close)["error"]["code"], "refused");
    EXPECT_EQ(Call(dispatcher, 1, activate)["error"]["code"], "refused");
    EXPECT_TRUE(Call(dispatcher, 1, open).contains("result"));
    EXPECT_TRUE(Call(dispatcher, 2, close).contains("result")); // a client that runs as administrator
    EXPECT_TRUE(Call(dispatcher, 2, activate).contains("result"));
}

TEST(AutomationDispatcher, SubscriptionsArePerClient)
{
    FakeTarget target;
    AutomationDispatcher dispatcher(target);
    EXPECT_EQ(Call(dispatcher, 1,
                   R"({"method": "events.subscribe", "params": {"events": ["foreground"]}})")["result"]["events"],
              Json::array({"foreground"}));
    Call(dispatcher, 2, R"({"method": "events.subscribe", "params": {"events": ["foreground", "switcher"]}})");
    EXPECT_EQ(dispatcher.Subscribers("foreground"), (std::vector<std::uint64_t>{1, 2}));
    EXPECT_EQ(dispatcher.Subscribers("switcher"), (std::vector<std::uint64_t>{2}));
    Call(dispatcher, 2, R"({"method": "events.unsubscribe", "params": {"events": ["foreground"]}})");
    EXPECT_EQ(dispatcher.Subscribers("foreground"), (std::vector<std::uint64_t>{1}));
    EXPECT_EQ(Call(dispatcher, 1, R"({"method": "events.subscribe", "params": {"events": ["keys"]}})")["error"]["code"],
              "badRequest");
    dispatcher.Forget(1);
    EXPECT_TRUE(dispatcher.Subscribers("foreground").empty());
}

TEST(AutomationDispatcher, PluginsNameThemselvesBeforeRegisteringActions)
{
    FakeTarget target;
    AutomationDispatcher dispatcher(target);
    EXPECT_EQ(Call(dispatcher, 1,
                   R"({"method": "actions.register", "params": {"action": "new", "name": "New"}})")["error"]["code"],
              "needsHello");
    EXPECT_EQ(Call(dispatcher, 1, R"({"method": "hello", "params": {"plugin": "Bad Name"}})")["error"]["code"],
              "badName");
    EXPECT_EQ(Call(dispatcher, 1, R"({"method": "hello", "params": {"plugin": "notes"}})")["result"]["plugin"],
              "notes");
    EXPECT_EQ(Call(dispatcher, 2, R"({"method": "hello", "params": {"plugin": "notes"}})")["error"]["code"],
              "nameTaken");
    EXPECT_EQ(Call(dispatcher, 1, R"({"method": "hello", "params": {"plugin": "other"}})")["error"]["code"],
              "badRequest");

    const auto registered =
        Call(dispatcher, 1,
             R"({"method": "actions.register", "params": {"action": "new", "name": "New note", "description": "x"}})");
    EXPECT_EQ(registered["result"]["command"], "plugin.run:notes.new");
    EXPECT_EQ(dispatcher.OwnerOf("plugin.run:notes.new"), 1u);
    EXPECT_EQ(dispatcher.Action("plugin.run:notes.new")->name, "New note");
    EXPECT_EQ(Call(dispatcher, 1,
                   R"({"method": "actions.register", "params": {"action": "a.b", "name": "x"}})")["error"]["code"],
              "badName");
    EXPECT_EQ(target.added, std::vector<std::string>{"plugin.run:notes.new"});
}

TEST(AutomationDispatcher, ActionsGoAwayWithTheirPlugin)
{
    FakeTarget target;
    AutomationDispatcher dispatcher(target);
    Call(dispatcher, 1, R"({"method": "hello", "params": {"plugin": "notes"}})");
    Call(dispatcher, 1, R"({"method": "actions.register", "params": {"action": "new", "name": "New"}})");
    Call(dispatcher, 1, R"({"method": "actions.register", "params": {"action": "find", "name": "Find"}})");
    EXPECT_EQ(Call(dispatcher, 1, R"({"method": "actions.unregister", "params": {"action": "find"}})")["result"]["ok"],
              true);
    EXPECT_EQ(Call(dispatcher, 1, R"({"method": "actions.unregister", "params": {"action": "find"}})")["error"]["code"],
              "notFound");
    dispatcher.Forget(1);
    EXPECT_EQ(target.removed, (std::vector<std::string>{"plugin.run:notes.find", "plugin.run:notes.new"}));
    EXPECT_FALSE(dispatcher.OwnerOf("plugin.run:notes.new"));
    // The name is free again.
    EXPECT_EQ(Call(dispatcher, 2, R"({"method": "hello", "params": {"plugin": "notes"}})")["result"]["plugin"],
              "notes");
}

TEST(AutomationDispatcher, CapsActionsPerPlugin)
{
    FakeTarget target;
    AutomationDispatcher dispatcher(target);
    Call(dispatcher, 1, R"({"method": "hello", "params": {"plugin": "many"}})");
    for (int i = 0; i < 50; ++i)
    {
        const auto request =
            R"({"method": "actions.register", "params": {"action": "a)" + std::to_string(i) + R"(", "name": "x"}})";
        ASSERT_FALSE(Call(dispatcher, 1, request).contains("error")) << i;
    }
    EXPECT_EQ(Call(dispatcher, 1,
                   R"({"method": "actions.register", "params": {"action": "one-more", "name": "x"}})")["error"]["code"],
              "refused");
    EXPECT_FALSE(Call(dispatcher, 1, R"({"method": "actions.register", "params": {"action": "a3", "name": "y"}})")
                     .contains("error"))
        << "registering an action again replaces it";
}

TEST(AutomationDispatcher, EventMessages)
{
    const auto event = Json::parse(AutomationEvent("switcher", {{"open", true}}));
    EXPECT_EQ(event["event"], "switcher");
    EXPECT_EQ(event["open"], true);
}

TEST(AutomationDispatcher, ValidNames)
{
    EXPECT_TRUE(ValidPluginName("notes"));
    EXPECT_TRUE(ValidPluginName("my-plugin2"));
    EXPECT_FALSE(ValidPluginName(""));
    EXPECT_FALSE(ValidPluginName("-x"));
    EXPECT_FALSE(ValidPluginName("Notes"));
    EXPECT_FALSE(ValidPluginName("a.b"));
    EXPECT_FALSE(ValidPluginName(std::string(33, 'a')));
}

// ---- Over a real pipe ----------------------------------------------------------------------------

namespace
{
    AutomationNames TestNames()
    {
        static std::atomic<int> counter{0};
        return MakeAutomationNames(L"Test." + std::to_wstring(GetCurrentProcessId()) + L"." +
                                   std::to_wstring(counter.fetch_add(1)));
    }

    // Reads until a message that isn't an event (the response), keeping the events.
    Json Request(Common::PipeClient& client, const std::string& request, std::vector<Json>* events = nullptr)
    {
        if (!client.Write(request))
        {
            ADD_FAILURE() << "write failed " << GetLastError();
            return {};
        }
        for (;;)
        {
            std::string text;
            if (!client.Read(text, std::chrono::seconds(5)))
            {
                ADD_FAILURE() << "read failed " << GetLastError();
                return {};
            }
            auto message = Json::parse(text);
            if (!message.contains("event"))
                return message;
            if (events)
                events->push_back(std::move(message));
        }
    }

    Json NextEvent(Common::PipeClient& client)
    {
        std::string text;
        if (!client.Read(text, std::chrono::seconds(5)))
            return {};
        return Json::parse(text);
    }
}

TEST(AutomationServer, AnswersRequestsOverThePipe)
{
    FakeTarget target;
    AutomationServer::Options options;
    options.names = TestNames();
    AutomationServer server(target, options);
    ASSERT_TRUE(server.Start());

    Common::PipeClient client;
    ASSERT_TRUE(client.Connect(options.names.pipe));
    EXPECT_EQ(Request(client, R"({"id": 1, "method": "hello"})")["result"]["api"], kAutomationApiVersion);
    const auto windows = Request(client, R"({"id": 2, "method": "windows.list"})");
    EXPECT_EQ(windows["id"], 2);
    EXPECT_EQ(windows["result"].size(), 2u);
    EXPECT_EQ(Request(client, "garbage")["error"]["code"], "badRequest");
}

TEST(AutomationServer, AnotherCopyCantTakeThePipe)
{
    FakeTarget target;
    AutomationServer::Options options;
    options.names = TestNames();
    AutomationServer first(target, options);
    ASSERT_TRUE(first.Start());
    AutomationServer second(target, options);
    EXPECT_FALSE(second.Start());
    EXPECT_EQ(WaitForSingleObject(first.ReadyEvent(), 0), WAIT_OBJECT_0) << "the failed start left it ready";
}

TEST(AutomationServer, SendsSubscribedEventsOnly)
{
    FakeTarget target;
    AutomationServer::Options options;
    options.names = TestNames();
    AutomationServer server(target, options);
    ASSERT_TRUE(server.Start());

    Common::PipeClient watcher, other;
    ASSERT_TRUE(watcher.Connect(options.names.pipe));
    ASSERT_TRUE(other.Connect(options.names.pipe));
    ASSERT_FALSE(Request(watcher, R"({"id": 1, "method": "events.subscribe", "params": {"events": ["switcher"]}})")
                     .contains("error"));
    server.NotifyForeground(AutomationWindow{}); // nobody subscribed
    server.NotifySwitcher(true);
    const auto event = NextEvent(watcher);
    EXPECT_EQ(event["event"], "switcher");
    EXPECT_EQ(event["open"], true);
    std::string nothing;
    EXPECT_FALSE(other.Read(nothing, std::chrono::milliseconds(200))) << "not subscribed";
}

TEST(AutomationServer, PluginActionsReachTheirPluginAndLeaveWithIt)
{
    FakeTarget target;
    AutomationServer::Options options;
    options.names = TestNames();
    AutomationServer server(target, options);
    ASSERT_TRUE(server.Start());

    {
        Common::PipeClient plugin;
        ASSERT_TRUE(plugin.Connect(options.names.pipe));
        Request(plugin, R"({"id": 1, "method": "hello", "params": {"plugin": "notes"}})");
        EXPECT_EQ(
            Request(
                plugin,
                R"({"id": 2, "method": "actions.register", "params": {"action": "new", "name": "New"}})")["result"]
                                                                                                         ["command"],
            "plugin.run:notes.new");
        AutomationWindow window;
        window.hwnd  = Handle(0x1234);
        window.title = L"Notes";
        server.NotifyAction("plugin.run:notes.new", window);
        const auto event = NextEvent(plugin);
        EXPECT_EQ(event["event"], "action");
        EXPECT_EQ(event["action"], "new");
        EXPECT_EQ(event["window"]["title"], "Notes");
    }
    // The plugin disconnected: its action is removed from the app.
    for (int i = 0; i < 100 && target.Removed().empty(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    EXPECT_EQ(target.Removed(), std::vector<std::string>{"plugin.run:notes.new"});
}

TEST(AutomationServer, StoppingRemovesEveryPluginsActions)
{
    FakeTarget target;
    AutomationServer::Options options;
    options.names = TestNames();
    AutomationServer server(target, options);
    ASSERT_TRUE(server.Start());
    Common::PipeClient plugin;
    ASSERT_TRUE(plugin.Connect(options.names.pipe));
    Request(plugin, R"({"id": 1, "method": "hello", "params": {"plugin": "notes"}})");
    Request(plugin, R"({"id": 2, "method": "actions.register", "params": {"action": "new", "name": "New"}})");
    server.Stop();
    EXPECT_EQ(target.Removed(), std::vector<std::string>{"plugin.run:notes.new"});
    std::string text;
    EXPECT_FALSE(plugin.Read(text, std::chrono::milliseconds(500))) << "disconnected";
}

// ---- The CLI ---------------------------------------------------------------------------------

namespace
{
    std::filesystem::path CliExe()
    {
        wchar_t path[MAX_PATH]{};
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        return std::filesystem::path(path).parent_path() / L"AltTabPlus.UI" / L"AltTabPlus.Cli.exe";
    }

    // Runs the CLI with `args`, returning its exit code and what it printed.
    int RunCli(const std::wstring& args, std::string& output)
    {
        SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
        HANDLE read = nullptr, write = nullptr;
        CreatePipe(&read, &write, &inherit, 0);
        SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOW startup{sizeof(startup)};
        startup.dwFlags      = STARTF_USESTDHANDLES;
        startup.hStdOutput   = write;
        startup.hStdError    = write;
        startup.hStdInput    = GetStdHandle(STD_INPUT_HANDLE);
        std::wstring command = L"\"" + CliExe().wstring() + L"\" " + args;
        PROCESS_INFORMATION info{};
        const BOOL started = CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
                                            nullptr, &startup, &info);
        CloseHandle(write);
        if (!started)
        {
            CloseHandle(read);
            return -1;
        }
        char buffer[4096];
        DWORD got = 0;
        while (ReadFile(read, buffer, sizeof(buffer), &got, nullptr) && got)
            output.append(buffer, got);
        CloseHandle(read);
        DWORD code = 0;
        if (WaitForSingleObject(info.hProcess, 10000) != WAIT_OBJECT_0)
            TerminateProcess(info.hProcess, 99);
        GetExitCodeProcess(info.hProcess, &code);
        CloseHandle(info.hProcess);
        CloseHandle(info.hThread);
        return static_cast<int>(code);
    }
}

TEST(AutomationCli, ListsWindowsRunsCommandsAndActivatesByName)
{
    if (!std::filesystem::exists(CliExe()))
        GTEST_SKIP() << "AltTabPlus.Cli.exe wasn't built";
    FakeTarget target;
    AutomationServer::Options options;
    const std::wstring suffix = L"Cli." + std::to_wstring(GetCurrentProcessId());
    options.names             = MakeAutomationNames(suffix);
    AutomationServer server(target, options);
    ASSERT_TRUE(server.Start());
    const std::wstring pipe = L"--pipe " + suffix + L" ";

    std::string output;
    EXPECT_EQ(RunCli(pipe + L"windows", output), 0);
    EXPECT_NE(output.find("Notepad"), std::string::npos) << output;
    EXPECT_NE(output.find("Inbox"), std::string::npos) << output;
    EXPECT_NE(output.find("(minimised)"), std::string::npos) << output;

    output.clear();
    EXPECT_EQ(RunCli(pipe + L"run switcher.open", output), 0) << output;
    output.clear();
    EXPECT_EQ(RunCli(pipe + L"run nope", output), 1);
    EXPECT_NE(output.find("unknownCommand"), std::string::npos) << output;

    output.clear();
    EXPECT_EQ(RunCli(pipe + L"activate mail", output), 0) << output;
    output.clear();
    EXPECT_EQ(RunCli(pipe + L"activate 4660", output), 0) << output; // 0x1234
    {
        std::lock_guard lock(target.m_mutex);
        EXPECT_EQ(target.ran, std::vector<std::string>{"switcher.open"});
        EXPECT_EQ(target.activated, (std::vector<HWND>{Handle(0x5678), Handle(0x1234)}));
    }

    output.clear();
    EXPECT_EQ(RunCli(pipe + L"--json call hello", output), 0);
    EXPECT_NE(output.find("\"api\": 1"), std::string::npos) << output;
}

TEST(AutomationCli, SaysWhenTheAppIsntThere)
{
    if (!std::filesystem::exists(CliExe()))
        GTEST_SKIP() << "AltTabPlus.Cli.exe wasn't built";
    std::string output;
    EXPECT_EQ(RunCli(L"--pipe Nobody.Here windows", output), 3);
    EXPECT_NE(output.find("isn't reachable"), std::string::npos) << output;
    output.clear();
    EXPECT_EQ(RunCli(L"frobnicate", output), 2);
}
