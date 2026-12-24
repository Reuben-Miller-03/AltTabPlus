// AltTabPlus.Cli.exe: a command-line client for AltTab+'s automation API
// (website/docs/reference/cli.mdx). It only talks to the pipe; everything it can do, any program can.
//
//   AltTabPlus.Cli windows                    the switcher's windows, most recent first
//   AltTabPlus.Cli commands                   every command id
//   AltTabPlus.Cli run <command id>           e.g. run switcher.open
//   AltTabPlus.Cli activate <hwnd or text>    a handle from `windows`, or part of a title/app name
//   AltTabPlus.Cli watch [events...]          print events (foreground, switcher) until Ctrl+C
//   AltTabPlus.Cli call <method> [params]     any request; params as JSON
// Options: --json (raw responses), --pipe <suffix> (another pipe, for tests).
// Exit codes: 0 done, 1 the app refused, 2 bad usage, 3 the app isn't reachable.

#include <Windows.h>

#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "AltTabPlus.Common/AutomationPipe.h"
#include "AltTabPlus.Common/PipeClient.h"
#include "AltTabPlus.Common/StringConvert.h"

using AltTabPlus::Common::PipeClient;
using Json = nlohmann::ordered_json;

namespace
{
    constexpr int kOk          = 0;
    constexpr int kRefused     = 1;
    constexpr int kUsage       = 2;
    constexpr int kUnreachable = 3;

    void Print(const std::string& text)
    {
        std::fwrite(text.data(), 1, text.size(), stdout);
        std::fflush(stdout);
    }

    void PrintError(const std::string& text)
    {
        std::fwrite(text.data(), 1, text.size(), stderr);
    }

    int Usage()
    {
        PrintError("Usage: AltTabPlus.Cli [--json] <command>\n"
                   "  windows                  list the switcher's windows\n"
                   "  commands                 list command ids\n"
                   "  run <command id>         run a command (e.g. switcher.open)\n"
                   "  activate <hwnd or text>  switch to a window\n"
                   "  watch [events...]        print events: foreground, switcher (default both)\n"
                   "  call <method> [params]   send any request (params as JSON)\n");
        return kUsage;
    }

    std::string Lower(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    }

    class Session
    {
    public:
        explicit Session(std::wstring pipe) : m_pipe(std::move(pipe)) {}

        bool Connect()
        {
            if (m_client.Connect(m_pipe))
                return true;
            PrintError("AltTab+ isn't reachable. Is it running, with Settings > Advanced > "
                       "\"Automation and plugins\" on?\n");
            return false;
        }

        // The response to one request; events that arrive first are skipped. Null if the pipe broke.
        Json Request(const std::string& method, Json params = Json::object())
        {
            const int id       = ++m_nextId;
            const Json request = {{"id", id}, {"method", method}, {"params", std::move(params)}};
            if (!m_client.Write(request.dump()))
                return nullptr;
            for (;;)
            {
                std::string text;
                if (!m_client.Read(text, std::chrono::seconds(10)))
                    return nullptr;
                Json message = Json::parse(text, nullptr, false);
                if (message.is_object() && message.contains("id") && message["id"] == id)
                    return message;
            }
        }

        PipeClient& Client() { return m_client; }

    private:
        std::wstring m_pipe;
        PipeClient m_client;
        int m_nextId = 0;
    };

    // Prints an error response and returns its exit code, or kOk for a result.
    int Check(const Json& response)
    {
        if (response.is_null())
        {
            PrintError("AltTab+ stopped answering.\n");
            return kUnreachable;
        }
        if (response.contains("error"))
        {
            PrintError(response["error"].value("message", std::string("refused")) + " (" +
                       response["error"].value("code", std::string("error")) + ")\n");
            return kRefused;
        }
        return kOk;
    }

    std::string WindowLine(const Json& window)
    {
        char handle[32];
        std::snprintf(handle, sizeof(handle), "%-10llu", window.value("hwnd", 0ull));
        std::string line = handle;
        std::string app  = window.value("app", std::string());
        if (app.size() < 20)
            app.resize(20, ' ');
        line += "  " + app + "  " + window.value("title", std::string());
        if (window.value("minimized", false))
            line += "  (minimised)";
        return line + "\n";
    }

