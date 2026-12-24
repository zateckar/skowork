// The window's event dispatch (restructure-client-composition D1): order, and subscriptions that end with their view.
#include "shell/window_events.h"

#include <gtest/gtest.h>

#include <optional>
#include <string>

using namespace wb;
using shell::WindowEvents;
namespace ev = contract::events;

TEST(WindowEvents, SubscribersOfAnEventAreCalledInOrder) {
    WindowEvents events;
    std::string seen;
    const auto a = events.on(ev::mail_changed, [&](const json&) { seen += "a"; });
    const auto b = events.on(ev::mail_changed, [&](const json& d) { seen += jstr(d, "x"); });
    const auto other = events.on(ev::agenda_changed, [&](const json&) { seen += "!"; });
    events.emit(ev::mail_changed, {{"x", "b"}});
    EXPECT_EQ(seen, "ab");
    EXPECT_TRUE(events.handles(ev::mail_changed));
    EXPECT_FALSE(events.handles(ev::status));
}

TEST(WindowEvents, ASubscriptionEndsWithItsOwner) {
    WindowEvents events;
    int calls = 0;
    {
        const auto s = events.on(ev::status, [&](const json&) { ++calls; });
        events.emit(ev::status, {});
    }
    events.emit(ev::status, {});
    EXPECT_EQ(calls, 1);
    EXPECT_FALSE(events.handles(ev::status));
}

TEST(WindowEvents, AHandlerMayEndItselfOrALaterSubscriber) {
    WindowEvents events;
    int first = 0, second = 0;
    std::optional<WindowEvents::Subscription> a, b;
    a = events.on(ev::status, [&](const json&) {
        ++first;
        b.reset();
        a.reset();
    });
    b = events.on(ev::status, [&](const json&) { ++second; });
    events.emit(ev::status, {});
    events.emit(ev::status, {});
    EXPECT_EQ(first, 1);
    EXPECT_EQ(second, 0);
}

TEST(WindowEvents, ASubscriptionMadeByAHandlerGetsTheNextEvent) {
    WindowEvents events;
    int late = 0;
    bool subscribed = false;
    WindowEvents::Subscription added;
    const auto a = events.on(ev::status, [&](const json&) {
        if (!subscribed) added = events.on(ev::status, [&](const json&) { ++late; });
        subscribed = true;
    });
    events.emit(ev::status, {});
    EXPECT_EQ(late, 0);
    events.emit(ev::status, {});
    EXPECT_EQ(late, 1);
}

TEST(WindowEvents, ASubscriptionMayOutliveTheDispatcher) {
    WindowEvents::Subscription s;
    {
        WindowEvents events;
        s = events.on(ev::status, [](const json&) {});
    }
    s.reset();
}
