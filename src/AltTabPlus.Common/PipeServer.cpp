#include "PipeServer.h"

#include <sddl.h>

#include <algorithm>

#include "Log.h"
#include "StringConvert.h"

#pragma comment(lib, "advapi32.lib")

namespace AltTabPlus::Common
{
    namespace
    {
        constexpr DWORD kReadChunk  = 64 * 1024;
        constexpr DWORD kPipeBuffer = 64 * 1024;

        // Only this user (and SYSTEM) may open the pipe; medium integrity may write to it. Built
        // once and kept for the process's life (the user doesn't change while we run). Null if
        // it couldn't be built (then the pipe gets the default DACL, which is also this user's).
        PSECURITY_DESCRIPTOR PipeSecurityDescriptor()
        {
            static const PSECURITY_DESCRIPTOR descriptor = []() -> PSECURITY_DESCRIPTOR
            {
                HANDLE token = nullptr;
                if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
                    return nullptr;
                DWORD size = 0;
                GetTokenInformation(token, TokenUser, nullptr, 0, &size);
                std::vector<std::uint8_t> buffer(size);
                LPWSTR sid                 = nullptr;
                PSECURITY_DESCRIPTOR built = nullptr;
                if (size && GetTokenInformation(token, TokenUser, buffer.data(), size, &size) &&
                    ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &sid))
                {
                    const std::wstring sddl = L"D:P(A;;GA;;;" + std::wstring(sid) + L")(A;;GA;;;SY)S:(ML;;NW;;;ME)";
                    LocalFree(sid);
                    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &built,
                                                                              nullptr))
                        built = nullptr;
                }
                CloseHandle(token);
                return built;
            }();
            return descriptor;
        }
    }

    struct PipeServer::Client
    {
        std::uint64_t id = 0;
        HANDLE pipe      = INVALID_HANDLE_VALUE;
        OVERLAPPED read{};
        std::vector<char> chunk = std::vector<char>(kReadChunk);
        std::string partial;
        std::mutex writeMutex; // one message at a time on this pipe

        ~Client()
        {
            if (pipe != INVALID_HANDLE_VALUE)
            {
                CancelIoEx(pipe, &read);
                DWORD ignored = 0;
                GetOverlappedResult(pipe, &read, &ignored, TRUE);
                CloseHandle(pipe);
            }
            if (read.hEvent)
                CloseHandle(read.hEvent);
        }
    };

    PipeServer::~PipeServer()
    {
        Stop();
    }

    bool PipeServer::Start(Options options, Callbacks callbacks)
    {
        if (m_running)
            return true;
        m_options   = std::move(options);
        m_callbacks = std::move(callbacks);
        m_stop      = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        m_wake      = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!m_options.ready.empty())
            m_ready = CreateEventW(nullptr, TRUE, FALSE, m_options.ready.c_str());
        if (!m_stop || !m_wake || (!m_options.ready.empty() && !m_ready))
        {
            ATP_LOG_WARN("Pipe {}: couldn't create events ({})", ToUtf8(m_options.pipe), GetLastError());
            Stop();
            return false;
        }
        HANDLE first = CreateInstance(true);
        if (first == INVALID_HANDLE_VALUE)
        {
            ATP_LOG_WARN("Pipe {}: couldn't create it ({}); is another copy running?", ToUtf8(m_options.pipe),
                         GetLastError());
            Stop();
            return false;
        }
        m_running = true;
        m_thread  = std::thread([this, first] { Run(first); });
        return true;
    }

    void PipeServer::Stop()
    {
        if (m_thread.joinable())
        {
            SetEvent(m_stop);
            m_thread.join();
        }
        m_running = false;
        // The thread reset `ready` when it stopped listening. Not here: after a failed Start the
        // event may be another server's (same name), which is still listening.
        for (HANDLE* handle : {&m_ready, &m_stop, &m_wake})
        {
            if (*handle)
            {
                CloseHandle(*handle);
                *handle = nullptr;
            }
        }
    }

    void PipeServer::Run(HANDLE first)
    {
        SetThreadDescription(GetCurrentThread(), m_options.threadName.c_str());
        HANDLE listening          = first;
        const HANDLE connectEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        OVERLAPPED connect{};
        bool alreadyConnected = Listen(listening, connect, connectEvent); // see Listen
        if (m_ready)
            SetEvent(m_ready); // clients waiting for us may connect now
        for (;;)
        {
            std::vector<HANDLE> handles{m_stop, m_wake, connect.hEvent};
            for (const auto& client : m_clients)
                handles.push_back(client->read.hEvent);
            const DWORD wait =
                WaitForMultipleObjects(static_cast<DWORD>(handles.size()), handles.data(), FALSE, INFINITE);
            if (wait == WAIT_OBJECT_0 || wait == WAIT_FAILED)
                break;
            if (wait == WAIT_OBJECT_0 + 1)
            {
                std::vector<std::uint64_t> drops;
                {
                    std::lock_guard lock(m_mutex);
                    drops.swap(m_dropRequests);
                }
                for (const auto id : drops)
                {
                    const auto found = std::find_if(m_clients.begin(), m_clients.end(),
                                                    [&](const auto& client) { return client->id == id; });
                    if (found != m_clients.end())
                        Drop(static_cast<std::size_t>(found - m_clients.begin()));
                }
                continue;
            }
            if (wait == WAIT_OBJECT_0 + 2)
            {
                DWORD ignored        = 0;
                const bool connected = alreadyConnected || GetOverlappedResult(listening, &connect, &ignored, FALSE) ||
                                       GetLastError() == ERROR_PIPE_CONNECTED;
                if (connected && m_clients.size() < m_options.maxClients && Accept(listening))
                    listening = CreateInstance(false);
                else
                    DisconnectNamedPipe(listening);
                if (listening == INVALID_HANDLE_VALUE)
                {
                    ATP_LOG_WARN("Pipe {}: couldn't create another instance ({})", ToUtf8(m_options.pipe),
                                 GetLastError());
                    break;
                }
                alreadyConnected = Listen(listening, connect, connectEvent);
                continue;
            }
            const std::size_t index = wait - WAIT_OBJECT_0 - 3;
            if (index < m_clients.size() && !OnRead(*m_clients[index]))
                Drop(index);
        }
        if (m_ready)
            ResetEvent(m_ready);
        if (listening != INVALID_HANDLE_VALUE)
        {
            if (!alreadyConnected)
            {
                CancelIoEx(listening, &connect);
                DWORD ignored = 0;
                GetOverlappedResult(listening, &connect, &ignored, TRUE);
            }
            CloseHandle(listening);
        }
        CloseHandle(connectEvent);
        std::vector<std::uint64_t> ids;
        {
            std::lock_guard lock(m_mutex);
            for (const auto& client : m_clients)
                ids.push_back(client->id);
            m_clients.clear();
        }
        if (m_callbacks.disconnected)
        {
            for (const auto id : ids)
                m_callbacks.disconnected(id);
        }
    }

    // Starts waiting for a client on `pipe`. True if one connected between CreateNamedPipe and
    // now: that's reported at once (ERROR_PIPE_CONNECTED) without an overlapped operation, so
    // GetOverlappedResult would read a stale status for it.
    bool PipeServer::Listen(HANDLE pipe, OVERLAPPED& connect, HANDLE event)
    {
        connect        = OVERLAPPED{};
        connect.hEvent = event;
        ResetEvent(event);
        if (ConnectNamedPipe(pipe, &connect))
            return false;
        const DWORD error = GetLastError();
        if (error == ERROR_PIPE_CONNECTED)
        {
            SetEvent(event);
            return true;
        }
        if (error != ERROR_IO_PENDING)
            ATP_LOG_WARN("Pipe {}: listening failed ({})", ToUtf8(m_options.pipe), error);
        return false;
    }

    HANDLE PipeServer::CreateInstance(bool first)
    {
        SECURITY_ATTRIBUTES attributes{sizeof(attributes), PipeSecurityDescriptor(), FALSE};
        DWORD mode = PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED;
        if (first)
            mode |= FILE_FLAG_FIRST_PIPE_INSTANCE; // nobody else may own our pipe's name
        return CreateNamedPipeW(m_options.pipe.c_str(), mode,
                                PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                PIPE_UNLIMITED_INSTANCES, kPipeBuffer, kPipeBuffer, 0,
                                attributes.lpSecurityDescriptor ? &attributes : nullptr);
    }

    bool PipeServer::Accept(HANDLE pipe)
    {
        ULONG pid = 0;
        GetNamedPipeClientProcessId(pipe, &pid);
        std::uint64_t id = 0;
        {
            std::lock_guard lock(m_mutex);
            id = m_nextClient++;
        }
        if (m_callbacks.accept && !m_callbacks.accept(id, pid))
        {
            DisconnectNamedPipe(pipe);
            return false;
        }
        auto client         = std::make_shared<Client>();
        client->id          = id;
        client->pipe        = pipe;
        client->read.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        {
            std::lock_guard lock(m_mutex);
            m_clients.push_back(client);
        }
        StartRead(*client);
        return true;
    }

    void PipeServer::StartRead(Client& client)
    {
        ResetEvent(client.read.hEvent);
        if (!ReadFile(client.pipe, client.chunk.data(), kReadChunk, nullptr, &client.read))
        {
            const DWORD error = GetLastError();
            if (error != ERROR_IO_PENDING && error != ERROR_MORE_DATA)
                SetEvent(client.read.hEvent); // OnRead sees the error and drops the client
        }
    }

    bool PipeServer::OnRead(Client& client)
    {
        DWORD bytes   = 0;
        const BOOL ok = GetOverlappedResult(client.pipe, &client.read, &bytes, FALSE);
        if (!ok && GetLastError() != ERROR_MORE_DATA)
            return false; // the client went away
        client.partial.append(client.chunk.data(), bytes);
        if (client.partial.size() > m_options.maxMessage)
        {
            ATP_LOG_WARN("Pipe {}: a message was too big; disconnecting that client", ToUtf8(m_options.pipe));
            return false;
        }
        if (ok)
        {
            std::string message;
            message.swap(client.partial);
            if (m_callbacks.message)
                m_callbacks.message(client.id, std::move(message));
        }
        StartRead(client);
        return true;
    }

    void PipeServer::Drop(std::size_t index)
    {
        std::uint64_t id = 0;
        {
            std::lock_guard lock(m_mutex);
            id = m_clients[index]->id;
            m_clients.erase(m_clients.begin() + static_cast<std::ptrdiff_t>(index));
        }
        if (m_callbacks.disconnected)
            m_callbacks.disconnected(id);
    }

    void PipeServer::Disconnect(std::uint64_t client)
    {
        {
            std::lock_guard lock(m_mutex);
            m_dropRequests.push_back(client);
        }
        if (m_wake)
            SetEvent(m_wake);
    }

    std::size_t PipeServer::Connections() const
    {
        std::lock_guard lock(m_mutex);
        return m_clients.size();
    }

    bool PipeServer::Send(std::uint64_t clientId, const std::string& message, std::chrono::milliseconds timeout)
    {
        // Not under m_mutex: a stuck client mustn't hold up anyone else. The shared_ptr keeps
        // the pipe open until the write is over, even if the client drops meanwhile.
        std::shared_ptr<Client> client;
        {
            std::lock_guard lock(m_mutex);
            const auto found =
                std::find_if(m_clients.begin(), m_clients.end(), [&](const auto& c) { return c->id == clientId; });
            if (found == m_clients.end())
                return false;
            client = *found;
        }
        std::lock_guard writing(client->writeMutex);
        HANDLE pipe = client->pipe;
        OVERLAPPED write{};
        write.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!write.hEvent)
            return false;
        DWORD written = 0;
        BOOL ok       = WriteFile(pipe, message.data(), static_cast<DWORD>(message.size()), nullptr, &write);
        if (!ok && GetLastError() == ERROR_IO_PENDING)
        {
            ok = GetOverlappedResultEx(pipe, &write, &written, static_cast<DWORD>(timeout.count()), FALSE);
            if (!ok)
            {
                CancelIoEx(pipe, &write);
                GetOverlappedResult(pipe, &write, &written, TRUE);
            }
        }
        else if (ok)
        {
            GetOverlappedResult(pipe, &write, &written, FALSE);
        }
        CloseHandle(write.hEvent);
        return ok && written == message.size();
    }
}
