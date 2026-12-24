#pragma once

#include <Windows.h>
#include <TraceLoggingProvider.h>

#include <cstdint>

#include "Timing.h"

// ETW TraceLogging provider "AltTabPlus", GUID {f699e3b8-2652-53e2-cb2c-32938beecec9}
// (the standard name-based GUID, so tools can also refer to it as "*AltTabPlus").
//
// Record a trace (elevated prompt):
//   wpr -start <a .wprp profile that enables this provider> -filemode
//   ... use the app ...
//   wpr -stop trace.etl
// then open trace.etl in Windows Performance Analyzer.
//
// Events cost almost nothing when no trace session is listening, so they are safe on hot paths.
TRACELOGGING_DECLARE_PROVIDER(g_altTabPlusTraceProvider);

namespace AltTabPlus::Common::Tracing
{
    // Registers the provider. Call once at startup. Safe to call again.
    bool Register() noexcept;

    // Unregisters the provider. Must run before the process exits. Safe to call again.
    void Unregister() noexcept;

    bool IsRegistered() noexcept;

    // True when a trace session is currently listening (cheap; use to skip expensive event data).
    bool IsEnabled() noexcept;

    // Writes a "Duration" event (Name, Microseconds) when the scope ends.
    //   ScopedDuration trace("OverlayShow");
    class ScopedDuration
    {
    public:
        // name must outlive the object (a string literal is typical).
        explicit ScopedDuration(const char* name) noexcept : m_name(name) {}
        ~ScopedDuration();

        ScopedDuration(const ScopedDuration&)            = delete;
        ScopedDuration& operator=(const ScopedDuration&) = delete;

    private:
        const char* m_name;
        Stopwatch m_stopwatch;
    };

    // Writes a single "Duration" event for work that was timed elsewhere.
    void WriteDuration(const char* name, std::int64_t microseconds) noexcept;
}

// Writes a custom event. The name must be a string literal; fields use TraceLogging macros:
//   ATP_TRACE_EVENT("WindowListBuilt", TraceLoggingUInt32(count, "Count"));
#define ATP_TRACE_EVENT(eventName, ...) TraceLoggingWrite(g_altTabPlusTraceProvider, eventName, __VA_ARGS__)
