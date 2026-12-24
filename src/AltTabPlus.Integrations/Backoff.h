#pragma once

#include <chrono>
#include <map>
#include <string>

namespace AltTabPlus::Integrations
{
    // An app that keeps timing out is left alone for a while
    // (three timeouts in a row skip it for 5 minutes), so a hung browser can't keep the Integrations
    // thread busy. Keyed by app (exe path). Pure; time comes in as a parameter.
    class Backoff
    {
    public:
        using Clock = std::chrono::steady_clock;

        explicit Backoff(int failuresAllowed = 3, std::chrono::seconds pause = std::chrono::minutes(5))
            : m_failuresAllowed(failuresAllowed), m_pause(pause)
        {
        }

        bool Allowed(const std::wstring& app, Clock::time_point now) const;
        void Succeeded(const std::wstring& app);
        // Returns true when this failure starts a pause.
        bool Failed(const std::wstring& app, Clock::time_point now);

    private:
        struct State
        {
            int failures = 0;
            Clock::time_point pausedUntil{};
        };
        int m_failuresAllowed;
        std::chrono::seconds m_pause;
        std::map<std::wstring, State> m_apps;
    };
}