    int Windows(Session& session, bool json)
    {
        const Json response = session.Request("windows.list");
        if (const int code = Check(response))
            return code;
        if (json)
        {
            Print(response["result"].dump(2) + "\n");
            return kOk;
        }
        for (const auto& window : response["result"])
            Print(WindowLine(window));
        return kOk;
    }

    int Commands(Session& session, bool json)
    {
        const Json response = session.Request("commands.list");
        if (const int code = Check(response))
            return code;
        if (json)
        {
            Print(response["result"].dump(2) + "\n");
            return kOk;
        }
        for (const auto& command : response["result"])
        {
            std::string id = command.value("id", std::string());
            if (id.size() < 32)
                id.resize(32, ' ');
            Print(id + "  " + command.value("name", std::string()) + "\n");
        }
        return kOk;
    }

    int Activate(Session& session, const std::string& what)
    {
        const bool number =
            !what.empty() && std::all_of(what.begin(), what.end(), [](char c) { return c >= '0' && c <= '9'; });
        Json hwnd;
        if (number)
            hwnd = std::stoull(what);
        else
        {
            // The first window (most recent) whose title or app name contains the text.
            const Json list = session.Request("windows.list");
            if (const int code = Check(list))
                return code;
            const std::string needle = Lower(what);
            for (const auto& window : list["result"])
            {
                if (Lower(window.value("title", std::string())).find(needle) != std::string::npos ||
                    Lower(window.value("app", std::string())).find(needle) != std::string::npos)
                {
                    hwnd = window["hwnd"];
                    break;
                }
            }
            if (hwnd.is_null())
            {
                PrintError("No window matches \"" + what + "\".\n");
                return kRefused;
            }
        }
        return Check(session.Request("windows.activate", {{"hwnd", hwnd}}));
    }

    int Watch(Session& session, std::vector<std::string> events)
    {
        if (events.empty())
            events = {"foreground", "switcher"};
        if (const int code = Check(session.Request("events.subscribe", {{"events", events}})))
            return code;
        for (;;)
        {
            std::string text;
            if (!session.Client().Read(text, std::chrono::hours(24)))
            {
                if (!session.Client().IsConnected())
                    return kUnreachable;
                continue; // a day without events
            }
            Print(text + "\n");
        }
    }

    int Call(Session& session, const std::string& method, const std::string& params)
    {
        Json parsed = Json::object();
        if (!params.empty())
        {
            parsed = Json::parse(params, nullptr, false);
            if (parsed.is_discarded())
            {
                PrintError("The params aren't JSON.\n");
                return kUsage;
            }
        }
        const Json response = session.Request(method, std::move(parsed));
        if (response.is_null())
            return Check(response);
        Print(response.dump(2) + "\n");
        return response.contains("error") ? kRefused : kOk;
    }
}

int wmain(int argc, wchar_t** argv)
{
    SetConsoleOutputCP(CP_UTF8);
    std::vector<std::string> args;
    bool json = false;
    std::wstring suffix;
    for (int i = 1; i < argc; ++i)
    {
        const std::wstring arg = argv[i];
        if (arg == L"--json")
            json = true;
        else if (arg == L"--pipe" && i + 1 < argc)
            suffix = argv[++i];
        else if (arg == L"--help" || arg == L"-h" || arg == L"/?")
            return Usage();
        else
            args.push_back(AltTabPlus::Common::ToUtf8(arg));
    }
    if (args.empty())
        return Usage();

    const auto names =
        suffix.empty() ? AltTabPlus::Common::DefaultAutomationNames() : AltTabPlus::Common::MakeAutomationNames(suffix);
    Session session(names.pipe);
    const std::string& command = args[0];
    const bool known = command == "windows" || command == "commands" || command == "run" || command == "activate" ||
                       command == "watch" || command == "call";
    if (!known || ((command == "run" || command == "activate" || command == "call") && args.size() < 2))
        return Usage();
    if (!session.Connect())
        return kUnreachable;

    if (command == "windows")
        return Windows(session, json);
    if (command == "commands")
        return Commands(session, json);
    if (command == "run")
        return Check(session.Request("commands.run", {{"command", args[1]}}));
    if (command == "activate")
        return Activate(session, args[1]);
    if (command == "watch")
        return Watch(session, std::vector<std::string>(args.begin() + 1, args.end()));
    return Call(session, args[1], args.size() > 2 ? args[2] : std::string());
}
