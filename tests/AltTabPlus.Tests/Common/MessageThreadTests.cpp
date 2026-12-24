#include <gtest/gtest.h>

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <future>
#include <stdexcept>
#include <vector>

#include "AltTabPlus.Common/MessageThread.h"
#include "AltTabPlus.Common/Queues.h"

using namespace AltTabPlus::Common;
using namespace std::chrono_literals;

namespace
{
    // Runs a task on the thread and waits for its result.
    template <class F> auto RunOn(MessageThread& thread, F function)
    {
        using Result = decltype(function());
        auto promise = std::make_shared<std::promise<Result>>();
        auto future  = promise->get_future();
        EXPECT_TRUE(thread.Post([promise, function] { promise->set_value(function()); }));
        EXPECT_EQ(future.wait_for(5s), std::future_status::ready);
        return future.get();
    }
}

TEST(MessageThread, StartsAndStops)
{
    MessageThread thread("Test");
    EXPECT_FALSE(thread.IsRunning());
    ASSERT_TRUE(thread.Start());
    EXPECT_TRUE(thread.IsRunning());
    EXPECT_NE(thread.ThreadId(), 0u);
    EXPECT_FALSE(thread.IsCurrentThread());
    thread.Stop();
    EXPECT_FALSE(thread.IsRunning());
    thread.Stop(); // second stop is harmless
}

TEST(MessageThread, CanRestartAfterStop)
{
    MessageThread thread("Test");
    ASSERT_TRUE(thread.Start());
    thread.Stop();
    ASSERT_TRUE(thread.Start());
    EXPECT_TRUE(RunOn(thread, [] { return true; }));
}

TEST(MessageThread, PostedTasksRunOnTheThreadInOrder)
{
    MessageThread thread("Test");
    ASSERT_TRUE(thread.Start());
    std::vector<int> order;
    for (int i = 0; i < 100; ++i)
    {
        ASSERT_TRUE(thread.Post([&order, i] { order.push_back(i); }));
    }
    const DWORD ranOn = RunOn(thread, [] { return GetCurrentThreadId(); });
    EXPECT_EQ(ranOn, thread.ThreadId());
    thread.Stop();
    ASSERT_EQ(order.size(), 100u);
    for (int i = 0; i < 100; ++i)
    {
        EXPECT_EQ(order[i], i);
    }
}

TEST(MessageThread, StopRunsTasksPostedBeforeIt)
{
    MessageThread thread("Test");
    ASSERT_TRUE(thread.Start());
    std::atomic<int> ran{0};
    for (int i = 0; i < 1000; ++i)
    {
        thread.Post([&] { ++ran; });
    }
    thread.Stop();
    EXPECT_EQ(ran.load(), 1000);
}

TEST(MessageThread, PostAndWakeFailWhenNotRunning)
{
    MessageThread thread("Test");
    EXPECT_FALSE(thread.Post([] {}));
    EXPECT_FALSE(thread.Wake());
    ASSERT_TRUE(thread.Start());
    thread.Stop();
    EXPECT_FALSE(thread.Post([] {}));
    EXPECT_FALSE(thread.Wake());
}

TEST(MessageThread, OnStartAndOnStopRunOnTheThread)
{
    MessageThread thread("Test");
    DWORD startThread = 0, stopThread = 0;
    MessageThread::Callbacks callbacks;
    callbacks.onStart = [&]
    {
        startThread = GetCurrentThreadId();
        return true;
    };
    callbacks.onStop = [&] { stopThread = GetCurrentThreadId(); };
    ASSERT_TRUE(thread.Start(callbacks));
    const DWORD id = thread.ThreadId();
    thread.Stop();
    EXPECT_EQ(startThread, id);
    EXPECT_EQ(stopThread, id);
    EXPECT_NE(id, GetCurrentThreadId());
}

