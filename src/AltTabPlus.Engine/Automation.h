#pragma once

#include <Windows.h>

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "AltTabPlus.Settings/Json.h"

namespace AltTabPlus::Engine
{
    struct SwitcherEntry;

    // The local automation and plugin API: other programs of this user
    // send JSON requests over a named pipe and get one JSON response each, plus the events they
    // subscribed to. A plugin is a client that names itself in "hello" and registers actions,
    // which become commands ("plugin.run:<plugin>.<action>") the user can bind, find in the
    // palette and run; running one sends the plugin an "action" event. Out of process only, so a
    // plugin can never take the keyboard hook down with it. No scripting inside the app.
    //
    // This file is the protocol, pure: AutomationDispatcher turns a request into a response
    // through IAutomationTarget. The transport is AutomationServer.h; the protocol is documented
    // on the docs site, website/docs/reference/scripting/the-protocol.mdx.
    inline constexpr int kAutomationApiVersion         = 1;
    inline constexpr std::size_t kMaxAutomationRequest = 1024 * 1024;

    struct AutomationWindow
    {
        HWND hwnd = nullptr;
        std::wstring title;
        std::wstring app; // the app's name as the switcher shows it (rules applied)
        std::wstring exePath;
        std::wstring appUserModelId;
        int monitor         = 0; // 1-based, 0 = unknown
        int desktop         = 0; // 1-based virtual desktop, 0 = unknown
        bool minimized      = false;
        bool maximized      = false;
        bool onOtherDesktop = false;
        bool elevated       = false;
        bool hung           = false;
    };
    AutomationWindow ToAutomationWindow(const SwitcherEntry& entry);
    Settings::Json WindowJson(const AutomationWindow& window);

    struct AutomationCommand
    {
        std::string id;
        std::string name;
        std::string description;
        bool global = false; // false: only does something while the switcher is open
    };

    struct PluginAction
    {
        std::string plugin; // the client's name from "hello"
        std::string action; // its own id for the action
        std::string name;   // shown in the palette and Settings > Keyboard & mouse > All shortcuts
        std::string description;
        std::string CommandId() const; // "plugin.run:<plugin>.<action>"
    };

    // What the API can do to the app. Called on the automation thread; implementations post to
    // the engine and may wait for it briefly.
    class IAutomationTarget
    {
    public:
        virtual ~IAutomationTarget()                            = default;
        virtual std::vector<AutomationCommand> Commands()       = 0;
        virtual bool RunCommand(const std::string& id)          = 0; // false: no such command
        virtual std::vector<AutomationWindow> Windows()         = 0; // as the switcher lists them, MRU first
        virtual bool Activate(HWND window)                      = 0;
        virtual bool SwitcherOpen()                             = 0;
        virtual bool AddAction(const PluginAction& action)      = 0; // false: refused (e.g. a clash)
        virtual void RemoveAction(const std::string& commandId) = 0;
        // Whether a window belongs to a program running as administrator.
        virtual bool IsElevatedWindow(HWND window) = 0;
    };

    // Events a client can subscribe to.
    namespace AutomationEvents
    {
        inline constexpr std::string_view Foreground = "foreground"; // {window}
        inline constexpr std::string_view Switcher   = "switcher";   // {open}
    }
    // Sent to the plugin that registered an action when it runs: {command, action, window?}.
    inline constexpr std::string_view kActionEvent = "action";

    // One message to a client: {"event": name, ...data}.
    std::string AutomationEvent(std::string_view name, Settings::Json data);

    // Plugin and action names: lower-case letters, digits and '-', 1–32 characters.
    bool ValidPluginName(std::string_view name);

    // Per-client state and request handling. Not thread-safe: one thread (the automation
    // thread) calls it.
    class AutomationDispatcher
    {
    public:
        explicit AutomationDispatcher(IAutomationTarget& target) : m_target(target) {}

        // The response to one request (always exactly one, also for nonsense).
        std::string Handle(std::uint64_t client, std::string_view request);
        // The client has fewer rights than the app (which runs as administrator): it may not act
        // on administrators' windows through the app, as Windows wouldn't let it do so itself.
        void Restrict(std::uint64_t client);
        // The client went away: its actions are removed from the app.
        void Forget(std::uint64_t client);

        std::vector<std::uint64_t> Subscribers(std::string_view event) const;
        // The client whose plugin registered this command, if it's connected.
        std::optional<std::uint64_t> OwnerOf(const std::string& commandId) const;
        std::optional<PluginAction> Action(const std::string& commandId) const;

    private:
        struct Session
        {
            std::string plugin;
            bool restricted = false;
            std::set<std::string> events;
            std::map<std::string, PluginAction> actions; // by command id
        };
        void CheckMayRun(const std::string& command);
        Settings::Json Dispatch(Session& session, const std::string& method, const Settings::Json& params);

        IAutomationTarget& m_target;
        std::map<std::uint64_t, Session> m_sessions;
    };

    // Thrown inside Dispatch for an error response.
    struct AutomationError
    {
        std::string
            code; // badRequest, unknownMethod, unknownCommand, notFound, needsHello, nameTaken, badName, refused
        std::string message;
    };
}
