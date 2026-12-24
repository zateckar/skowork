// The window's dispatch of host events (restructure-client-composition D1): the shell and its views subscribe to the
// events they show, and a subscription ends with its view. Everything runs on the window's thread. Portable.
#pragma once

#include <algorithm>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <utility>
#include <vector>

#include "base/json.h"
#include "contract/events.h"

namespace wb::shell {

class WindowEvents {
public:
    using Handler = std::function<void(const json& data)>;

private:
    struct Entry {
        std::uint64_t id;
        std::shared_ptr<const Handler> handler;
    };
    struct State {
        std::map<contract::WindowEvent, std::vector<Entry>> handlers;
        std::uint64_t next_id = 0;
    };

public:
    // Ends its subscription when destroyed; it may outlive the WindowEvents.
    class Subscription {
    public:
        Subscription() = default;
        Subscription(Subscription&& o) noexcept : state_(std::exchange(o.state_, {})), id_(o.id_) {}
        Subscription& operator=(Subscription&& o) noexcept {
            if (this != &o) {
                reset();
                state_ = std::exchange(o.state_, {});
                id_ = o.id_;
            }
            return *this;
        }
        Subscription(const Subscription&) = delete;
        Subscription& operator=(const Subscription&) = delete;
        ~Subscription() { reset(); }
        void reset() {
            if (const auto state = std::exchange(state_, {}).lock())
                for (auto& [event, list] : state->handlers) std::erase_if(list, [this](const Entry& e) { return e.id == id_; });
        }

    private:
        friend class WindowEvents;
        Subscription(std::weak_ptr<State> state, std::uint64_t id) : state_(std::move(state)), id_(id) {}
        std::weak_ptr<State> state_;
        std::uint64_t id_ = 0;
    };

    [[nodiscard]] Subscription on(contract::WindowEvent event, Handler handler) {
        const std::uint64_t id = ++state_->next_id;
        state_->handlers[event].push_back({id, std::make_shared<const Handler>(std::move(handler))});
        return {state_, id};
    }

    // Calls the subscribers in the order they subscribed. A handler may open or close views: one that ended meanwhile
    // is not called, and one that began meanwhile gets the next event.
    void emit(contract::WindowEvent event, const json& data) const {
        const auto state = state_;
        const auto it = state->handlers.find(event);
        if (it == state->handlers.end()) return;
        const std::vector<Entry> now = it->second;
        for (const Entry& e : now)
            if (std::ranges::any_of(it->second, [&e](const Entry& x) { return x.id == e.id; })) (*e.handler)(data);
    }

    [[nodiscard]] bool handles(contract::WindowEvent event) const {
        const auto it = state_->handlers.find(event);
        return it != state_->handlers.end() && !it->second.empty();
    }

private:
    std::shared_ptr<State> state_ = std::make_shared<State>();
};

}  // namespace wb::shell
