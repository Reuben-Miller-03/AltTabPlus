#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace AltTabPlus::Engine
{
    // One engine subsystem (input, window model, switcher, …) with an explicit lifecycle.
    class ISystem
    {
    public:
        virtual ~ISystem() = default;

        virtual std::string_view Name() const = 0;
        // Names of systems that must be running before this one starts.
        virtual std::vector<std::string_view> Dependencies() const { return {}; }
        // A required system failing to start stops the whole engine; an optional one is
        // skipped (with its dependents) and the rest carry on.
        virtual bool IsRequired() const { return true; }

        virtual bool Start() = 0;
        // Called only for systems whose Start succeeded, in reverse start order.
        virtual void Stop() = 0;
    };

    enum class SystemState
    {
        Registered,
        Running,
        Failed,  // Start returned false or threw
        Skipped, // a dependency failed or was skipped
        Stopped,
    };

    std::string_view ToString(SystemState state) noexcept;

    // Starts systems in dependency order and stops them in reverse. Single-threaded: call
    // everything from the engine thread.
    class SystemRegistry
    {
    public:
        SystemRegistry() = default;
        ~SystemRegistry() { StopAll(); }

        SystemRegistry(const SystemRegistry&)            = delete;
        SystemRegistry& operator=(const SystemRegistry&) = delete;

        // Not owned; must outlive the registry's StopAll.
        void Add(ISystem& system);

        // Returns false if the order can't be resolved (unknown dependency, cycle, duplicate
        // name) or a required system fails. On failure everything already started is stopped.
        bool StartAll();

        // Stops running systems in reverse start order. Safe to call more than once.
        void StopAll();

        SystemState State(std::string_view name) const;
        // Problems from the last StartAll (for logs and diagnostics).
        const std::vector<std::string>& Errors() const noexcept { return m_errors; }
        // The order StartAll used (after a successful sort).
        std::vector<std::string_view> StartOrder() const;

    private:
        struct Entry
        {
            ISystem* system   = nullptr;
            SystemState state = SystemState::Registered;
        };

        bool Sort(std::vector<std::size_t>& order);
        Entry* Find(std::string_view name);
        const Entry* Find(std::string_view name) const;

        std::vector<Entry> m_entries;
        std::vector<std::size_t> m_started; // indices, in start order
        std::vector<std::size_t> m_order;
        std::vector<std::string> m_errors;
    };
}
