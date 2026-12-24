#include "CrashHandler.h"

#include <Windows.h>
#include <DbgHelp.h>
#include <ShlObj.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <exception>
#include <intrin.h>
#include <vector>

#include "Log.h"
#include "StringConvert.h"

#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace AltTabPlus::Common::Crash
{
    namespace
    {
        // ---- State prepared ahead of time so the crash path needs no allocation ----

        struct CleanupSlot
        {
            std::atomic<bool> claimed{false};               // slot owned by a registration
            std::atomic<CleanupFunction> function{nullptr}; // set last; non-null = ready to run
            std::atomic<void*> context{nullptr};
        };
        std::array<CleanupSlot, 16> g_cleanups;

        wchar_t g_dumpDirectory[MAX_PATH * 2] = {};
        std::atomic<bool> g_installed{false};
        std::atomic<bool> g_crashing{false};

        LPTOP_LEVEL_EXCEPTION_FILTER g_previousFilter = nullptr;
        std::terminate_handler g_previousTerminate    = nullptr;
        _purecall_handler g_previousPurecall          = nullptr;
        _invalid_parameter_handler g_previousInvalid  = nullptr;
        void(__cdecl* g_previousAbort)(int)           = SIG_DFL;

        constexpr MINIDUMP_TYPE kDumpType = static_cast<MINIDUMP_TYPE>(
            MiniDumpWithThreadInfo | MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithUnloadedModules |
            MiniDumpWithProcessThreadData | MiniDumpWithHandleData);

        // ---- Dump writing --------------------------------------------------------------

        struct DumpRequest
        {
            EXCEPTION_POINTERS* exception;
            DWORD crashingThread;
            wchar_t path[MAX_PATH * 2];
            bool ok;
        };

        DWORD WINAPI DumpThread(LPVOID parameter)
        {
            auto* request = static_cast<DumpRequest*>(parameter);
            HANDLE file =
                CreateFileW(request->path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE)
            {
                return 1;
            }
            MINIDUMP_EXCEPTION_INFORMATION info{};
            info.ThreadId          = request->crashingThread;
            info.ExceptionPointers = request->exception;
            info.ClientPointers    = FALSE;
            request->ok            = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, kDumpType,
                                                       request->exception ? &info : nullptr, nullptr, nullptr) != FALSE;
            CloseHandle(file);
            if (!request->ok)
            {
                DeleteFileW(request->path);
            }
            return 0;
        }

        // Crash-safe: stack buffers and Win32 calls only.
        bool WriteDumpTo(EXCEPTION_POINTERS* exception, DumpRequest& request) noexcept
        {
            if (g_dumpDirectory[0] == L'\0')
            {
                return false;
            }
            SYSTEMTIME now;
            GetLocalTime(&now);
            swprintf_s(request.path, L"%s\\AltTabPlus-%04u%02u%02u-%02u%02u%02u-%lu.dmp", g_dumpDirectory, now.wYear,
                       now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, GetCurrentProcessId());
            request.exception      = exception;
            request.crashingThread = GetCurrentThreadId();
            request.ok             = false;

            // MiniDumpWriteDump should run on a different thread from the one being dumped.
            HANDLE thread = CreateThread(nullptr, 0, &DumpThread, &request, 0, nullptr);
            if (!thread)
            {
                DumpThread(&request);
            }
            else
            {
                WaitForSingleObject(thread, 60'000);
                CloseHandle(thread);
            }
            return request.ok;
        }

        // ---- Crash path ----------------------------------------------------------------

        [[noreturn]] void HandleCrash(EXCEPTION_POINTERS* exception, const char* reason) noexcept
        {
            if (g_crashing.exchange(true))
            {
                // Crashed again while handling a crash: get out immediately.
                TerminateProcess(GetCurrentProcess(), 3);
            }

            RunEmergencyCleanup();

            DumpRequest request{};
            const bool dumped = WriteDumpTo(exception, request);

            // Best effort: the logger may itself be broken, so this comes last.
            try
            {
                if (dumped)
                {
                    char path[MAX_PATH * 4] = {};
                    WideCharToMultiByte(CP_UTF8, 0, request.path, -1, path, static_cast<int>(sizeof(path)), nullptr,
                                        nullptr);
                    Log::Logger().critical("Crash ({}). Dump written to {}", reason, path);
                }
                else
                {
                    Log::Logger().critical("Crash ({}). Could not write a dump.", reason);
                }
                Log::Logger().flush();
            }
            catch (...)
            {
            }

            const UINT exitCode =
                exception && exception->ExceptionRecord ? exception->ExceptionRecord->ExceptionCode : 3;
            TerminateProcess(GetCurrentProcess(), exitCode);
            __assume(false);
        }

        LONG WINAPI UnhandledExceptionHandler(EXCEPTION_POINTERS* exception)
        {
            HandleCrash(exception, "unhandled exception");
        }

        // For crashes reported without an exception record, raise one so the dump has a
        // usable call stack for the failing thread.
        [[noreturn]] void CrashWithContext(const char* reason) noexcept
        {
            CONTEXT context{};
            RtlCaptureContext(&context);
            EXCEPTION_RECORD record{};
            record.ExceptionCode    = static_cast<DWORD>(0xE0000001); // AltTabPlus fatal error
            record.ExceptionAddress = _ReturnAddress();
            EXCEPTION_POINTERS pointers{&record, &context};
            HandleCrash(&pointers, reason);
        }

        void TerminateHandler()
        {
            CrashWithContext("std::terminate");
        }

        void PurecallHandler()
        {
            CrashWithContext("pure virtual call");
        }

        void InvalidParameterHandler(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
        {
            CrashWithContext("invalid CRT parameter");
        }

        void AbortHandler(int)
        {
            CrashWithContext("abort");
        }

        void PruneOldDumps(const std::filesystem::path& directory, std::size_t keep)
        {
            std::error_code ec;
            std::vector<std::filesystem::directory_entry> dumps;
            for (const auto& entry : std::filesystem::directory_iterator(directory, ec))
            {
                if (entry.is_regular_file(ec) && entry.path().extension() == L".dmp")
                {
                    dumps.push_back(entry);
                }
            }
            if (dumps.size() <= keep)
            {
                return;
            }
            std::sort(dumps.begin(), dumps.end(),
                      [](const auto& a, const auto& b)
                      {
                          std::error_code e1, e2;
                          return a.last_write_time(e1) > b.last_write_time(e2);
                      });
            for (std::size_t i = keep; i < dumps.size(); ++i)
            {
                std::filesystem::remove(dumps[i].path(), ec);
            }
        }
    }

    std::filesystem::path DefaultDirectory()
    {
        PWSTR localAppData = nullptr;
        std::filesystem::path result;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &localAppData)))
        {
            result = std::filesystem::path(localAppData) / L"AltTabPlus" / L"crashes";
        }
        CoTaskMemFree(localAppData);
        if (result.empty())
        {
            std::error_code ec;
            result = std::filesystem::temp_directory_path(ec) / L"AltTabPlus" / L"crashes";
        }
        return result;
    }

    void Install(const Config& config)
    {
        const std::filesystem::path directory = config.directory.empty() ? DefaultDirectory() : config.directory;
        std::error_code ec;
        std::filesystem::create_directories(directory, ec);
        if (ec)
        {
            ATP_LOG_WARN("Crash dumps disabled: could not create {} ({})", ToUtf8(directory.wstring()), ec.message());
            g_dumpDirectory[0] = L'\0';
        }
        else
        {
            wcsncpy_s(g_dumpDirectory, directory.c_str(), _TRUNCATE);
            PruneOldDumps(directory, config.maxDumps);
        }

        if (g_installed.exchange(true))
        {
            return; // handlers already in place; only the folder changed
        }
        g_previousFilter    = SetUnhandledExceptionFilter(&UnhandledExceptionHandler);
        g_previousTerminate = std::set_terminate(&TerminateHandler);
        g_previousPurecall  = _set_purecall_handler(&PurecallHandler);
        g_previousInvalid   = _set_invalid_parameter_handler(&InvalidParameterHandler);
        g_previousAbort     = std::signal(SIGABRT, &AbortHandler);
        // Stop abort() from showing its own dialog or invoking WER before our handler runs.
        _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    }

    void Uninstall()
    {
        if (!g_installed.exchange(false))
        {
            return;
        }
        SetUnhandledExceptionFilter(g_previousFilter);
        std::set_terminate(g_previousTerminate);
        _set_purecall_handler(g_previousPurecall);
        _set_invalid_parameter_handler(g_previousInvalid);
        std::signal(SIGABRT, g_previousAbort);
    }

    int AddEmergencyCleanup(CleanupFunction function, void* context) noexcept
    {
        if (!function)
        {
            return -1;
        }
        for (std::size_t i = 0; i < g_cleanups.size(); ++i)
        {
            bool expected = false;
            if (g_cleanups[i].claimed.compare_exchange_strong(expected, true))
            {
                // Context before function, so the crash path never pairs a function with a stale context.
                g_cleanups[i].context.store(context);
                g_cleanups[i].function.store(function);
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void RemoveEmergencyCleanup(int id) noexcept
    {
        if (id >= 0 && static_cast<std::size_t>(id) < g_cleanups.size())
        {
            auto& slot = g_cleanups[static_cast<std::size_t>(id)];
            slot.function.store(nullptr);
            slot.context.store(nullptr);
            slot.claimed.store(false);
        }
    }

    void RunEmergencyCleanup() noexcept
    {
        for (auto& slot : g_cleanups)
        {
            if (CleanupFunction function = slot.function.load())
            {
                function(slot.context.load());
            }
        }
    }

    std::filesystem::path WriteDump(EXCEPTION_POINTERS* exception) noexcept
    {
        DumpRequest request{};
        if (!WriteDumpTo(exception, request))
        {
            return {};
        }
        try
        {
            return std::filesystem::path(request.path);
        }
        catch (...)
        {
            return {};
        }
    }
}
