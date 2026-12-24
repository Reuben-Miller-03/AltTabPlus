#include "Automation.h"

#include <algorithm>

#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Common/Version.h"
#include "AltTabPlus.Input/Commands.h"
#include "OverlayModel.h"
#include "StateSnapshot.h"

namespace AltTabPlus::Engine
{
    using Settings::Json;

    namespace
    {
        constexpr std::size_t kMaxActionsPerPlugin = 50;

        std::uint64_t HandleNumber(HWND hwnd)
        {
            return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(hwnd));
        }

        [[noreturn]] void Fail(std::string code, std::string message)
        {
            throw AutomationError{std::move(code), std::move(message)};
        }

        const Json& Params(const Json& params)
        {
            static const Json empty = Json::object();
            return params.is_object() ? params : empty;
        }

        std::string RequiredString(const Json& params, const char* key, std::size_t maxLength = 200)
        {
            const auto it = params.find(key);
            if (it == params.end() || !it->is_string() || it->get_ref<const std::string&>().empty())
                Fail("badRequest", std::string("\"") + key + "\" must be a non-empty string");
            const std::string& value = it->get_ref<const std::string&>();
            if (value.size() > maxLength)
                Fail("badRequest", std::string("\"") + key + "\" is too long");
            return value;
        }

        std::string OptionalString(const Json& params, const char* key, std::size_t maxLength = 500)
        {
            const auto it = params.find(key);
            if (it == params.end() || it->is_null())
                return {};
            if (!it->is_string() || it->get_ref<const std::string&>().size() > maxLength)
                Fail("badRequest", std::string("\"") + key + "\" must be a string of at most " +
                                       std::to_string(maxLength) + " bytes");
            return it->get<std::string>();
        }
    }

    std::string PluginAction::CommandId() const
    {
        return std::string(Input::kPluginRunPrefix) + plugin + "." + action;
    }

    bool ValidPluginName(std::string_view name)
    {
        if (name.empty() || name.size() > 32 || name.front() == '-')
            return false;
        return std::all_of(name.begin(), name.end(),
                           [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
    }

    AutomationWindow ToAutomationWindow(const SwitcherEntry& entry)
    {
        const auto& info = entry.window;
        AutomationWindow window;
        window.hwnd           = info.hwnd;
        window.title          = info.title;
        window.app            = EntryAppName(entry);
        window.exePath        = info.exePath;
        window.appUserModelId = info.appUserModelId;
        window.monitor        = info.monitorNumber;
        window.desktop        = info.desktopNumber;
        window.minimized      = info.state == WindowModel::WindowState::Minimized;
        window.maximized      = info.state == WindowModel::WindowState::Maximized;
        window.onOtherDesktop = info.onOtherDesktop;
        window.elevated       = info.elevated;
        window.hung           = info.hung;
        return window;
    }

    Json WindowJson(const AutomationWindow& window)
    {
        Json json = {
            {"hwnd", HandleNumber(window.hwnd)},
            {"title", Common::ToUtf8(window.title)},
            {"app", Common::ToUtf8(window.app)},
            {"exePath", Common::ToUtf8(window.exePath)},
            {"appId", Common::ToUtf8(window.appUserModelId)},
            {"minimized", window.minimized},
            {"maximized", window.maximized},
            {"otherDesktop", window.onOtherDesktop},
            {"elevated", window.elevated},
            {"hung", window.hung},
        };
        if (window.monitor > 0)
            json["monitor"] = window.monitor;
        if (window.desktop > 0)
            json["desktop"] = window.desktop;
        return json;
    }

    std::string AutomationEvent(std::string_view name, Json data)
    {
        Json message = {{"event", std::string(name)}};
        if (data.is_object())
        {
            for (auto& [key, value] : data.items())
                message[key] = std::move(value);
        }
        return message.dump(-1, ' ', false, Json::error_handler_t::replace);
    }

    std::string AutomationDispatcher::Handle(std::uint64_t client, std::string_view request)
    {
        Json response = Json::object();
        Json id       = nullptr;
        try
        {
            if (request.size() > kMaxAutomationRequest)
                Fail("badRequest", "the request is too big");
            auto parsed = Json::parse(request.begin(), request.end(), nullptr, false);
            if (parsed.is_discarded() || !parsed.is_object())
                Fail("badRequest", "a request is a JSON object: {\"id\": 1, \"method\": \"windows.list\"}");
            if (const auto it = parsed.find("id"); it != parsed.end() && (it->is_number() || it->is_string()))
                id = *it;
            const auto method = parsed.find("method");
            if (method == parsed.end() || !method->is_string())
                Fail("badRequest", "\"method\" must be a string");
            const auto params = parsed.find("params");
            Session& session  = m_sessions[client];
            response["result"] =
                Dispatch(session, method->get<std::string>(), params == parsed.end() ? Json::object() : *params);
        }
        catch (const AutomationError& error)
        {
            response["error"] = {{"code", error.code}, {"message", error.message}};
        }
        catch (const std::exception& error)
        {
            response["error"] = {{"code", "badRequest"}, {"message", error.what()}};
        }
        Json ordered = {{"id", id}};
        for (auto& [key, value] : response.items())
            ordered[key] = std::move(value);
        return ordered.dump(-1, ' ', false, Json::error_handler_t::replace);
    }

    Json AutomationDispatcher::Dispatch(Session& session, const std::string& method, const Json& rawParams)
    {
        const Json& params = Params(rawParams);
        if (method == "hello")
        {
            const std::string plugin = OptionalString(params, "plugin", 32);
            if (!plugin.empty())
            {
                if (!ValidPluginName(plugin))
                    Fail("badName", "a plugin name is 1-32 lower-case letters, digits and '-'");
                if (!session.plugin.empty() && session.plugin != plugin)
                    Fail("badRequest", "this connection already named its plugin");
                for (const auto& [other, otherSession] : m_sessions)
                {
                    if (&otherSession != &session && otherSession.plugin == plugin)
                        Fail("nameTaken", "another connection is the plugin \"" + plugin + "\"");
                }
                session.plugin = plugin;
            }
            Json result = {
                {"app", "AltTabPlus"}, {"version", std::string(Common::kVersion)}, {"api", kAutomationApiVersion}};
            if (!session.plugin.empty())
                result["plugin"] = session.plugin;
            return result;
        }
        if (method == "commands.list")
        {
            Json list = Json::array();
            for (const auto& command : m_target.Commands())
                list.push_back({{"id", command.id},
                                {"name", command.name},
                                {"description", command.description},
                                {"global", command.global}});
            return list;
        }
        if (method == "commands.run")
        {
            const std::string command = RequiredString(params, "command");
            if (session.restricted)
                CheckMayRun(command);
            if (!m_target.RunCommand(command))
                Fail("unknownCommand", "no command \"" + command + "\" (see commands.list)");
            return {{"ok", true}};
        }
        if (method == "windows.list")
        {
            Json list = Json::array();
            for (const auto& window : m_target.Windows())
                list.push_back(WindowJson(window));
            return list;
        }
        if (method == "windows.activate")
        {
            const auto it = params.find("hwnd");
            if (it == params.end() || !it->is_number_unsigned())
                Fail("badRequest", "\"hwnd\" must be a window handle from windows.list");
            const auto number = it->get<std::uint64_t>();
            const auto hwnd   = reinterpret_cast<HWND>(static_cast<std::uintptr_t>(number));
            // Only windows the switcher lists: the API switches between windows, it doesn't
            // reach into tool windows, the desktop or other processes' hidden windows.
            const auto windows = m_target.Windows();
            if (std::none_of(windows.begin(), windows.end(), [&](const AutomationWindow& w) { return w.hwnd == hwnd; }))
                Fail("notFound", "that window isn't in the switcher's list");
            if (session.restricted && m_target.IsElevatedWindow(hwnd))
                Fail("refused", "that window runs as administrator and this client doesn't");
            if (!m_target.Activate(hwnd))
                Fail("refused", "the window couldn't be activated");
            return {{"ok", true}};
        }
        if (method == "switcher.state")
            return {{"open", m_target.SwitcherOpen()}};
        if (method == "events.subscribe" || method == "events.unsubscribe")
        {
            const auto it = params.find("events");
            if (it == params.end() || !it->is_array())
                Fail("badRequest", "\"events\" must be a list, e.g. [\"foreground\", \"switcher\"]");
            const bool subscribe = method == "events.subscribe";
            for (const auto& event : *it)
            {
                const std::string name = event.is_string() ? event.get<std::string>() : std::string();
                if (name != AutomationEvents::Foreground && name != AutomationEvents::Switcher)
                    Fail("badRequest", "events are \"foreground\" and \"switcher\"");
                if (subscribe)
                    session.events.insert(name);
                else
                    session.events.erase(name);
            }
            return {{"events", Json(session.events)}};
        }
        if (method == "actions.register")
        {
            if (session.plugin.empty())
                Fail("needsHello", "name your plugin first: {\"method\": \"hello\", \"params\": {\"plugin\": \"…\"}}");
            PluginAction action;
            action.plugin      = session.plugin;
            action.action      = RequiredString(params, "action", 32);
            action.name        = RequiredString(params, "name", 100);
            action.description = OptionalString(params, "description", 300);
            if (!ValidPluginName(action.action))
                Fail("badName", "an action id is 1-32 lower-case letters, digits and '-'");
            const std::string command = action.CommandId();
            if (!session.actions.contains(command) && session.actions.size() >= kMaxActionsPerPlugin)
                Fail("refused", "a plugin can register at most 50 actions");
            if (!m_target.AddAction(action))
                Fail("refused", "the action couldn't be registered");
            session.actions[command] = action;
            return {{"command", command}};
        }
        if (method == "actions.unregister")
        {
            const std::string command =
                PluginAction{session.plugin, RequiredString(params, "action", 32), {}, {}}.CommandId();
            if (session.actions.erase(command) == 0)
                Fail("notFound", "this plugin has no such action");
            m_target.RemoveAction(command);
            return {{"ok", true}};
        }
        Fail("unknownMethod", "no method \"" + method.substr(0, 60) + "\"");
    }

    void AutomationDispatcher::Restrict(std::uint64_t client)
    {
        m_sessions[client].restricted = true;
    }

    // Which window a command acts on is only known when it runs, so commands that change windows
    // wait until no administrator's window is in the list.
    void AutomationDispatcher::CheckMayRun(const std::string& command)
    {
        const bool changesWindows =
            command.starts_with("window.") || command.starts_with("app.close") || command.starts_with("process.");
        if (!changesWindows)
            return;
        const auto windows = m_target.Windows();
        if (std::any_of(windows.begin(), windows.end(),
                        [&](const AutomationWindow& w) { return m_target.IsElevatedWindow(w.hwnd); }))
            Fail("refused", "an administrator's window is open; run this client as administrator to change windows");
    }

    void AutomationDispatcher::Forget(std::uint64_t client)
    {
        const auto found = m_sessions.find(client);
        if (found == m_sessions.end())
            return;
        for (const auto& [command, action] : found->second.actions)
            m_target.RemoveAction(command);
        m_sessions.erase(found);
    }

    std::vector<std::uint64_t> AutomationDispatcher::Subscribers(std::string_view event) const
    {
        std::vector<std::uint64_t> clients;
        for (const auto& [client, session] : m_sessions)
        {
            if (session.events.contains(std::string(event)))
                clients.push_back(client);
        }
        return clients;
    }

    std::optional<std::uint64_t> AutomationDispatcher::OwnerOf(const std::string& commandId) const
    {
        for (const auto& [client, session] : m_sessions)
        {
            if (session.actions.contains(commandId))
                return client;
        }
        return std::nullopt;
    }

    std::optional<PluginAction> AutomationDispatcher::Action(const std::string& commandId) const
    {
        for (const auto& [client, session] : m_sessions)
        {
            if (const auto found = session.actions.find(commandId); found != session.actions.end())
                return found->second;
        }
        return std::nullopt;
    }
}
