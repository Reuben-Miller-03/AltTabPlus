#pragma once

#include <source_location>
#include <string>

#include <fmt/format.h>

namespace AltTabPlus::Common
{
    struct AssertionFailure
    {
        const char* expression = "";
        std::string message;
        std::source_location location;
    };

    // Called for every failed assertion. The default handler logs a critical message and,
    // when a debugger is attached, breaks into it. Execution then continues: assertions
    // stay on in Release builds and never terminate the process.
    using AssertionHandler = void (*)(const AssertionFailure& failure);

    // Installs a handler (e.g. in tests). Pass nullptr to restore the default.
    // Returns the previous handler. Not thread-safe against concurrent assertion failures.
    AssertionHandler SetAssertionHandler(AssertionHandler handler) noexcept;

    void ReportAssertionFailure(const char* expression, std::string message,
                                std::source_location location = std::source_location::current());

    namespace Detail
    {
        inline bool Verify(bool condition, const char* expression,
                           std::source_location location = std::source_location::current())
        {
            if (!condition) [[unlikely]]
            {
                ReportAssertionFailure(expression, {}, location);
            }
            return condition;
        }
    }
}

// ATP_ASSERT(cond): reports if cond is false, then carries on.
#define ATP_ASSERT(condition)                                                                                          \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition)) [[unlikely]]                                                                                 \
        {                                                                                                              \
            ::AltTabPlus::Common::ReportAssertionFailure(#condition, {});                                              \
        }                                                                                                              \
    } while (false)

// ATP_ASSERT_MSG(cond, "fmt {}", args...): as ATP_ASSERT with a formatted message.
#define ATP_ASSERT_MSG(condition, ...)                                                                                 \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition)) [[unlikely]]                                                                                 \
        {                                                                                                              \
            ::AltTabPlus::Common::ReportAssertionFailure(#condition, ::fmt::format(__VA_ARGS__));                      \
        }                                                                                                              \
    } while (false)

// ATP_VERIFY(cond): an expression that reports if cond is false and evaluates to cond,
// for guard clauses: if (!ATP_VERIFY(hwnd != nullptr)) return;
#define ATP_VERIFY(condition) ::AltTabPlus::Common::Detail::Verify(static_cast<bool>(condition), #condition)
