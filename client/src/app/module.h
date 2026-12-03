// Capability modules of the host (restructure-client-composition D3). Each capability (storage, policy, the agent,
// mail, knowledge, ...) is one module with one lifecycle. The ModuleHost starts the modules in list order, ticks them,
// stops them in reverse order before the thread pools drain, and releases them in reverse order after the drain.
#pragma once

#include "base/result.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wb {

class EventBus;
class RpcRegistry;
struct Services;

// What a module may use while it starts and runs. Every reference outlives every module.
struct ModuleContext {
    RpcRegistry& rpc;
    EventBus& bus;
    Services& services;
    std::function<void(std::function<void()>)> post_background;  // the background pool
    std::function<void(std::function<void()>)> post_ui;          // the main thread
};

class CapabilityModule {
public:
    virtual ~CapabilityModule() = default;
    // The name used in logs, the quit trace and app.status.
    [[nodiscard]] virtual std::string_view name() const = 0;
    // Creates the module's services, publishes them in their slots and registers its methods. A failure leaves the
    // module stopped; the ModuleHost reports it as unavailable with the error's message.
    virtual Status start(ModuleContext& ctx) = 0;
    // Called on the main thread once a second while the client runs; `tick` counts from 1.
    virtual void tick(unsigned /*tick*/) {}
    // Before the thread pools drain: stop threads, withdraw slots, accept no new work.
    virtual void stop() {}
    // After the pools drained: destroy what queued work used.
    virtual void release() {}
};

class ModuleHost {
public:
    struct ModuleState {
        std::string name;
        bool started = false;
        std::string reason;  // why the module is not running, when it is not
    };
    // Called with a step name and its duration in milliseconds for the quit trace (desktop-host Quit Is Traced).
    using StepTimer = std::function<void(const std::string& step, long long ms)>;
    using Clock = std::function<long long()>;  // monotonic milliseconds

    explicit ModuleHost(std::function<void(const std::string& line)> log = {}) : log_(std::move(log)) {}

    void add(std::unique_ptr<CapabilityModule> module) { modules_.push_back(Entry{std::move(module), false, {}}); }

    // Starts every module in list order. A module that fails stays stopped; the others still start.
    void start_all(ModuleContext& ctx) {
        for (Entry& e : modules_) {
            Status s = e.module->start(ctx);
            e.started = s.ok();
            e.reason = s.ok() ? std::string() : s.error().message;
            if (!s && log_) log_(std::string(e.module->name()) + " did not start: " + e.reason);
        }
    }

    void tick_all(unsigned tick) {
        for (Entry& e : modules_)
            if (e.started) e.module->tick(tick);
    }

    // Reverse order. `timer` and `clock` trace slow steps.
    void stop_all(const StepTimer& timer = {}, const Clock& clock = {}) {
        for_each_started_reverse([](CapabilityModule& m) { m.stop(); }, timer, clock);
    }
    void release_all(const StepTimer& timer = {}, const Clock& clock = {}) {
        for_each_started_reverse([](CapabilityModule& m) { m.release(); }, timer, clock);
        for (Entry& e : modules_) e.started = false;
    }

    [[nodiscard]] std::vector<ModuleState> states() const {
        std::vector<ModuleState> out;
        out.reserve(modules_.size());
        for (const Entry& e : modules_) out.push_back({std::string(e.module->name()), e.started, e.reason});
        return out;
    }

private:
    struct Entry {
        std::unique_ptr<CapabilityModule> module;
        bool started;
        std::string reason;
    };

    template <class Fn>
    void for_each_started_reverse(Fn fn, const StepTimer& timer, const Clock& clock) {
        for (auto it = modules_.rbegin(); it != modules_.rend(); ++it) {
            if (!it->started) continue;
            const long long begin = clock ? clock() : 0;
            fn(*it->module);
            if (timer && clock) timer(std::string(it->module->name()), clock() - begin);
        }
    }

    std::function<void(const std::string&)> log_;
    std::vector<Entry> modules_;
};

}  // namespace wb
