// Capability modules of the host (restructure-client-composition D3). Each capability (storage, policy, the agent,
// mail, knowledge, ...) is one module with one lifecycle, run by the ModuleHost:
//   register_rpc   every module, before any starts: the methods that answer also while the capability is not running
//   start          in list order; a module that fails, or that needs one that is not running, is skipped and reported
//   ready          in list order, once every module has started: threads that produce events start here
//   tick           once a second on the main thread
//   begin_stop     in list order: end the work in flight (model requests, Runs)
//   stop           in reverse order, before the thread pools drain
//   release        in reverse order, after the drain
// Portable, so the lifecycle is unit-tested without the services.
#pragma once

#include "base/json.h"
#include "base/result.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wb {

class CapabilityModule {
public:
    virtual ~CapabilityModule() = default;
    // The name used in logs, the quit trace, app.status and other modules' needs().
    [[nodiscard]] virtual std::string_view name() const = 0;
    // The modules that must be running before this one starts. They come earlier in the list.
    [[nodiscard]] virtual std::vector<std::string_view> needs() const { return {}; }
    virtual void register_rpc() {}
    // Creates the module's services, publishes them in their slots and registers the methods that need them. A failure
    // leaves the module stopped: the ModuleHost calls stop() and, at quit, release().
    virtual Status start() = 0;
    virtual void ready() {}
    // `tick` counts from 1.
    virtual void tick(unsigned /*tick*/) {}
    virtual void begin_stop() {}
    // Stop threads, end subscriptions, withdraw slots, accept no new work.
    virtual void stop() {}
    // Destroy what queued work used.
    virtual void release() {}
    // Adds the module's part of app.status, also while it is not running. Any thread.
    virtual void add_status(json& /*status*/) const {}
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

    void add(std::unique_ptr<CapabilityModule> module) { modules_.push_back(Entry{std::move(module), false, false, {}}); }

    // The first module that needs one listed after it or not at all, as text; empty when the order is right.
    [[nodiscard]] std::string order_problem() const {
        std::vector<std::string_view> seen;
        for (const Entry& e : modules_) {
            for (const std::string_view need : e.module->needs())
                if (std::ranges::find(seen, need) == seen.end())
                    return std::string(e.module->name()) + " needs " + std::string(need) + ", which is not listed before it";
            seen.push_back(e.module->name());
        }
        return {};
    }

    void register_rpc_all() {
        for (Entry& e : modules_) e.module->register_rpc();
    }

    // Starts every module in list order. A module that fails stays stopped; the others that do not need it still start.
    void start_all() {
        for (Entry& e : modules_) {
            e.reason = missing_need(*e.module);
            if (e.reason.empty()) {
                e.touched = true;
                if (Status s = e.module->start(); s) e.started = true;
                else {
                    e.reason = s.error().message;
                    e.module->stop();
                }
            }
            if (!e.started && log_) log_(std::string(e.module->name()) + " did not start: " + e.reason);
        }
    }

    void ready_all() {
        for (Entry& e : modules_)
            if (e.started) e.module->ready();
    }

    void tick_all(unsigned tick) {
        for (Entry& e : modules_)
            if (e.started) e.module->tick(tick);
    }

    void begin_stop_all(const StepTimer& timer = {}, const Clock& clock = {}) {
        for (Entry& e : modules_)
            if (e.started) timed(e, [](CapabilityModule& m) { m.begin_stop(); }, timer, clock);
    }
    void stop_all(const StepTimer& timer = {}, const Clock& clock = {}) {
        for (auto it = modules_.rbegin(); it != modules_.rend(); ++it)
            if (it->started) timed(*it, [](CapabilityModule& m) { m.stop(); }, timer, clock);
    }
    void release_all(const StepTimer& timer = {}, const Clock& clock = {}) {
        for (auto it = modules_.rbegin(); it != modules_.rend(); ++it) {
            if (!it->touched) continue;
            timed(*it, [](CapabilityModule& m) { m.release(); }, timer, clock);
            it->started = it->touched = false;
        }
    }

    void add_status_all(json& status) const {
        for (const Entry& e : modules_) e.module->add_status(status);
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
        bool touched;  // start() ran, so release() must too
        std::string reason;
    };

    [[nodiscard]] std::string missing_need(const CapabilityModule& m) const {
        for (const std::string_view need : m.needs()) {
            const auto it = std::ranges::find_if(modules_, [need](const Entry& e) { return e.module->name() == need; });
            if (it == modules_.end() || !it->started) return "it needs " + std::string(need) + ", which is not running";
        }
        return {};
    }

    template <class Fn>
    static void timed(Entry& e, Fn fn, const StepTimer& timer, const Clock& clock) {
        const long long begin = clock ? clock() : 0;
        fn(*e.module);
        if (timer && clock) timer(std::string(e.module->name()), clock() - begin);
    }

    std::function<void(const std::string&)> log_;
    std::vector<Entry> modules_;
};

}  // namespace wb
