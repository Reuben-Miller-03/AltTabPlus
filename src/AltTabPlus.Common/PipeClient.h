#pragma once

#include <Windows.h>

#include <chrono>
#include <string>

namespace AltTabPlus::Common
{
    // The client end of a message-mode pipe (PipeServer.h): connect, write whole messages, read
    // whole messages with a timeout. For the automation CLI and tests. One thread at a time.
    class PipeClient
    {
    public:
        PipeClient() = default;
        ~PipeClient();
        PipeClient(const PipeClient&)            = delete;
        PipeClient& operator=(const PipeClient&) = delete;

        // Waits up to `timeout` for a free instance (ERROR_PIPE_BUSY). False if there's no such
        // pipe (the server isn't running) or it can't be opened.
        bool Connect(const std::wstring& pipe, std::chrono::milliseconds timeout = std::chrono::seconds(2));
        void Close();
        bool IsConnected() const noexcept { return m_pipe != INVALID_HANDLE_VALUE; }

        bool Write(const std::string& message, std::chrono::milliseconds timeout = std::chrono::seconds(2));
        // False on timeout, a broken pipe or a message over `maxSize`.
        bool Read(std::string& message, std::chrono::milliseconds timeout, std::size_t maxSize = 16 * 1024 * 1024);

    private:
        bool Finish(BOOL started, OVERLAPPED& overlapped, std::chrono::milliseconds timeout, DWORD& bytes,
                    DWORD& error);

        HANDLE m_pipe  = INVALID_HANDLE_VALUE;
        HANDLE m_event = nullptr;
    };
}
