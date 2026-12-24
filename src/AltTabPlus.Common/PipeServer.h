#pragma once

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace AltTabPlus::Common
{
    // A local, message-mode named pipe server for other processes of this user: the browser
    // extension's host (Integrations/ExtensionBridge.h) and the automation API
    // (Engine/AutomationServer.h). Each whole message a client writes arrives as one call.
    //
    // Threading: its own thread, asleep in WaitForMultipleObjects while idle (no timers, no
    // polling); the callbacks run on it, so keep them short and never wait on another thread
    // that may be waiting on this one. Send is safe from any thread and waits at most `timeout`
    // for a stuck client (it isn't done under any lock the callbacks or lookups take).
    //
    // Security: only this user and SYSTEM may open the pipe (medium integrity may write, so a
    // normal process reaches an app that runs elevated), remote clients are rejected, the first
    // instance claims the name (nobody can take it first), `accept` may refuse a client by
    // process id, and messages over `maxMessage` drop the client.
    //
    // `ready`, if named, is a manual-reset event set while the server listens and reset when it
    // stops, so clients can wait for the server instead of polling. ResetReady() is for crash
    // cleanup (Crash::AddEmergencyCleanup).
    class PipeServer
    {
    public:
        struct Options
        {
            std::wstring pipe;  // \\.\pipe\<name>
            std::wstring ready; // optional event name (Local\…)
            std::wstring threadName = L"Pipe";
            std::size_t maxClients  = 32; // WaitForMultipleObjects allows 64 handles
            std::size_t maxMessage  = 16 * 1024 * 1024;
        };
        struct Callbacks
        {
            // A client connected; false refuses it. Null accepts everyone.
            std::function<bool(std::uint64_t client, DWORD pid)> accept;
            std::function<void(std::uint64_t client, std::string message)> message;
            std::function<void(std::uint64_t client)> disconnected;
        };

        PipeServer() = default;
        ~PipeServer();
        PipeServer(const PipeServer&)            = delete;
        PipeServer& operator=(const PipeServer&) = delete;

        // False if the name is taken (another copy is listening) or the pipe can't be made.
        bool Start(Options options, Callbacks callbacks);
        void Stop();
        bool IsRunning() const noexcept { return m_running.load(); }

        bool Send(std::uint64_t client, const std::string& message,
                  std::chrono::milliseconds timeout = std::chrono::milliseconds(500));
        // Drops a client (e.g. after a protocol error). Any thread.
        void Disconnect(std::uint64_t client);
        std::size_t Connections() const;

        HANDLE ReadyEvent() const noexcept { return m_ready; }

    private:
        struct Client;
        void Run(HANDLE first);
        HANDLE CreateInstance(bool first);
        bool Listen(HANDLE pipe, OVERLAPPED& connect, HANDLE event);
        bool Accept(HANDLE pipe);
        void StartRead(Client& client);
        bool OnRead(Client& client); // false: drop the client
        void Drop(std::size_t index);

        Options m_options;
        Callbacks m_callbacks;
        HANDLE m_stop  = nullptr;
        HANDLE m_wake  = nullptr; // Disconnect asks the thread to drop someone
        HANDLE m_ready = nullptr;
        std::thread m_thread;
        std::atomic<bool> m_running{false};

        mutable std::mutex m_mutex; // m_clients' membership (changed on the server thread only), m_dropRequests
        std::vector<std::shared_ptr<Client>> m_clients;
        std::vector<std::uint64_t> m_dropRequests;
        std::uint64_t m_nextClient = 1;
    };
}
