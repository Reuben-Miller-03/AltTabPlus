#include "PipeClient.h"

#include <vector>

namespace AltTabPlus::Common
{
    PipeClient::~PipeClient()
    {
        Close();
    }

    bool PipeClient::Connect(const std::wstring& pipe, std::chrono::milliseconds timeout)
    {
        Close();
        const auto deadline = std::chrono::steady_clock::now() + timeout;
        for (;;)
        {
            m_pipe = CreateFileW(pipe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                 FILE_FLAG_OVERLAPPED, nullptr);
            if (m_pipe != INVALID_HANDLE_VALUE)
                break;
            if (GetLastError() != ERROR_PIPE_BUSY)
                return false;
            const auto left =
                std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
            if (left.count() <= 0 || !WaitNamedPipeW(pipe.c_str(), static_cast<DWORD>(left.count())))
                return false;
        }
        DWORD mode = PIPE_READMODE_MESSAGE;
        m_event    = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!m_event || !SetNamedPipeHandleState(m_pipe, &mode, nullptr, nullptr))
        {
            Close();
            return false;
        }
        return true;
    }

    void PipeClient::Close()
    {
        if (m_pipe != INVALID_HANDLE_VALUE)
        {
            CloseHandle(m_pipe);
            m_pipe = INVALID_HANDLE_VALUE;
        }
        if (m_event)
        {
            CloseHandle(m_event);
            m_event = nullptr;
        }
    }

    // Finishes an overlapped call that was started (`started` is what ReadFile/WriteFile
    // returned): the byte count always comes from GetOverlappedResult, since the one an
    // overlapped call returns directly isn't reliable. On timeout the call is cancelled and
    // waited for (the OVERLAPPED and buffer must outlive the I/O). `error` is set on failure
    // (ERROR_MORE_DATA: a message continues).
    bool PipeClient::Finish(BOOL started, OVERLAPPED& overlapped, std::chrono::milliseconds timeout, DWORD& bytes,
                            DWORD& error)
    {
        bytes = 0;
        error = ERROR_SUCCESS;
        if (!started)
        {
            error = GetLastError();
            if (error != ERROR_IO_PENDING && error != ERROR_MORE_DATA)
                return false;
        }
        if (WaitForSingleObject(overlapped.hEvent, static_cast<DWORD>(timeout.count())) != WAIT_OBJECT_0)
        {
            CancelIoEx(m_pipe, &overlapped);
            GetOverlappedResult(m_pipe, &overlapped, &bytes, TRUE);
            error = WAIT_TIMEOUT;
            return false;
        }
        if (GetOverlappedResult(m_pipe, &overlapped, &bytes, FALSE))
        {
            error = ERROR_SUCCESS;
            return true;
        }
        error = GetLastError();
        return false;
    }

    bool PipeClient::Write(const std::string& message, std::chrono::milliseconds timeout)
    {
        if (!IsConnected())
            return false;
        OVERLAPPED overlapped{};
        overlapped.hEvent = m_event;
        ResetEvent(m_event);
        DWORD written = 0, error = 0;
        const BOOL started =
            WriteFile(m_pipe, message.data(), static_cast<DWORD>(message.size()), nullptr, &overlapped);
        return Finish(started, overlapped, timeout, written, error) && written == message.size();
    }

    bool PipeClient::Read(std::string& message, std::chrono::milliseconds timeout, std::size_t maxSize)
    {
        message.clear();
        if (!IsConnected())
            return false;
        std::vector<char> buffer(64 * 1024);
        for (;;)
        {
            OVERLAPPED overlapped{};
            overlapped.hEvent = m_event;
            ResetEvent(m_event);
            DWORD bytes = 0, error = 0;
            const BOOL started =
                ReadFile(m_pipe, buffer.data(), static_cast<DWORD>(buffer.size()), nullptr, &overlapped);
            const bool whole = Finish(started, overlapped, timeout, bytes, error);
            if (!whole && error != ERROR_MORE_DATA)
                return false;
            message.append(buffer.data(), bytes);
            if (message.size() > maxSize)
                return false;
            if (whole)
                return true;
        }
    }
}
