#pragma once

#include <atomic>
#include <bit>
#include <cstddef>
#include <memory>
#include <new>
#include <optional>
#include <type_traits>
#include <utility>

#include "Assert.h"

// C4324 "structure was padded due to alignment specifier": the padding is deliberate (cache-line
// separation of producer and consumer counters).
#pragma warning(push)
#pragma warning(disable : 4324)

namespace AltTabPlus::Common
{
    namespace Detail
    {
        // Keeps hot atomics on separate cache lines so producer and consumer don't contend.
        inline constexpr std::size_t kCacheLine = 64;

        inline std::size_t RoundUpToPowerOfTwo(std::size_t value)
        {
            ATP_ASSERT_MSG(value >= 2, "queue capacity must be at least 2");
            return std::bit_ceil(value < 2 ? std::size_t{2} : value);
        }
    }

    // Bounded lock-free queue for exactly one producer thread and one consumer thread.
    // Never allocates after construction and never blocks: TryPush fails when full,
    // TryPop returns nothing when empty. Capacity is rounded up to a power of two.
    template <class T> class SpscQueue
    {
        static_assert(std::is_default_constructible_v<T> && std::is_move_assignable_v<T>,
                      "SpscQueue elements must be default-constructible and move-assignable");

    public:
        explicit SpscQueue(std::size_t capacity)
            : m_capacity(Detail::RoundUpToPowerOfTwo(capacity)), m_mask(m_capacity - 1),
              m_slots(std::make_unique<T[]>(m_capacity))
        {
        }

        SpscQueue(const SpscQueue&)            = delete;
        SpscQueue& operator=(const SpscQueue&) = delete;

        // Producer thread only.
        bool TryPush(T value) noexcept(std::is_nothrow_move_assignable_v<T>)
        {
            const std::size_t tail = m_tail.load(std::memory_order_relaxed);
            if (tail - m_cachedHead == m_capacity)
            {
                m_cachedHead = m_head.load(std::memory_order_acquire);
                if (tail - m_cachedHead == m_capacity)
                {
                    return false;
                }
            }
            m_slots[tail & m_mask] = std::move(value);
            m_tail.store(tail + 1, std::memory_order_release);
            return true;
        }

        // Consumer thread only.
        std::optional<T> TryPop() noexcept(std::is_nothrow_move_constructible_v<T>)
        {
            const std::size_t head = m_head.load(std::memory_order_relaxed);
            if (head == m_cachedTail)
            {
                m_cachedTail = m_tail.load(std::memory_order_acquire);
                if (head == m_cachedTail)
                {
                    return std::nullopt;
                }
            }
            std::optional<T> value(std::move(m_slots[head & m_mask]));
            m_head.store(head + 1, std::memory_order_release);
            return value;
        }

        // Approximate when called while the other side is active.
        bool IsEmpty() const noexcept
        {
            return m_head.load(std::memory_order_acquire) == m_tail.load(std::memory_order_acquire);
        }

        std::size_t Capacity() const noexcept { return m_capacity; }

    private:
        const std::size_t m_capacity;
        const std::size_t m_mask;
        std::unique_ptr<T[]> m_slots;

        alignas(Detail::kCacheLine) std::atomic<std::size_t> m_head{0}; // written by consumer
        std::size_t m_cachedTail = 0;                                   // consumer's view of tail
        alignas(Detail::kCacheLine) std::atomic<std::size_t> m_tail{0}; // written by producer
        std::size_t m_cachedHead = 0;                                   // producer's view of head
    };

    // Bounded lock-free queue for any number of producer threads and one consumer thread
    // (Dmitry Vyukov's bounded queue, which is also safe with several consumers).
    // Never allocates after construction and never blocks. Capacity is rounded up to a
    // power of two.
    template <class T> class MpscQueue
    {
        static_assert(std::is_default_constructible_v<T> && std::is_move_assignable_v<T>,
                      "MpscQueue elements must be default-constructible and move-assignable");

    public:
        explicit MpscQueue(std::size_t capacity)
            : m_capacity(Detail::RoundUpToPowerOfTwo(capacity)), m_mask(m_capacity - 1),
              m_cells(std::make_unique<Cell[]>(m_capacity))
        {
            for (std::size_t i = 0; i < m_capacity; ++i)
            {
                m_cells[i].sequence.store(i, std::memory_order_relaxed);
            }
        }

        MpscQueue(const MpscQueue&)            = delete;
        MpscQueue& operator=(const MpscQueue&) = delete;

        // Any thread.
        bool TryPush(T value) noexcept(std::is_nothrow_move_assignable_v<T>)
        {
            std::size_t position = m_enqueue.load(std::memory_order_relaxed);
            Cell* cell           = nullptr;
            for (;;)
            {
                cell                       = &m_cells[position & m_mask];
                const std::size_t sequence = cell->sequence.load(std::memory_order_acquire);
                const auto difference = static_cast<std::ptrdiff_t>(sequence) - static_cast<std::ptrdiff_t>(position);
                if (difference == 0)
                {
                    if (m_enqueue.compare_exchange_weak(position, position + 1, std::memory_order_relaxed))
                    {
                        break;
                    }
                }
                else if (difference < 0)
                {
                    return false; // full
                }
                else
                {
                    position = m_enqueue.load(std::memory_order_relaxed);
                }
            }
            cell->value = std::move(value);
            cell->sequence.store(position + 1, std::memory_order_release);
            return true;
        }

        // Consumer thread.
        std::optional<T> TryPop() noexcept(std::is_nothrow_move_constructible_v<T>)
        {
            std::size_t position = m_dequeue.load(std::memory_order_relaxed);
            Cell* cell           = nullptr;
            for (;;)
            {
                cell                       = &m_cells[position & m_mask];
                const std::size_t sequence = cell->sequence.load(std::memory_order_acquire);
                const auto difference =
                    static_cast<std::ptrdiff_t>(sequence) - static_cast<std::ptrdiff_t>(position + 1);
                if (difference == 0)
                {
                    if (m_dequeue.compare_exchange_weak(position, position + 1, std::memory_order_relaxed))
                    {
                        break;
                    }
                }
                else if (difference < 0)
                {
                    return std::nullopt; // empty
                }
                else
                {
                    position = m_dequeue.load(std::memory_order_relaxed);
                }
            }
            std::optional<T> value(std::move(cell->value));
            cell->sequence.store(position + m_capacity, std::memory_order_release);
            return value;
        }

        std::size_t Capacity() const noexcept { return m_capacity; }

    private:
        struct Cell
        {
            std::atomic<std::size_t> sequence{0};
            T value{};
        };

        const std::size_t m_capacity;
        const std::size_t m_mask;
        std::unique_ptr<Cell[]> m_cells;
        alignas(Detail::kCacheLine) std::atomic<std::size_t> m_enqueue{0};
        alignas(Detail::kCacheLine) std::atomic<std::size_t> m_dequeue{0};
    };
}

#pragma warning(pop)
