#include "Assert.h"

#include <Windows.h>

#include <atomic>

#include "Log.h"

namespace AltTabPlus::Common
{
    namespace
    {
        void DefaultHandler(const AssertionFailure& failure)
        {
            if (failure.message.empty())
            {
                Log::Logger().log(spdlog::source_loc{failure.location.file_name(),
                                                     static_cast<int>(failure.location.line()),
                                                     failure.location.function_name()},
                                  spdlog::level::critical, "Assertion failed: {}", failure.expression);
            }
            else
            {
                Log::Logger().log(
                    spdlog::source_loc{failure.location.file_name(), static_cast<int>(failure.location.line()),
                                       failure.location.function_name()},
                    spdlog::level::critical, "Assertion failed: {} ({})", failure.expression, failure.message);
            }
            if (IsDebuggerPresent())
            {
                __debugbreak();
            }
        }

        std::atomic<AssertionHandler> g_handler{&DefaultHandler};
    }

    AssertionHandler SetAssertionHandler(AssertionHandler handler) noexcept
    {
        return g_handler.exchange(handler ? handler : &DefaultHandler);
    }

    void ReportAssertionFailure(const char* expression, std::string message, std::source_location location)
    {
        AssertionFailure failure{expression, std::move(message), location};
        g_handler.load()(failure);
    }
}
