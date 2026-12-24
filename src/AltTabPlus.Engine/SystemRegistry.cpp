#include "SystemRegistry.h"

#include <exception>
#include <functional>

#include "AltTabPlus.Common/Log.h"

namespace AltTabPlus::Engine
{
    std::string_view ToString(SystemState state) noexcept
    {
        switch (state)
        {
        case SystemState::Registered: return "registered";
        case SystemState::Running:    return "running";
        case SystemState::Failed:     return "failed";
        case SystemState::Skipped:    return "skipped";
        case SystemState::Stopped:    return "stopped";
        }
        return "unknown";
    }

    void SystemRegistry::Add(ISystem& system)
    {
        m_entries.push_back(Entry{&system, SystemState::Registered});
    }

    SystemRegistry::Entry* SystemRegistry::Find(std::string_view name)
    {
        for (auto& entry : m_entries)
        {
            if (entry.system->Name() == name)
            {
                return &entry;
            }
        }
        return nullptr;
    }

    const SystemRegistry::Entry* SystemRegistry::Find(std::string_view name) const
    {
        return const_cast<SystemRegistry*>(this)->Find(name);
    }

    SystemState SystemRegistry::State(std::string_view name) const
    {
        const Entry* entry = Find(name);
        return entry ? entry->state : SystemState::Registered;
    }

    std::vector<std::string_view> SystemRegistry::StartOrder() const
    {
        std::vector<std::string_view> names;
        for (std::size_t index : m_order)
        {
            names.push_back(m_entries[index].system->Name());
        }
        return names;
    }

    bool SystemRegistry::Sort(std::vector<std::size_t>& order)
    {
        // Depth-first topological sort; registration order breaks ties, so the result is stable.
        enum class Mark
        {
            None,
            Visiting,
            Done
        };
        std::vector<Mark> marks(m_entries.size(), Mark::None);
        bool ok = true;

        std::function<void(std::size_t)> visit = [&](std::size_t index)
        {
            if (marks[index] == Mark::Done || !ok)
            {
                return;
            }
            if (marks[index] == Mark::Visiting)
            {
                m_errors.push_back("Dependency cycle involving " + std::string(m_entries[index].system->Name()));
                ok = false;
                return;
            }
            marks[index] = Mark::Visiting;
            for (std::string_view dependency : m_entries[index].system->Dependencies())
            {
                std::size_t found = m_entries.size();
                for (std::size_t i = 0; i < m_entries.size(); ++i)
                {
                    if (m_entries[i].system->Name() == dependency)
                    {
                        found = i;
                    }
                }
                if (found == m_entries.size())
                {
                    m_errors.push_back(std::string(m_entries[index].system->Name()) + " depends on unknown system " +
                                       std::string(dependency));
                    ok = false;
                    return;
                }
                visit(found);
            }
            marks[index] = Mark::Done;
            order.push_back(index);
        };

        for (std::size_t i = 0; i < m_entries.size(); ++i)
        {
            for (std::size_t j = 0; j < i; ++j)
            {
                if (m_entries[i].system->Name() == m_entries[j].system->Name())
                {
                    m_errors.push_back("Two systems are named " + std::string(m_entries[i].system->Name()));
                    return false;
                }
            }
        }
        for (std::size_t i = 0; i < m_entries.size() && ok; ++i)
        {
            visit(i);
        }
        return ok;
    }

    bool SystemRegistry::StartAll()
    {
        m_errors.clear();
        m_order.clear();
        if (!Sort(m_order))
        {
            for (const auto& error : m_errors)
            {
                ATP_LOG_ERROR("Engine: {}", error);
            }
            m_order.clear();
            return false;
        }

        for (std::size_t index : m_order)
        {
            Entry& entry = m_entries[index];
            const std::string name(entry.system->Name());

            bool dependenciesRunning = true;
            for (std::string_view dependency : entry.system->Dependencies())
            {
                dependenciesRunning &= Find(dependency)->state == SystemState::Running;
            }

            bool started                   = false;
            const std::size_t errorsBefore = m_errors.size();
            if (dependenciesRunning)
            {
                try
                {
                    started = entry.system->Start();
                }
                catch (const std::exception& e)
                {
                    m_errors.push_back(name + " threw while starting: " + e.what());
                }
                catch (...)
                {
                    m_errors.push_back(name + " threw while starting");
                }
                entry.state = started ? SystemState::Running : SystemState::Failed;
                if (!started && m_errors.size() == errorsBefore)
                {
                    m_errors.push_back(name + " failed to start");
                }
            }
            else
            {
                entry.state = SystemState::Skipped;
                m_errors.push_back(name + " skipped because a dependency isn't running");
            }

            if (started)
            {
                m_started.push_back(index);
                ATP_LOG_INFO("Engine: {} started", name);
                continue;
            }
            if (entry.system->IsRequired())
            {
                ATP_LOG_ERROR("Engine: required system {} is not running; stopping", name);
                StopAll();
                return false;
            }
            ATP_LOG_WARN("Engine: optional system {} is not running", name);
        }
        return true;
    }

    void SystemRegistry::StopAll()
    {
        for (auto it = m_started.rbegin(); it != m_started.rend(); ++it)
        {
            Entry& entry = m_entries[*it];
            try
            {
                entry.system->Stop();
            }
            catch (const std::exception& e)
            {
                ATP_LOG_ERROR("Engine: {} threw while stopping: {}", entry.system->Name(), e.what());
            }
            catch (...)
            {
                ATP_LOG_ERROR("Engine: {} threw while stopping", entry.system->Name());
            }
            entry.state = SystemState::Stopped;
        }
        m_started.clear();
    }
}
