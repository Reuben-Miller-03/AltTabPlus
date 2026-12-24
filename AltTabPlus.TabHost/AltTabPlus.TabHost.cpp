// AltTabPlus.TabHost.exe: the native messaging host for the AltTab+ browser extension.
// The browser starts one per profile with the extension and talks to it
// over stdin/stdout (length-prefixed JSON); this passes the extension's messages to the app over
// its named pipe (Integrations/ExtensionBridge.h) and the app's commands back.
//
// It never polls: while the app isn't running it waits on the app's "ready" event, and it exits
// when the browser closes stdin. It keeps the extension's latest message, so an app that starts
// later gets the tab list at once. Nothing is written to stdout except native messages.
//
//   AltTabPlus.TabHost.exe <origin> [--parent-window=N] [--editor] [--bridge <suffix>]
//   (--editor: started by the VS Code extension, from a helper process of the editor)
//   (--bridge is for tests: talk to the bridge with that name suffix instead of the session's)

#include <Windows.h>

#include <TlHelp32.h>

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "AltTabPlus.Integrations/NativeMessaging.h"

using namespace AltTabPlus::Integrations;

namespace
{
    std::mutex g_stdoutMutex;
    std::mutex g_pipeMutex;
    HANDLE g_pipe = INVALID_HANDLE_VALUE; // guarded by g_pipeMutex
    std::mutex g_latestMutex;
    std::string g_latest; // the extension's latest message
    HANDLE g_quit = nullptr;

    void WriteStdout(const std::string& json)
    {
        if (json.size() > kMaxMessageToBrowser)
            return; // the browser would close the port; a command is never this big
        const std::string framed = FrameNativeMessage(json);
        std::lock_guard lock(g_stdoutMutex);
        DWORD written = 0;
        WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), framed.data(), static_cast<DWORD>(framed.size()), &written, nullptr);
    }

    // One message to the app; false if the pipe broke.
    bool WritePipe(HANDLE pipe, const std::string& message)
    {
        OVERLAPPED write{};
        write.hEvent  = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        DWORD written = 0;
        BOOL ok       = WriteFile(pipe, message.data(), static_cast<DWORD>(message.size()), nullptr, &write);
        if (!ok && GetLastError() == ERROR_IO_PENDING)
            ok = GetOverlappedResult(pipe, &write, &written, TRUE);
        else if (ok)
            GetOverlappedResult(pipe, &write, &written, FALSE);
        CloseHandle(write.hEvent);
        return ok && written == message.size();
    }

    void SendToApp(const std::string& message)
    {
        std::lock_guard lock(g_pipeMutex);
        if (g_pipe != INVALID_HANDLE_VALUE)
            WritePipe(g_pipe, message);
    }

    // Reads the browser's messages until it closes stdin, then tells the main thread to quit.
    void ReadStdin()
    {
        NativeMessageReader reader;
        std::vector<char> buffer(64 * 1024);
        for (;;)
        {
            DWORD read = 0;
            if (!ReadFile(GetStdHandle(STD_INPUT_HANDLE), buffer.data(), static_cast<DWORD>(buffer.size()), &read,
                          nullptr) ||
                read == 0)
                break;
            reader.Append(buffer.data(), read);
            while (auto message = reader.Next())
            {
                {
                    std::lock_guard lock(g_latestMutex);
                    g_latest = *message;
                }
                SendToApp(*message);
            }
            if (reader.Broken())
                break;
        }
        SetEvent(g_quit);
    }

    std::wstring ExeOf(const std::vector<ProcessEntry>& processes, DWORD pid)
    {
        for (const auto& entry : processes)
        {
            if (entry.pid == pid)
                return entry.exe;
        }
        return {};
    }

    std::vector<ProcessEntry> Processes()
    {
        std::vector<ProcessEntry> processes;
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snapshot == INVALID_HANDLE_VALUE)
            return processes;
        PROCESSENTRY32W entry{sizeof(entry)};
        for (BOOL more = Process32FirstW(snapshot, &entry); more; more = Process32NextW(snapshot, &entry))
            processes.push_back({entry.th32ProcessID, entry.th32ParentProcessID, entry.szExeFile});
        CloseHandle(snapshot);
        return processes;
    }

    // Connects to the app, waiting (without polling) until it's listening. Null when quitting.
    HANDLE Connect(const BridgeNames& names, HANDLE ready)
    {
        for (;;)
        {
            const HANDLE waits[] = {g_quit, ready};
            if (WaitForMultipleObjects(2, waits, FALSE, INFINITE) != WAIT_OBJECT_0 + 1)
                return nullptr;
            for (int attempt = 0; attempt < 2; ++attempt)
            {
                HANDLE pipe = CreateFileW(names.pipe.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                          FILE_FLAG_OVERLAPPED, nullptr);
                if (pipe != INVALID_HANDLE_VALUE)
                {
                    DWORD mode = PIPE_READMODE_MESSAGE;
                    SetNamedPipeHandleState(pipe, &mode, nullptr, nullptr);
                    return pipe;
                }
                if (GetLastError() == ERROR_PIPE_BUSY)
                {
                    WaitNamedPipeW(names.pipe.c_str(), 2000);
                    continue;
                }
                // The event says the app is listening but the pipe isn't there: it ended without
                // resetting it. Reset it ourselves, then try once more in case the app came back
                // in between, before waiting for it again.
                if (attempt == 0)
                    ResetEvent(ready);
            }
        }
    }
}

