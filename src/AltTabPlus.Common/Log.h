#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include <spdlog/spdlog.h>

namespace AltTabPlus::Common::Log
{
    enum class Level
    {
        Trace,
        Debug,
        Info,
        Warn,
        Error,
        Critical,
        Off,
    };

    struct Config
    {
        // Folder for log files. Empty = DefaultDirectory().
        std::filesystem::path directory;
        std::string fileName = "AltTabPlus.log";
#ifdef _DEBUG
        Level level = Level::Debug;
#else
        Level level = Level::Info;
#endif
        // OutputDebugString sink (Visual Studio Output window). On by default in Debug builds.
#ifdef _DEBUG
        bool debuggerOutput = true;
#else
        bool debuggerOutput = false;
#endif
        // Coloured stdout sink, for console tools like the TestBed.
        bool console = false;
        // Write to the file at all. Off = debugger/console sinks only.
        bool file                = true;
        std::size_t maxFileBytes = 5 * 1024 * 1024;
        std::size_t maxFiles     = 5;
        // Log from a background thread so callers never wait on disk I/O. If the queue
        // fills up, the oldest messages are dropped rather than blocking the caller.
        bool async = true;
    };

    // %LOCALAPPDATA%\AltTabPlus\logs (falls back to the temp folder if that can't be resolved).
    std::filesystem::path DefaultDirectory();

    // Sets up the process-wide logger. Safe to call again to reconfigure.
    // Returns false if the log file couldn't be opened; the other sinks still work.
    bool Initialize(const Config& config = {});

    // Writes out everything still queued and tears down the logger. Log calls after this
    // are discarded. Call once at process exit, after other threads have stopped logging
    // (as with Initialize, it must not race with log calls on other threads).
    void Shutdown();

    bool IsInitialized() noexcept;

    void SetLevel(Level level);
    Level GetLevel();

    // Asks the sinks to flush. With async logging this is queued, not immediate;
    // use Shutdown() when everything must be on disk.
    void Flush();

    // Path of the active log file, or empty if file logging is off or failed.
    std::filesystem::path CurrentFile();

    std::optional<Level> ParseLevel(std::string_view text) noexcept;
    std::string_view ToString(Level level) noexcept;

    // The active logger. Never null: before Initialize() and after Shutdown() it is a
    // logger with no sinks, so logging is always safe.
    spdlog::logger& Logger() noexcept;
}

// Logging macros. Arguments use fmt syntax: ATP_LOG_INFO("Found {} windows", count).
// Convert wide strings with AltTabPlus::Common::ToUtf8 first.
#define ATP_LOG_AT(level, ...)                                                                                         \
    ::AltTabPlus::Common::Log::Logger().log(::spdlog::source_loc{__FILE__, __LINE__, SPDLOG_FUNCTION}, level,          \
                                            __VA_ARGS__)
#define ATP_LOG_TRACE(...) ATP_LOG_AT(::spdlog::level::trace, __VA_ARGS__)
#define ATP_LOG_DEBUG(...) ATP_LOG_AT(::spdlog::level::debug, __VA_ARGS__)
#define ATP_LOG_INFO(...) ATP_LOG_AT(::spdlog::level::info, __VA_ARGS__)
#define ATP_LOG_WARN(...) ATP_LOG_AT(::spdlog::level::warn, __VA_ARGS__)
#define ATP_LOG_ERROR(...) ATP_LOG_AT(::spdlog::level::err, __VA_ARGS__)
#define ATP_LOG_CRITICAL(...) ATP_LOG_AT(::spdlog::level::critical, __VA_ARGS__)