TEST(MessageThread, FailingOnStartAbortsStartup)
{
    MessageThread thread("Test");
    bool stopped = false;
    MessageThread::Callbacks callbacks;
    callbacks.onStart = [] { return false; };
    callbacks.onStop  = [&] { stopped = true; };
    EXPECT_FALSE(thread.Start(callbacks));
    EXPECT_FALSE(thread.IsRunning());
    EXPECT_FALSE(stopped) << "onStop only runs after a successful start";

    callbacks.onStart = []() -> bool { throw std::runtime_error("boom"); };
    EXPECT_FALSE(thread.Start(callbacks));
}

TEST(MessageThread, ThrowingTaskDoesNotKillTheThread)
{
    MessageThread thread("Test");
    ASSERT_TRUE(thread.Start());
    thread.Post([] { throw std::runtime_error("task failure"); });
    EXPECT_EQ(RunOn(thread, [] { return 7; }), 7);
}

TEST(MessageThread, WakeRunsHandlerOnTheThread)
{
    MessageThread thread("Test");
    std::atomic<int> wakes{0};
    std::atomic<DWORD> wakeThread{0};
    MessageThread::Callbacks callbacks;
    callbacks.onWake = [&]
    {
        wakeThread = GetCurrentThreadId();
        ++wakes;
    };
    ASSERT_TRUE(thread.Start(callbacks));
    EXPECT_TRUE(thread.Wake());
    RunOn(thread, [] { return 0; }); // flush: the wake message was queued first
    EXPECT_EQ(wakes.load(), 1);
    EXPECT_EQ(wakeThread.load(), thread.ThreadId());
}

TEST(MessageThread, RepeatedWakesAreMerged)
{
    MessageThread thread("Test");
    std::atomic<int> wakes{0};
    std::promise<void> release;
    auto released = release.get_future().share();
    MessageThread::Callbacks callbacks;
    callbacks.onWake = [&] { ++wakes; };
    ASSERT_TRUE(thread.Start(callbacks));

    // Hold the thread busy, and wait until it really is, so the wakes queue up behind it.
    std::promise<void> busy;
    thread.Post(
        [released, &busy]
        {
            busy.set_value();
            released.wait();
        });
    busy.get_future().wait();
    for (int i = 0; i < 100; ++i)
    {
        EXPECT_TRUE(thread.Wake());
    }
    release.set_value();
    // This task's message is queued after the single wake message, so the wake has run by now.
    RunOn(thread, [] { return 0; });
    EXPECT_EQ(wakes.load(), 1);
}

TEST(MessageThread, QueuePlusWakeDeliversEverything)
{
    // The pattern the input thread will use: push to a lock-free queue, then Wake().
    MpscQueue<int> queue(4096);
    std::atomic<long long> sum{0};
    std::atomic<int> received{0};
    MessageThread consumer("Consumer");
    MessageThread::Callbacks callbacks;
    callbacks.onWake = [&]
    {
        while (auto value = queue.TryPop())
        {
            sum += *value;
            ++received;
        }
    };
    ASSERT_TRUE(consumer.Start(callbacks));

    constexpr int kProducers = 3, kEach = 1000;
    std::vector<std::thread> producers;
    for (int p = 0; p < kProducers; ++p)
    {
        producers.emplace_back(
            [&]
            {
                for (int i = 1; i <= kEach; ++i)
                {
                    while (!queue.TryPush(i))
                    {
                        consumer.Wake();
                        std::this_thread::yield();
                    }
                    consumer.Wake();
                }
            });
    }
    for (auto& t : producers)
    {
        t.join();
    }
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (received.load() < kProducers * kEach && std::chrono::steady_clock::now() < deadline)
    {
        consumer.Wake();
        std::this_thread::sleep_for(1ms);
    }
    consumer.Stop();
    EXPECT_EQ(received.load(), kProducers * kEach);
    EXPECT_EQ(sum.load(), static_cast<long long>(kProducers) * kEach * (kEach + 1) / 2);
}