int wmain(int argc, wchar_t** argv)
{
    std::wstring origin;
    std::wstring suffix;
    bool editor = false;
    for (int i = 1; i < argc; ++i)
    {
        const std::wstring arg = argv[i];
        if (arg == L"--bridge" && i + 1 < argc)
            suffix = argv[++i];
        else if (arg == L"--editor")
            editor = true;
        else if (arg.rfind(L"--", 0) != 0 && origin.empty())
            origin = arg;
    }
    const BridgeNames names = suffix.empty() ? DefaultBridgeNames() : MakeBridgeNames(suffix);

    const auto processes    = Processes();
    const DWORD browserPid  = FindBrowserProcess(processes, GetCurrentProcessId(), editor);
    const std::string hello = HostHelloMessage(browserPid, ExeOf(processes, browserPid), origin, editor);

    g_quit       = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, names.ready.c_str()); // opens the app's if it exists
    if (!g_quit || !ready)
        return 1;
    std::thread reader(ReadStdin);
    reader.detach(); // blocked in ReadFile on stdin; the process ends when we return

    std::vector<char> chunk(64 * 1024);
    while (HANDLE pipe = Connect(names, ready))
    {
        {
            std::lock_guard lock(g_pipeMutex);
            g_pipe = pipe;
            WritePipe(pipe, hello);
            std::lock_guard latest(g_latestMutex);
            if (!g_latest.empty())
                WritePipe(pipe, g_latest);
        }
        OVERLAPPED read{};
        read.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        std::string message;
        bool quitting = false;
        for (;;)
        {
            ResetEvent(read.hEvent);
            DWORD bytes = 0;
            BOOL ok     = ReadFile(pipe, chunk.data(), static_cast<DWORD>(chunk.size()), nullptr, &read);
            DWORD error = ok ? ERROR_SUCCESS : GetLastError();
            if (!ok && error != ERROR_IO_PENDING && error != ERROR_MORE_DATA)
                break;
            const HANDLE waits[] = {g_quit, read.hEvent};
            if (WaitForMultipleObjects(2, waits, FALSE, INFINITE) == WAIT_OBJECT_0)
            {
                quitting = true;
                CancelIoEx(pipe, &read);
                GetOverlappedResult(pipe, &read, &bytes, TRUE);
                break;
            }
            ok    = GetOverlappedResult(pipe, &read, &bytes, FALSE);
            error = ok ? ERROR_SUCCESS : GetLastError();
            if (!ok && error != ERROR_MORE_DATA)
                break; // the app went away: wait for it to come back
            message.append(chunk.data(), bytes);
            if (message.size() > kMaxMessageToBrowser)
                break;
            if (ok)
            {
                WriteStdout(message);
                message.clear();
            }
        }
        CloseHandle(read.hEvent);
        {
            std::lock_guard lock(g_pipeMutex);
            g_pipe = INVALID_HANDLE_VALUE;
            CloseHandle(pipe);
        }
        if (quitting)
            break;
    }
    return 0;
}
