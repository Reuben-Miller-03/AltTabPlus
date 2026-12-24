#pragma once

#include <Windows.h>

#include <memory>
#include <optional>
#include <string>

#include "AltTabPlus.Common/AutomationPipe.h"
#include "AltTabPlus.Common/MessageThread.h"
#include "AltTabPlus.Common/PipeServer.h"
#include "Automation.h"

namespace AltTabPlus::Engine
{
    class EngineCore;

    using Common::AutomationNames; // where the pipe is (Common/AutomationPipe.h)
    using Common::DefaultAutomationNames;
    using Common::MakeAutomationNames;

    // The automation API's transport: a Common::PipeServer (this user
    // only, local only) whose requests and events are handled on an "Automation" thread, so
    // waiting for the engine or a slow client never holds up the engine or the pipe. Each message
    // a client writes is one request; each response and event is one message back.
    //
    // Threading: Start/Stop from one thread; Notify* from any thread (the engine's): they only
    // post. The target is called on the Automation thread.
    class AutomationServer
    {
    public:
        struct Options
        {
            AutomationNames names = DefaultAutomationNames();
        };
        AutomationServer(IAutomationTarget& target, Options options);
        explicit AutomationServer(IAutomationTarget& target) : AutomationServer(target, Options{}) {}
        ~AutomationServer();
        AutomationServer(const AutomationServer&)            = delete;
        AutomationServer& operator=(const AutomationServer&) = delete;

        bool Start(); // false: another copy has the pipe, or it couldn't be made
        void Stop();
        bool IsRunning() const noexcept { return m_server.IsRunning(); }
        std::size_t Connections() const { return m_server.Connections(); }
        HANDLE ReadyEvent() const noexcept { return m_server.ReadyEvent(); }

        void NotifyForeground(const AutomationWindow& window);
        void NotifySwitcher(bool open);
        // A plugin.run: command ran: tells the plugin that registered it.
        void NotifyAction(const std::string& commandId, std::optional<AutomationWindow> window);

    private:
        void Broadcast(std::string_view event, const std::string& message); // Automation thread

        IAutomationTarget& m_target;
        Options m_options;
        Common::MessageThread m_thread{"Automation"};
        AutomationDispatcher m_dispatcher; // Automation thread only
        Common::PipeServer m_server;
    };

    // IAutomationTarget over the running engine: commands through PostCommand, windows through
    // CurrentEntries, plugin actions as plugin.run: commands. Waits at most two seconds for the
    // engine on each call.
    class EngineAutomationTarget final : public IAutomationTarget
    {
    public:
        explicit EngineAutomationTarget(EngineCore& engine) : m_engine(engine) {}
        std::vector<AutomationCommand> Commands() override;
        bool RunCommand(const std::string& id) override;
        std::vector<AutomationWindow> Windows() override;
        bool Activate(HWND window) override;
        bool SwitcherOpen() override;
        bool AddAction(const PluginAction& action) override;
        void RemoveAction(const std::string& commandId) override;
        bool IsElevatedWindow(HWND window) override;

    private:
        EngineCore& m_engine;
    };

    // The automation API attached to the engine: the target, the server, and the engine's
    // foreground, switcher and plugin-action notifications routed to it. Start after the engine
    // starts and Stop (or destroy) before it stops.
    class EngineAutomation
    {
    public:
        explicit EngineAutomation(EngineCore& engine, AutomationServer::Options options = {});
        ~EngineAutomation();
        EngineAutomation(const EngineAutomation&)            = delete;
        EngineAutomation& operator=(const EngineAutomation&) = delete;

        bool Start();
        void Stop();
        bool IsRunning() const noexcept { return m_server && m_server->IsRunning(); }
        HANDLE ReadyEvent() const noexcept { return m_server ? m_server->ReadyEvent() : nullptr; }

    private:
        EngineCore& m_engine;
        AutomationServer::Options m_options;
        EngineAutomationTarget m_target;
        // Shared so a notification the engine copied just before Stop finds it gone, not freed.
        std::shared_ptr<AutomationServer> m_server;
        int m_observer = 0;
    };
}
