#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "AltTabPlus.Common/Assert.h"
#include "AltTabPlus.Common/EventBus.h"

using namespace AltTabPlus::Common;

namespace
{
    struct WindowOpened
    {
        int id;
    };
    struct WindowClosed
    {
        int id;
    };

    int g_assertions = 0;
    void CountAssertion(const AssertionFailure&)
    {
        ++g_assertions;
    }
}

TEST(EventBus, DeliversToSubscribersOfThatTypeOnly)
{
    EventBus bus;
    std::vector<int> opened, closed;
    auto a = bus.Subscribe<WindowOpened>([&](const WindowOpened& e) { opened.push_back(e.id); });
    auto b = bus.Subscribe<WindowClosed>([&](const WindowClosed& e) { closed.push_back(e.id); });

    bus.Publish(WindowOpened{1});
    bus.Publish(WindowClosed{2});
    bus.Publish(WindowOpened{3});

    EXPECT_EQ(opened, (std::vector<int>{1, 3}));
    EXPECT_EQ(closed, (std::vector<int>{2}));
}

TEST(EventBus, HandlersRunInSubscriptionOrder)
{
    EventBus bus;
    std::string order;
    auto a = bus.Subscribe<WindowOpened>([&](const WindowOpened&) { order += 'a'; });
    auto b = bus.Subscribe<WindowOpened>([&](const WindowOpened&) { order += 'b'; });
    auto c = bus.Subscribe<WindowOpened>([&](const WindowOpened&) { order += 'c'; });
    bus.Publish(WindowOpened{0});
    EXPECT_EQ(order, "abc");
}

TEST(EventBus, PublishWithNoSubscribersIsFine)
{
    EventBus bus;
    bus.Publish(WindowOpened{1});
    EXPECT_EQ(bus.SubscriberCount<WindowOpened>(), 0u);
}

TEST(EventBus, DestroyingSubscriptionUnsubscribes)
{
    EventBus bus;
    int calls = 0;
    {
        auto sub = bus.Subscribe<WindowOpened>([&](const WindowOpened&) { ++calls; });
        EXPECT_TRUE(sub.IsActive());
        EXPECT_EQ(bus.SubscriberCount<WindowOpened>(), 1u);
        bus.Publish(WindowOpened{1});
    }
    EXPECT_EQ(bus.SubscriberCount<WindowOpened>(), 0u);
    bus.Publish(WindowOpened{2});
    EXPECT_EQ(calls, 1);
}

TEST(EventBus, ResetAndMoveTransferOwnership)
{
    EventBus bus;
    int calls  = 0;
    auto first = bus.Subscribe<WindowOpened>([&](const WindowOpened&) { ++calls; });
    Subscription moved(std::move(first));
    EXPECT_FALSE(first.IsActive());
    EXPECT_TRUE(moved.IsActive());
    bus.Publish(WindowOpened{1});
    EXPECT_EQ(calls, 1);

    Subscription assigned;
    assigned = std::move(moved);
    bus.Publish(WindowOpened{2});
    EXPECT_EQ(calls, 2);

    assigned.Reset();
    EXPECT_FALSE(assigned.IsActive());
    bus.Publish(WindowOpened{3});
    EXPECT_EQ(calls, 2);
}

TEST(EventBus, SubscriptionMayOutliveTheBus)
{
    Subscription sub;
    {
        EventBus bus;
        sub = bus.Subscribe<WindowOpened>([](const WindowOpened&) {});
    }
    EXPECT_FALSE(sub.IsActive());
    sub.Reset(); // must not touch the destroyed bus
}

TEST(EventBus, HandlerCanUnsubscribeItselfDuringPublish)
{
    EventBus bus;
    int selfCalls = 0, otherCalls = 0;
    Subscription self;
    self = bus.Subscribe<WindowOpened>(
        [&](const WindowOpened&)
        {
            ++selfCalls;
            self.Reset();
        });
    auto other = bus.Subscribe<WindowOpened>([&](const WindowOpened&) { ++otherCalls; });

    bus.Publish(WindowOpened{1});
    bus.Publish(WindowOpened{2});
    EXPECT_EQ(selfCalls, 1);
    EXPECT_EQ(otherCalls, 2);
    EXPECT_EQ(bus.SubscriberCount<WindowOpened>(), 1u);
}

TEST(EventBus, HandlerCanUnsubscribeALaterHandler)
{
    EventBus bus;
    int laterCalls = 0;
    Subscription later;
    auto first = bus.Subscribe<WindowOpened>([&](const WindowOpened&) { later.Reset(); });
    later      = bus.Subscribe<WindowOpened>([&](const WindowOpened&) { ++laterCalls; });
    bus.Publish(WindowOpened{1});
    EXPECT_EQ(laterCalls, 0) << "removed before its turn";
}

TEST(EventBus, HandlersAddedDuringPublishWaitForTheNextEvent)
{
    EventBus bus;
    std::vector<Subscription> added;
    int addedCalls = 0;
    auto adder     = bus.Subscribe<WindowOpened>(
        [&](const WindowOpened&)
        {
            // Enough subscriptions to force the underlying storage to grow.
            for (int i = 0; i < 64; ++i)
            {
                added.push_back(bus.Subscribe<WindowOpened>([&](const WindowOpened&) { ++addedCalls; }));
            }
        });
    bus.Publish(WindowOpened{1});
    EXPECT_EQ(addedCalls, 0);
    adder.Reset();
    bus.Publish(WindowOpened{2});
    EXPECT_EQ(addedCalls, 64);
}

TEST(EventBus, NestedPublishOfAnotherType)
{
    EventBus bus;
    std::vector<std::string> log;
    auto opened = bus.Subscribe<WindowOpened>(
        [&](const WindowOpened& e)
        {
            log.push_back("opened");
            bus.Publish(WindowClosed{e.id});
        });
    auto closed = bus.Subscribe<WindowClosed>([&](const WindowClosed&) { log.push_back("closed"); });
    bus.Publish(WindowOpened{1});
    EXPECT_EQ(log, (std::vector<std::string>{"opened", "closed"}));
}

TEST(EventBus, HandlerCanDestroyTheBus)
{
    auto bus   = std::make_unique<EventBus>();
    int calls  = 0;
    auto first = bus->Subscribe<WindowOpened>(
        [&](const WindowOpened&)
        {
            ++calls;
            bus.reset();
        });
    bus->Publish(WindowOpened{1});
    EXPECT_EQ(calls, 1);
    EXPECT_FALSE(first.IsActive());
}

TEST(EventBus, UseFromAnotherThreadIsReported)
{
    g_assertions  = 0;
    auto previous = SetAssertionHandler(&CountAssertion);
    EventBus bus;
    std::thread([&] { bus.Publish(WindowOpened{1}); }).join();
    EXPECT_EQ(g_assertions, 1);

    std::thread(
        [&]
        {
            bus.BindToCurrentThread();
            bus.Publish(WindowOpened{1});
            bus.BindToCurrentThread(); // hand it back below
        })
        .join();
    bus.BindToCurrentThread();
    EXPECT_EQ(g_assertions, 1) << "bound thread may use the bus";
    SetAssertionHandler(previous);
}
