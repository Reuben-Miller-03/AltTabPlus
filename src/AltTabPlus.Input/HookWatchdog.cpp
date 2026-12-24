#include "HookWatchdog.h"

namespace AltTabPlus::Input
{
    HookWatchdog::Action HookWatchdog::OnTick(const Observation& observation) noexcept
    {
        if (!m_initialized)
        {
            m_initialized = true;
            m_last        = observation;
            return Action::None;
        }

        if (m_probePending)
        {
            // Absorb the probe's own input so it doesn't look like new user activity.
            m_probePending = false;
            m_last         = observation;
            return m_probeSeen ? Action::None : Action::Reinstall;
        }

        const bool userInput  = observation.lastInputTick != m_last.lastInputTick;
        const bool hookActive = observation.hookEventCount != m_last.hookEventCount;
        m_last                = observation;
        if (userInput && !hookActive)
        {
            m_probePending = true;
            m_probeSeen    = false;
            return Action::SendProbe;
        }
        return Action::None;
    }
}
