#include "Log.h"

#include <Windows.h>
#include <ShlObj.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <memory>
#include <mutex>
#include <vector>

#include <spdlog/async.h>
#include <spdlog/async_logger.h>
#include <spdlog/details/thread_pool.h>
#include <spdlog/sinks/msvc_sink.h>
#include <spdlog/sinks/null_sink.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>

#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace AltTabPlus::Common::Log
{
    namespace
    {
        constexpr const char* kLoggerName = "AltTabPlus";
        constexpr const char* kPattern    = "[%Y-%m-%d %H:%M:%S.%e] [%l] [%t] %v (%s:%#)";

        // A logger with no sinks, used whenever the real one isn't set up.
        spdlog::logger& NullLogger() noexcept
        {
            static spdlog::logger logger("null", std::make_shared<spdlog::sinks::null_sink_mt>());
            return logger;
        }

        std::mutex g_mutex; // guards Initialize/Shutdown and the owning pointers below
        std::shared_ptr<spdlog::logger> g_logger;
        std::shared_ptr<spdlog::details::thread_pool> g_threadPool;
        std::filesystem::path g_currentFile;
        std::atomic<spdlog::logger*> g_active{nullptr};

        spdlog::level::level_enum ToSpdlog(Level level) noexcept
        {
            switch (level)
            {
            case Level::Trace:    return spdlog::level::trace;
            case Level::Debug:    return spdlog::level::debug;
            case Level::Info:     return spdlog::level::info;
            case Level::Warn:     return spdlog::level::warn;
            case Level::Error:    return spdlog::level::err;
            case Level::Critical: return spdlog::level::critical;
            case Level::Off:      return spdlog::level::off;
            }
            return spdlog::level::info;
        }

        Level FromSpdlog(spdlog::level::level_enum level) noexcept
        {
            switch (level)
            {
            case spdlog::level::trace:    return Level::Trace;
            case spdlog::level::debug:    return Level::Debug;
            case spdlog::level::info:     return Level::Info;
            case spdlog::level::warn:     return Level::Warn;
            case spdlog::level::err:      return Level::Error;
            case spdlog::level::critical: return Level::Critical;
            default:                      return Level::Off;
            }
        }

        // Caller holds g_mutex.
        void ShutdownLocked()
        {
            g_active.store(nullptr, std::memory_order_release);
            if (g_logger)
            {
                g_logger->flush();
                spdlog::drop(kLoggerName);
            }
            // Stops the periodic flusher. We own all spdlog use in the process.
            spdlog::shutdown();
            g_logger.reset();
            // Destroying the pool joins its worker after it drains queued messages.
            g_threadPool.reset();
            g_currentFile.clear();
        }
    }

    std::filesystem::path DefaultDirectory()
    {
        PWSTR localAppData = nullptr;
        std::filesystem::path result;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT, nullptr, &localAppData)))
        {
            result = std::filesystem::path(localAppData) / L"AltTabPlus" / L"logs";
        }
        CoTaskMemFree(localAppData);
        if (result.empty())
        {
            std::error_code ec;
            result = std::filesystem::temp_directory_path(ec) / L"AltTabPlus" / L"logs";
        }
        return result;
    }

    bool Initialize(const Config& config)
    {
        std::lock_guard lock(g_mutex);
        ShutdownLocked();

        std::vector<spdlog::sink_ptr> sinks;
        bool fileOk = true;

        if (config.file)
        {
            try
            {
                const std::filesystem::path directory =
                    config.directory.empty() ? DefaultDirectory() : config.directory;
                std::filesystem::create_directories(directory);
                const std::filesystem::path file = directory / config.fileName;
                // The vcpkg spdlog build takes narrow file names, opened in the active code page.
                // path::string() throws if the path can't be represented in it; we then fall back
                // to the other sinks. The app manifest sets the code page to UTF-8, which makes
                // every path representable.
                sinks.push_back(std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
                    file.string(), config.maxFileBytes, std::max<std::size_t>(config.maxFiles, 1)));
                g_currentFile = file;
            }
            catch (const std::exception&)
            {
                fileOk = false;
            }
        }
        if (config.debuggerOutput)
        {
            sinks.push_back(std::make_shared<spdlog::sinks::msvc_sink_mt>(/*check_debugger_present*/ true));
        }
        if (config.console)
        {
            sinks.push_back(std::make_shared<spdlog::sinks::stdout_color_sink_mt>());
        }

        if (config.async)
        {
            g_threadPool = std::make_shared<spdlog::details::thread_pool>(8192, 1);
            g_logger     = std::make_shared<spdlog::async_logger>(kLoggerName, sinks.begin(), sinks.end(), g_threadPool,
                                                                  spdlog::async_overflow_policy::overrun_oldest);
        }
        else
        {
            g_logger = std::make_shared<spdlog::logger>(kLoggerName, sinks.begin(), sinks.end());
        }

        g_logger->set_pattern(kPattern);
        g_logger->set_level(ToSpdlog(config.level));
        g_logger->flush_on(spdlog::level::warn);
        spdlog::register_logger(g_logger);
        spdlog::flush_every(std::chrono::seconds(1));

        g_active.store(g_logger.get(), std::memory_order_release);

        if (!fileOk)
        {
            g_logger->warn("Could not open the log file; logging to other outputs only.");
        }
        return fileOk;
    }

    void Shutdown()
    {
        std::lock_guard lock(g_mutex);
        ShutdownLocked();
    }

    bool IsInitialized() noexcept
    {
        return g_active.load(std::memory_order_acquire) != nullptr;
    }

    void SetLevel(Level level)
    {
        std::lock_guard lock(g_mutex);
        if (g_logger)
        {
            g_logger->set_level(ToSpdlog(level));
        }
    }

    Level GetLevel()
    {
        std::lock_guard lock(g_mutex);
        return g_logger ? FromSpdlog(g_logger->level()) : Level::Off;
    }

    void Flush()
    {
        std::lock_guard lock(g_mutex);
        if (g_logger)
        {
            g_logger->flush();
        }
    }

    std::filesystem::path CurrentFile()
    {
        std::lock_guard lock(g_mutex);
        return g_currentFile;
    }

    std::optional<Level> ParseLevel(std::string_view text) noexcept
    {
        std::string lower(text);
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower == "trace")
            return Level::Trace;
        if (lower == "debug")
            return Level::Debug;
        if (lower == "info")
            return Level::Info;
        if (lower == "warn" || lower == "warning")
            return Level::Warn;
        if (lower == "error")
            return Level::Error;
        if (lower == "critical")
            return Level::Critical;
        if (lower == "off")
            return Level::Off;
        return std::nullopt;
    }

    std::string_view ToString(Level level) noexcept
    {
        switch (level)
        {
        case Level::Trace:    return "trace";
        case Level::Debug:    return "debug";
        case Level::Info:     return "info";
        case Level::Warn:     return "warn";
        case Level::Error:    return "error";
        case Level::Critical: return "critical";
        case Level::Off:      return "off";
        }
        return "info";
    }

    spdlog::logger& Logger() noexcept
    {
        spdlog::logger* active = g_active.load(std::memory_order_acquire);
        return active ? *active : NullLogger();
    }
}
