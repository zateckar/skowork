// The host's typed in-process event bus (restructure-client-composition D2). A capability publishes a plain struct; the
// capabilities that subscribed to that type receive it synchronously, on the publisher's thread, in the order they
// subscribed. Handlers must not block: work that takes time goes to a thread pool. A handler that throws is logged and
// skipped, and the other handlers still run. Once Subscription::reset() (or its destructor) returns, the handler is
// never called again: reset waits for calls of that handler running on other threads, so a module may free what its
// handler uses right after it unsubscribes. A handler may reset its own subscription. A handler must not wait for a
// thread that is resetting that same handler's subscription. Portable, so it is unit-tested without Win32.
#pragma once

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace wb {

class EventBus;

// Ends its subscription when destroyed. Move-only; a default-constructed one holds nothing.
class Subscription {
public:
    Subscription() = default;
    Subscription(Subscription&& other) noexcept : cancel_(std::exchange(other.cancel_, {})) {}
    Subscription& operator=(Subscription&& other) noexcept {
        if (this != &other) {
            reset();
            cancel_ = std::exchange(other.cancel_, {});
        }
        return *this;
    }
    Subscription(const Subscription&) = delete;
    Subscription& operator=(const Subscription&) = delete;
    ~Subscription() { reset(); }

    void reset() {
        if (auto c = std::exchange(cancel_, {})) c();
    }
    [[nodiscard]] bool active() const { return static_cast<bool>(cancel_); }

private:
    friend class EventBus;
    explicit Subscription(std::function<void()> cancel) : cancel_(std::move(cancel)) {}
    std::function<void()> cancel_;
};

class EventBus {
public:
    // Called with the event type's name and the failure text when a handler throws.
    using FailureSink = std::function<void(const std::string& event_type, const std::string& what)>;

    explicit EventBus(FailureSink on_failure = {}) : state_(std::make_shared<State>()) { state_->on_failure = std::move(on_failure); }
    EventBus(const EventBus&) = delete;
    EventBus& operator=(const EventBus&) = delete;

    template <class E>
    [[nodiscard]] Subscription subscribe(std::function<void(const E&)> handler) {
        auto erased = std::make_shared<Handler>();
        erased->fn = [h = std::move(handler)](const void* e) { h(*static_cast<const E*>(e)); };
        const std::type_index type(typeid(E));
        const std::weak_ptr<Handler> held = erased;
        std::uint64_t id = 0;
        {
            const std::lock_guard lock(state_->mx);
            id = ++state_->next_id;
            state_->handlers[type].push_back(Entry{id, std::move(erased)});
        }
        // The subscription may outlive the bus (a module destroyed after it): it then does nothing.
        return Subscription([weak = std::weak_ptr<State>(state_), type, id, handler = held] {
            if (const auto state = weak.lock()) {
                const std::lock_guard lock(state->mx);
                auto& list = state->handlers[type];
                std::erase_if(list, [id](const Entry& e) { return e.id == id; });
            }
            // A publish may have taken this handler before it left the list: stop later calls and wait for calls running
            // on other threads (a call on this thread is the handler resetting its own subscription).
            if (const auto h = handler.lock()) {
                std::unique_lock lock(h->mx);
                h->active = false;
                const auto self = std::this_thread::get_id();
                h->idle.wait(lock, [&] { return std::ranges::all_of(h->running, [self](auto t) { return t == self; }); });
            }
        });
    }

    template <class E>
    void publish(const E& event) const {
        std::vector<std::shared_ptr<Handler>> targets;
        {
            const std::lock_guard lock(state_->mx);
            const auto it = state_->handlers.find(std::type_index(typeid(E)));
            if (it == state_->handlers.end()) return;
            targets.reserve(it->second.size());
            for (const Entry& e : it->second) targets.push_back(e.handler);
        }
        // Outside the lock: a handler may subscribe, unsubscribe or publish.
        for (const auto& h : targets) {
            {
                const std::lock_guard lock(h->mx);
                if (!h->active) continue;
                h->running.push_back(std::this_thread::get_id());
            }
            // No lock is held while the handler runs: handlers may run on several threads at once, publish and subscribe.
            const Running done{*h};
            try {
                h->fn(&event);
            } catch (const std::exception& ex) {
                fail(typeid(E).name(), ex.what());
            } catch (...) {
                fail(typeid(E).name(), "unknown exception");
            }
        }
    }

    // The number of current subscribers of E (tests and diagnostics).
    template <class E>
    [[nodiscard]] std::size_t subscribers() const {
        const std::lock_guard lock(state_->mx);
        const auto it = state_->handlers.find(std::type_index(typeid(E)));
        return it == state_->handlers.end() ? 0 : it->second.size();
    }

private:
    struct Handler {
        std::function<void(const void*)> fn;
        std::mutex mx;
        std::condition_variable idle;
        bool active = true;                   // guarded by mx
        std::vector<std::thread::id> running;  // the threads calling fn now; guarded by mx
    };
    // Marks the end of one call of a handler, also when it throws.
    struct Running {
        Handler& h;
        ~Running() {
            const std::lock_guard lock(h.mx);
            const auto it = std::ranges::find(h.running, std::this_thread::get_id());
            if (it != h.running.end()) h.running.erase(it);
            h.idle.notify_all();
        }
    };
    struct Entry {
        std::uint64_t id;
        std::shared_ptr<Handler> handler;
    };
    struct State {
        mutable std::mutex mx;
        std::unordered_map<std::type_index, std::vector<Entry>> handlers;
        std::uint64_t next_id = 0;
        FailureSink on_failure;
    };

    void fail(const char* type, const char* what) const {
        if (state_->on_failure) state_->on_failure(type, what);
    }

    std::shared_ptr<State> state_;
};

}  // namespace wb
