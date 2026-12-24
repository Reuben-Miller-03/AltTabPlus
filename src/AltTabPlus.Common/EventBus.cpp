#include "EventBus.h"

#include <algorithm>

#include "Assert.h"

namespace AltTabPlus::Common
{
    // ---- Subscription -------------------------------------------------------------------

    Subscription::Subscription(std::weak_ptr<void> bus, std::type_index type, std::uint64_t id) noexcept
        : m_bus(std::move(bus)), m_type(type), m_id(id)
    {
    }

    Subscription::Subscription(Subscription&& other) noexcept
        : m_bus(std::move(other.m_bus)), m_type(other.m_type), m_id(std::exchange(other.m_id, 0))
    {
    }

    Subscription& Subscription::operator=(Subscription&& other) noexcept
    {
        if (this != &other)
        {
            Reset();
            m_bus  = std::move(other.m_bus);
            m_type = other.m_type;
            m_id   = std::exchange(other.m_id, 0);
        }
        return *this;
    }

    void Subscription::Reset() noexcept
    {
        if (m_id == 0)
        {
            return;
        }
        if (auto bus = std::static_pointer_cast<EventBus::Impl>(m_bus.lock()))
        {
            ATP_ASSERT_MSG(std::this_thread::get_id() == bus->owner,
                           "Subscription reset on a thread that doesn't own the EventBus");
            bus->Remove(m_type, m_id);
        }
        m_bus.reset();
        m_id = 0;
    }

    bool Subscription::IsActive() const noexcept
    {
        return m_id != 0 && !m_bus.expired();
    }

    // ---- EventBus::Impl -----------------------------------------------------------------

    void EventBus::Impl::Remove(std::type_index type, std::uint64_t id) noexcept
    {
        auto found = handlers.find(type);
        if (found == handlers.end())
        {
            return;
        }
        auto& list   = found->second;
        auto handler = std::find_if(list.begin(), list.end(), [id](const Handler& h) { return h.id == id && h.alive; });
        if (handler == list.end())
        {
            return;
        }
        if (dispatchDepth > 0)
        {
            // A publish is iterating this list; erase once it finishes.
            handler->alive  = false;
            needsCompaction = true;
        }
        else
        {
            list.erase(handler);
            if (list.empty())
            {
                handlers.erase(found);
            }
        }
    }

    void EventBus::Impl::Compact() noexcept
    {
        for (auto it = handlers.begin(); it != handlers.end();)
        {
            auto& list = it->second;
            list.erase(std::remove_if(list.begin(), list.end(), [](const Handler& h) { return !h.alive; }), list.end());
            it = list.empty() ? handlers.erase(it) : std::next(it);
        }
        needsCompaction = false;
    }

    // ---- EventBus -----------------------------------------------------------------------

    EventBus::EventBus() : m_impl(std::make_shared<Impl>()) {}

    EventBus::~EventBus()
    {
        CheckThread();
    }

    void EventBus::BindToCurrentThread() noexcept
    {
        m_impl->owner = std::this_thread::get_id();
    }

    void EventBus::CheckThread() const noexcept
    {
        ATP_ASSERT_MSG(std::this_thread::get_id() == m_impl->owner, "EventBus used from a thread that doesn't own it");
    }

    Subscription EventBus::SubscribeErased(std::type_index type, std::function<void(const void*)> invoke)
    {
        CheckThread();
        const std::uint64_t id = m_impl->nextId++;
        m_impl->handlers[type].push_back(Handler{id, std::move(invoke), true});
        return Subscription(std::weak_ptr<void>(m_impl), type, id);
    }

    void EventBus::PublishErased(std::type_index type, const void* event)
    {
        CheckThread();
        // Keep the state alive even if a handler destroys the bus.
        const std::shared_ptr<Impl> impl = m_impl;
        auto found                       = impl->handlers.find(type);
        if (found == impl->handlers.end())
        {
            return;
        }

        struct DepthGuard
        {
            Impl& impl;
            explicit DepthGuard(Impl& i) : impl(i) { ++impl.dispatchDepth; }
            ~DepthGuard()
            {
                if (--impl.dispatchDepth == 0 && impl.needsCompaction)
                {
                    impl.Compact();
                }
            }
        } guard(*impl);

        // Handlers added while publishing are appended past `count` and skipped for this event.
        auto& list              = found->second;
        const std::size_t count = list.size();
        for (std::size_t i = 0; i < count; ++i)
        {
            Handler& handler = list[i];
            if (handler.alive)
            {
                handler.invoke(event);
            }
        }
    }

    std::size_t EventBus::SubscriberCountErased(std::type_index type) const
    {
        CheckThread();
        auto found = m_impl->handlers.find(type);
        if (found == m_impl->handlers.end())
        {
            return 0;
        }
        return static_cast<std::size_t>(
            std::count_if(found->second.begin(), found->second.end(), [](const Handler& h) { return h.alive; }));
    }
}
