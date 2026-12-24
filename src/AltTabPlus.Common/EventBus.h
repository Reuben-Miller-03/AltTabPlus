#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <thread>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace AltTabPlus::Common
{
    class EventBus;

    // Keeps a handler subscribed. Destroying it (or calling Reset) unsubscribes.
    // Safe to outlive the bus.
    class [[nodiscard]] Subscription
    {
    public:
        Subscription() noexcept = default;
        ~Subscription() { Reset(); }

        Subscription(Subscription&& other) noexcept;
        Subscription& operator=(Subscription&& other) noexcept;
        Subscription(const Subscription&)            = delete;
        Subscription& operator=(const Subscription&) = delete;

        void Reset() noexcept;
        bool IsActive() const noexcept;

    private:
        friend class EventBus;
        Subscription(std::weak_ptr<void> bus, std::type_index type, std::uint64_t id) noexcept;

        std::weak_ptr<void> m_bus;
        std::type_index m_type = typeid(void);
        std::uint64_t m_id     = 0;
    };

    // Synchronous, typed publish/subscribe for one thread.
    // All calls must come from the owning thread (the one that created the bus, or the one
    // that last called BindToCurrentThread). To send events across threads, post them
    // through a queue to the owning thread and publish there.
    //
    //   struct WindowClosed { HWND hwnd; };
    //   auto sub = bus.Subscribe<WindowClosed>([](const WindowClosed& e) { ... });
    //   bus.Publish(WindowClosed{hwnd});
    //
    // Handlers run in subscription order. A handler may subscribe, unsubscribe or publish;
    // handlers added during a publish don't receive that event.
    class EventBus
    {
    public:
        EventBus();
        ~EventBus();

        EventBus(const EventBus&)            = delete;
        EventBus& operator=(const EventBus&) = delete;

        template <class Event> Subscription Subscribe(std::function<void(const Event&)> handler)
        {
            return SubscribeErased(typeid(Event), [handler = std::move(handler)](const void* event)
                                   { handler(*static_cast<const Event*>(event)); });
        }

        template <class Event> void Publish(const Event& event) { PublishErased(typeid(Event), &event); }

        template <class Event> std::size_t SubscriberCount() const { return SubscriberCountErased(typeid(Event)); }

        // Moves ownership to the calling thread, e.g. when the bus is built on one thread
        // and then handed to a worker thread that uses it from then on.
        void BindToCurrentThread() noexcept;

    private:
        friend class Subscription;

        struct Handler
        {
            std::uint64_t id = 0;
            std::function<void(const void*)> invoke;
            bool alive = true;
        };

        struct Impl
        {
            std::thread::id owner = std::this_thread::get_id();
            // deque: appending during a publish never moves the handler that is running.
            std::unordered_map<std::type_index, std::deque<Handler>> handlers;
            std::uint64_t nextId = 1;
            int dispatchDepth    = 0;
            bool needsCompaction = false;

            void Remove(std::type_index type, std::uint64_t id) noexcept;
            void Compact() noexcept;
        };

        Subscription SubscribeErased(std::type_index type, std::function<void(const void*)> invoke);
        void PublishErased(std::type_index type, const void* event);
        std::size_t SubscriberCountErased(std::type_index type) const;
        void CheckThread() const noexcept;

        std::shared_ptr<Impl> m_impl;
    };
}
