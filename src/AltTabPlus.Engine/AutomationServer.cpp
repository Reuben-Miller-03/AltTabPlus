#include "AutomationServer.h"

#include <future>

#include "AltTabPlus.Common/Elevation.h"
#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "EngineCore.h"

namespace AltTabPlus::Engine
{
    using Settings::Json;

    namespace
    {
        constexpr auto kEngineWait = std::chrono::seconds(2);
    }

    // ---- AutomationServer ------------------------------------------------------------------------

    AutomationServer::AutomationServer(IAutomationTarget& target, Options options)
        : m_target(target), m_options(std::move(options)), m_dispatcher(target)
    {
    }

    AutomationServer::~AutomationServer()
    {
        Stop();
    }

    bool AutomationServer::Start()
    {
        if (m_server.IsRunning())
            return true;
        if (!m_thread.Start())
            return false;
        Common::PipeServer::Options options;
        options.pipe       = m_options.names.pipe;
        options.ready      = m_options.names.ready;
        options.threadName = L"AutomationPipe";
        options.maxMessage = kMaxAutomationRequest;
        Common::PipeServer::Callbacks callbacks;
        callbacks.accept = [this, elevated = Common::IsElevated()](std::uint64_t client, DWORD pid)
        {
            if (elevated && !Common::IsProcessElevated(pid))
                m_thread.Post([this, client] { m_dispatcher.Restrict(client); });
            return true;
        };
        // Requests are handled in order on the Automation thread; the pipe thread only reads.
        callbacks.message = [this](std::uint64_t client, std::string message)
        {
            m_thread.Post(
                [this, client, message = std::move(message)]
                {
                    const std::string response = m_dispatcher.Handle(client, message);
                    m_server.Send(client, response);
                });
        };
        callbacks.disconnected = [this](std::uint64_t client)
        { m_thread.Post([this, client] { m_dispatcher.Forget(client); }); };
        if (!m_server.Start(std::move(options), std::move(callbacks)))
        {
            m_thread.Stop();
            ATP_LOG_WARN("Automation: couldn't listen on {}", Common::ToUtf8(m_options.names.pipe));
            return false;
        }
        ATP_LOG_INFO("Automation: listening on {}", Common::ToUtf8(m_options.names.pipe));
        return true;
    }

    // The pipe first (no new requests, every client's disconnect is posted), then the thread,
    // which runs what was posted: each client's actions are removed from the app.
    void AutomationServer::Stop()
    {
        m_server.Stop();
        m_thread.Stop();
    }

    void AutomationServer::Broadcast(std::string_view event, const std::string& message)
    {
        for (const auto client : m_dispatcher.Subscribers(event))
            m_server.Send(client, message);
    }

    void AutomationServer::NotifyForeground(const AutomationWindow& window)
    {
        m_thread.Post(
            [this, window]
            {
                Broadcast(AutomationEvents::Foreground,
                          AutomationEvent(AutomationEvents::Foreground, {{"window", WindowJson(window)}}));
            });
    }

    void AutomationServer::NotifySwitcher(bool open)
    {
        m_thread.Post(
            [this, open]
            { Broadcast(AutomationEvents::Switcher, AutomationEvent(AutomationEvents::Switcher, {{"open", open}})); });
    }

    void AutomationServer::NotifyAction(const std::string& commandId, std::optional<AutomationWindow> window)
    {
        m_thread.Post(
            [this, commandId, window = std::move(window)]
            {
                const auto owner  = m_dispatcher.OwnerOf(commandId);
                const auto action = m_dispatcher.Action(commandId);
                if (!owner || !action)
                    return;
                Json data = {{"command", commandId}, {"action", action->action}};
                if (window)
                    data["window"] = WindowJson(*window);
                m_server.Send(*owner, AutomationEvent(kActionEvent, std::move(data)));
            });
    }

    // ---- EngineAutomationTarget ----------------------------------------------------------------------

