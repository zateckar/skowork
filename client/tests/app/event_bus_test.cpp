// The host's event bus and service slots (restructure-client-composition D2, D4).
#include "app/event_bus.h"
#include "app/service_slot.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace wb;

namespace {
struct Ping {
    int n = 0;
};
struct Pong {
    std::string text;
};
}  // namespace

TEST(EventBus, DeliversToSubscribersOfTheTypeInSubscriptionOrder) {
    EventBus bus;
    std::vector<std::string> seen;
    auto a = bus.subscribe<Ping>([&](const Ping& p) { seen.push_back("a" + std::to_string(p.n)); });
    auto b = bus.subscribe<Ping>([&](const Ping& p) { seen.push_back("b" + std::to_string(p.n)); });
    auto c = bus.subscribe<Pong>([&](const Pong& p) { seen.push_back("pong " + p.text); });
    bus.publish(Ping{1});
    bus.publish(Pong{"x"});
    EXPECT_EQ(seen, (std::vector<std::string>{"a1", "b1", "pong x"}));
}

TEST(EventBus, ASubscriptionEndsWhenDestroyedOrReset) {
    EventBus bus;
    int calls = 0;
    {
        auto s = bus.subscribe<Ping>([&](const Ping&) { ++calls; });
        bus.publish(Ping{});
        EXPECT_EQ(bus.subscribers<Ping>(), 1u);
    }
    bus.publish(Ping{});
    EXPECT_EQ(calls, 1);
    auto s = bus.subscribe<Ping>([&](const Ping&) { ++calls; });
    s.reset();
    EXPECT_FALSE(s.active());
    bus.publish(Ping{});
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(bus.subscribers<Ping>(), 0u);
}

TEST(EventBus, AHandlerMaySubscribeAndPublish) {
    EventBus bus;
    std::vector<std::string> seen;
    Subscription late;
    auto pong = bus.subscribe<Pong>([&](const Pong& p) { seen.push_back(p.text); });
    auto ping = bus.subscribe<Ping>([&](const Ping& p) {
        bus.publish(Pong{"from ping " + std::to_string(p.n)});
        if (!late.active()) late = bus.subscribe<Ping>([&](const Ping&) { seen.push_back("late"); });
    });
    bus.publish(Ping{1});  // the new subscriber is not called for the event being delivered
    bus.publish(Ping{2});
    EXPECT_EQ(seen, (std::vector<std::string>{"from ping 1", "from ping 2", "late"}));
}

TEST(EventBus, AThrowingHandlerIsReportedAndTheOthersStillRun) {
    std::vector<std::string> failures;
    EventBus bus([&](const std::string&, const std::string& what) { failures.push_back(what); });
    int after = 0;
    auto a = bus.subscribe<Ping>([](const Ping&) { throw std::runtime_error("boom"); });
    auto b = bus.subscribe<Ping>([&](const Ping&) { ++after; });
    bus.publish(Ping{});
    EXPECT_EQ(after, 1);
    EXPECT_EQ(failures, (std::vector<std::string>{"boom"}));
}

TEST(EventBus, ASubscriptionMayOutliveTheBus) {
    Subscription s;
    {
        EventBus bus;
        s = bus.subscribe<Ping>([](const Ping&) {});
    }
    s.reset();  // no crash
    SUCCEED();
}

TEST(EventBus, ConcurrentPublishersAndSubscribers) {
    EventBus bus;
    std::atomic<int> delivered{0};
    auto keep = bus.subscribe<Ping>([&](const Ping&) { ++delivered; });
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([&] {
            for (int i = 0; i < 500; ++i) {
                auto s = bus.subscribe<Ping>([](const Ping&) {});
                bus.publish(Ping{i});
            }
        });
    for (auto& t : threads) t.join();
    EXPECT_EQ(delivered.load(), 2000);
    EXPECT_EQ(bus.subscribers<Ping>(), 1u);
}

TEST(EventBus, ResetWaitsForACallRunningOnAnotherThreadAndStopsLaterCalls) {
    EventBus bus;
    std::atomic<bool> entered{false}, release{false}, finished{false};
    std::atomic<int> calls{0};
    auto s = bus.subscribe<Ping>([&](const Ping&) {
        ++calls;
        entered = true;
        while (!release) std::this_thread::yield();
        finished = true;
    });
    std::thread publisher([&] { bus.publish(Ping{1}); });
    while (!entered) std::this_thread::yield();
    std::thread releaser([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        release = true;
    });
    s.reset();  // returns only after the running call finished
    EXPECT_TRUE(finished.load());
    bus.publish(Ping{2});
    EXPECT_EQ(calls.load(), 1);
    publisher.join();
    releaser.join();
}

TEST(EventBus, AHandlerMayResetItsOwnSubscription) {
    EventBus bus;
    int calls = 0;
    Subscription s;
    s = bus.subscribe<Ping>([&](const Ping&) {
        ++calls;
        s.reset();  // no deadlock
    });
    bus.publish(Ping{});
    bus.publish(Ping{});
    EXPECT_EQ(calls, 1);
}

TEST(ServiceSlot, AHeldServiceOutlivesClear) {
    struct Svc {
        explicit Svc(bool& gone) : gone_(gone) {}
        ~Svc() { gone_ = true; }
        bool& gone_;
    };
    bool gone = false;
    ServiceSlot<Svc> slot;
    EXPECT_FALSE(slot);
    slot.set(std::make_shared<Svc>(gone));
    auto held = slot.get();
    auto owned = slot.clear();
    EXPECT_FALSE(slot);
    owned.reset();
    EXPECT_FALSE(gone);  // a caller still holds it
    held.reset();
    EXPECT_TRUE(gone);
}
