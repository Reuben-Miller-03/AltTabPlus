#pragma once

#include <chrono>
#include <cstdint>
#include <functional>

namespace AltTabPlus::Common
{
    // Measures elapsed time with the high-resolution monotonic clock (QueryPerformanceCounter).
    class Stopwatch
    {
    public:
        using Clock    = std::chrono::steady_clock;
        using Duration = Clock::duration;

        Stopwatch() noexcept : m_start(Clock::now()) {}

        void Restart() noexcept { m_start = Clock::now(); }

        Duration Elapsed() const noexcept { return Clock::now() - m_start; }

        std::int64_t ElapsedMicroseconds() const noexcept
        {
            return std::chrono::duration_cast<std::chrono::microseconds>(Elapsed()).count();
        }

        double ElapsedMilliseconds() const noexcept
        {
            return std::chrono::duration<double, std::milli>(Elapsed()).count();
        }

    private:
        Clock::time_point m_start;
    };

    // Times a scope and reports if it took longer than its budget.
    // By default an overrun is logged as a warning; pass a callback to handle it yourself.
    //
    //   ScopedTimer timer("BuildSnapshot", std::chrono::milliseconds(2));
    class ScopedTimer
    {
    public:
        using OverBudgetCallback =
            std::function<void(const char* name, Stopwatch::Duration elapsed, Stopwatch::Duration budget)>;

        // name must outlive the timer (a string literal is typical).
        ScopedTimer(const char* name, Stopwatch::Duration budget, OverBudgetCallback onOverBudget = nullptr);
        ~ScopedTimer();

        ScopedTimer(const ScopedTimer&)            = delete;
        ScopedTimer& operator=(const ScopedTimer&) = delete;

        Stopwatch::Duration Elapsed() const noexcept { return m_stopwatch.Elapsed(); }

    private:
        const char* m_name;
        Stopwatch::Duration m_budget;
        OverBudgetCallback m_onOverBudget;
        Stopwatch m_stopwatch;
    };
}