    std::vector<AutomationCommand> EngineAutomationTarget::Commands()
    {
        const auto& registry = m_engine.Commands();
        std::vector<AutomationCommand> commands;
        for (std::size_t i = 0; i < registry.Count(); ++i)
        {
            const auto& info = registry.Info(static_cast<Input::CommandIndex>(i));
            commands.push_back(
                {info.id, info.displayName, info.description, info.scope == Input::CommandScope::Global});
        }
        return commands;
    }

    bool EngineAutomationTarget::RunCommand(const std::string& id)
    {
        return m_engine.Commands().Find(id) && m_engine.PostCommand(id);
    }

    std::vector<AutomationWindow> EngineAutomationTarget::Windows()
    {
        auto future = m_engine.CurrentEntries();
        if (future.wait_for(kEngineWait) != std::future_status::ready)
            return {};
        std::vector<AutomationWindow> windows;
        for (const auto& entry : future.get())
            windows.push_back(ToAutomationWindow(entry));
        return windows;
    }

    bool EngineAutomationTarget::Activate(HWND window)
    {
        auto future = m_engine.ActivateWindow(window);
        return future.wait_for(kEngineWait) == std::future_status::ready && future.get();
    }

    bool EngineAutomationTarget::SwitcherOpen()
    {
        const auto snapshot = m_engine.Latest();
        return snapshot && snapshot->OverlayVisible();
    }

    bool EngineAutomationTarget::AddAction(const PluginAction& action)
    {
        return m_engine.AddPluginAction(action.CommandId(), Common::ToUtf16(action.name),
                                        Common::ToUtf16(action.plugin), action.description);
    }

    void EngineAutomationTarget::RemoveAction(const std::string& commandId)
    {
        m_engine.RemovePluginAction(commandId);
    }

    bool EngineAutomationTarget::IsElevatedWindow(HWND window)
    {
        DWORD pid = 0;
        GetWindowThreadProcessId(window, &pid);
        return pid && Common::IsProcessElevated(pid);
    }

    // ---- EngineAutomation ----------------------------------------------------------------------------

    EngineAutomation::EngineAutomation(EngineCore& engine, AutomationServer::Options options)
        : m_engine(engine), m_options(std::move(options)), m_target(engine)
    {
    }

    EngineAutomation::~EngineAutomation()
    {
        Stop();
    }

    bool EngineAutomation::Start()
    {
        if (IsRunning())
            return true;
        auto server = std::make_shared<AutomationServer>(m_target, m_options);
        if (!server->Start())
            return false;
        m_server                             = server;
        std::weak_ptr<AutomationServer> weak = server;
        m_engine.SetForegroundHandler(
            [weak](const SwitcherEntry& entry)
            {
                if (const auto s = weak.lock())
                    s->NotifyForeground(ToAutomationWindow(entry));
            });
        m_engine.SetPluginActionHandler(
            [weak](const std::string& commandId, const SwitcherEntry* entry)
            {
                if (const auto s = weak.lock())
                    s->NotifyAction(commandId, entry ? std::optional(ToAutomationWindow(*entry)) : std::nullopt);
            });
        // Snapshots come after every change; only the overlay showing or hiding is an event.
        auto open  = std::make_shared<bool>(false);
        m_observer = m_engine.AddObserver(
            [weak, open](const SnapshotPtr& snapshot)
            {
                const bool now = snapshot && snapshot->OverlayVisible();
                if (now == *open)
                    return;
                *open = now;
                if (const auto s = weak.lock())
                    s->NotifySwitcher(now);
            });
        return true;
    }

    void EngineAutomation::Stop()
    {
        if (!m_server)
            return;
        m_engine.RemoveObserver(m_observer);
        m_engine.SetForegroundHandler({});
        m_engine.SetPluginActionHandler({});
        m_server->Stop();
        m_server.reset();
    }
}
