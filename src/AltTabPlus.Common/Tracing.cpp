#include "Tracing.h"

#include <mutex>

// {f699e3b8-2652-53e2-cb2c-32938beecec9}: EventSource-style GUID derived from the name "AltTabPlus".
TRACELOGGING_DEFINE_PROVIDER(g_altTabPlusTraceProvider, "AltTabPlus",
                             (0xf699e3b8, 0x2652, 0x53e2, 0xcb, 0x2c, 0x32, 0x93, 0x8b, 0xee, 0xce, 0xc9));

namespace AltTabPlus::Common::Tracing
{
    namespace
    {
        std::mutex g_mutex;
        bool g_registered = false;
    }

    bool Register() noexcept
    {
        std::lock_guard lock(g_mutex);
        if (!g_registered)
        {
            g_registered = SUCCEEDED(TraceLoggingRegister(g_altTabPlusTraceProvider));
        }
        return g_registered;
    }

    void Unregister() noexcept
    {
        std::lock_guard lock(g_mutex);
        if (g_registered)
        {
            TraceLoggingUnregister(g_altTabPlusTraceProvider);
            g_registered = false;
        }
    }

    bool IsRegistered() noexcept
    {
        std::lock_guard lock(g_mutex);
        return g_registered;
    }

    bool IsEnabled() noexcept
    {
        return TraceLoggingProviderEnabled(g_altTabPlusTraceProvider, 0, 0);
    }

    void WriteDuration(const char* name, std::int64_t microseconds) noexcept
    {
        ATP_TRACE_EVENT("Duration", TraceLoggingString(name, "Name"), TraceLoggingInt64(microseconds, "Microseconds"));
    }

    ScopedDuration::~ScopedDuration()
    {
        WriteDuration(m_name, m_stopwatch.ElapsedMicroseconds());
    }
}
