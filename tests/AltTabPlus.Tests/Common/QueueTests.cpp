#include <gtest/gtest.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "AltTabPlus.Common/Queues.h"

using namespace AltTabPlus::Common;

// ---- SpscQueue --------------------------------------------------------------------------

TEST(SpscQueue, CapacityRoundsUpToPowerOfTwo)
{
    EXPECT_EQ(SpscQueue<int>(5).Capacity(), 8u);
    EXPECT_EQ(SpscQueue<int>(64).Capacity(), 64u);
}

TEST(SpscQueue, PopsInPushOrder)
{
    SpscQueue<int> queue(8);
    EXPECT_TRUE(queue.IsEmpty());
    for (int i = 0; i < 5; ++i)
    {
        EXPECT_TRUE(queue.TryPush(i));
    }
    for (int i = 0; i < 5; ++i)
    {
        EXPECT_EQ(queue.TryPop(), i);
    }
    EXPECT_FALSE(queue.TryPop().has_value());
}

TEST(SpscQueue, RejectsPushWhenFull)
{
    SpscQueue<int> queue(4);
    for (int i = 0; i < 4; ++i)
    {
        EXPECT_TRUE(queue.TryPush(i));
    }
    EXPECT_FALSE(queue.TryPush(99));
    EXPECT_EQ(queue.TryPop(), 0);
    EXPECT_TRUE(queue.TryPush(4));
}

TEST(SpscQueue, WrapsAroundManyTimes)
{
    SpscQueue<int> queue(4);
    for (int i = 0; i < 1000; ++i)
    {
        ASSERT_TRUE(queue.TryPush(i));
        ASSERT_EQ(queue.TryPop(), i);
    }
}

TEST(SpscQueue, HoldsMoveOnlyTypes)
{
    SpscQueue<std::unique_ptr<std::string>> queue(4);
    EXPECT_TRUE(queue.TryPush(std::make_unique<std::string>("hello")));
    auto value = queue.TryPop();
    ASSERT_TRUE(value.has_value());
    EXPECT_EQ(**value, "hello");
}

TEST(SpscQueue, TwoThreadsKeepOrderAndLoseNothing)
{
    constexpr std::uint64_t kCount = 1'000'000;
    SpscQueue<std::uint64_t> queue(1024);

    std::thread producer(
        [&]
        {
            for (std::uint64_t i = 0; i < kCount; ++i)
            {
                while (!queue.TryPush(i))
                {
                    std::this_thread::yield();
                }
            }
        });

    std::uint64_t expected = 0;
    while (expected < kCount)
    {
        if (auto value = queue.TryPop())
        {
            ASSERT_EQ(*value, expected);
            ++expected;
        }
        else
        {
            std::this_thread::yield();
        }
    }
    producer.join();
    EXPECT_TRUE(queue.IsEmpty());
}

// ---- MpscQueue --------------------------------------------------------------------------

TEST(MpscQueue, PopsInPushOrderFromOneThread)
{
    MpscQueue<int> queue(8);
    for (int i = 0; i < 8; ++i)
    {
        EXPECT_TRUE(queue.TryPush(i));
    }
    EXPECT_FALSE(queue.TryPush(8)) << "full";
    for (int i = 0; i < 8; ++i)
    {
        EXPECT_EQ(queue.TryPop(), i);
    }
    EXPECT_FALSE(queue.TryPop().has_value());
}

TEST(MpscQueue, WrapsAroundManyTimes)
{
    MpscQueue<int> queue(2);
    for (int i = 0; i < 1000; ++i)
    {
        ASSERT_TRUE(queue.TryPush(i));
        ASSERT_EQ(queue.TryPop(), i);
    }
}

TEST(MpscQueue, ManyProducersLoseNothingAndKeepPerProducerOrder)
{
    constexpr int kProducers         = 4;
    constexpr std::uint32_t kPerProd = 200'000;
    MpscQueue<std::uint64_t> queue(1024);

    std::vector<std::thread> producers;
    for (int p = 0; p < kProducers; ++p)
    {
        producers.emplace_back(
            [&queue, p]
            {
                for (std::uint32_t i = 0; i < kPerProd; ++i)
                {
                    const std::uint64_t value = (static_cast<std::uint64_t>(p) << 32) | i;
                    while (!queue.TryPush(value))
                    {
                        std::this_thread::yield();
                    }
                }
            });
    }

    std::vector<std::uint32_t> next(kProducers, 0);
    std::uint64_t received = 0;
    while (received < static_cast<std::uint64_t>(kProducers) * kPerProd)
    {
        if (auto value = queue.TryPop())
        {
            const auto producer = static_cast<int>(*value >> 32);
            const auto index    = static_cast<std::uint32_t>(*value & 0xFFFFFFFFu);
            ASSERT_LT(producer, kProducers);
            ASSERT_EQ(index, next[producer]) << "producer " << producer << " out of order";
            ++next[producer];
            ++received;
        }
        else
        {
            std::this_thread::yield();
        }
    }
    for (auto& t : producers)
    {
        t.join();
    }
    EXPECT_FALSE(queue.TryPop().has_value());
}
