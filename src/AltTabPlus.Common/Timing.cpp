#include "Timing.h"

#include "Log.h"

namespace AltTabPlus::Common
{
    ScopedTimer::ScopedTimer(const char* name, Stopwatch::Duration budget, OverBudgetCallback onOverBudget)
        : m_name(name), m_budget(budget), m_onOverBudget(std::move(onOverBudget))
    {
    }

    ScopedTimer::~ScopedTimer()
    {
        const auto elapsed = m_stopwatch.Elapsed();
        if (elapsed <= m_budget)
        {
            return;
        }
        if (m_onOverBudget)
        {
            m_onOverBudget(m_name, elapsed, m_budget);
            return;
        }
        ATP_LOG_WARN("{} took {:.3f} ms (budget {:.3f} ms)", m_name,
                     std::chrono::duration<double, std::milli>(elapsed).count(),
                     std::chrono::duration<double, std::milli>(m_budget).count());
    }
}
