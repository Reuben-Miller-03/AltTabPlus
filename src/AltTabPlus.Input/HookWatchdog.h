#pragma once

#include <cstdint>

namespace AltTabPlus::Input
{
    // Detects a keyboard hook that Windows silently removed (e.g. after a slow callback, or
    // across some session changes). There is no API to ask whether a hook is still installed,
    // so on each timer tick:
    //  - if the user produced input (GetLastInputInfo moved) but the hook saw no key events,
    //    send a probe key that only our hook recognises;
    //  - on the next tick, if the probe never arrived, reinstall the hook.
    // Nothing happens while the user is idle, so the probe never keeps the PC awake. The
    // probe's own input is absorbed so it doesn't trigger another probe.
    // Pure logic; the input thread feeds it observations and acts on the result.
    class HookWatchdog
    {
    public:
        enum class Action
        {
            None,
            SendProbe,
            Reinstall,
        };

        struct Observation
        {
            std::uint32_t lastInputTick  = 0; // GetLastInputInfo().dwTime
            std::uint64_t hookEventCount = 0; // real (non-probe) key events the hook has seen
        };

        Action OnTick(const Observation& observation) noexcept;
        void OnProbeSeen() noexcept { m_probeSeen = true; }
        bool ProbePending() const noexcept { return m_probePending; }

    private:
        bool m_initialized  = false;
        bool m_probePending = false;
        bool m_probeSeen    = false;
        Observation m_last;
    };
}
