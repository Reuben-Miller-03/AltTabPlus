#include "Backoff.h"

namespace AltTabPlus::Integrations
{
    bool Backoff::Allowed(const std::wstring& app, Clock::time_point now) const
    {
        const auto found = m_apps.find(app);
        return found == m_apps.end() || now >= found->second.pausedUntil;
    }

    void Backoff::Succeeded(const std::wstring& app)
    {
        m_apps.erase(app);
    }

    bool Backoff::Failed(const std::wstring& app, Clock::time_point now)
    {
        auto& state = m_apps[app];
        if (++state.failures < m_failuresAllowed)
        {
            return false;
        }
        state.failures    = 0;
        state.pausedUntil = now + m_pause;
        return true;
    }
}
