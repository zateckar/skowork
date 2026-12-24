// What the host gives its capability modules (restructure-client-composition D3): the registry, the bus, the service
// slots, the background pool and the state that belongs to no single capability. It outlives every module.
#pragma once

#include "app/app.h"
#include "app/event_bus.h"
#include "app/events.h"
#include "app/module.h"
#include "app/services.h"
#include "channel/machine_config.h"
#include "host/dispatch.h"
#include "host/power.h"
#include "host/rpc.h"
#include "platform/log.h"
#include "storage/data_root.h"
#include "storage/forget.h"
#include "storage/quota.h"

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wb {

inline constexpr std::uint64_t kDefaultQuotaBytes = 10ull * 1024 * 1024 * 1024;  // policy.storage.max_bytes default

struct ModuleContext {
    ModuleContext(LaunchArgs launch_args, ThreadPool& requests, ThreadPool& work)
        : launch(std::move(launch_args)), ui_pool(requests), pool(work) {}
    ModuleContext(const ModuleContext&) = delete;
    ModuleContext& operator=(const ModuleContext&) = delete;

    const LaunchArgs launch;
    ThreadPool& ui_pool;  // the window's requests
    ThreadPool& pool;     // background work
    RpcRegistry rpc;
    EventBus bus{[](const std::string& type, const std::string& what) { log::error("app", "event " + type + ": " + what); }};
    HostServices services;
    ForgetRegistry forget;
    BackgroundGate gate{system_clock()};
    StorageQuota quota{kDefaultQuotaBytes};

    std::optional<DataRoot> root;  // opened before any module starts; `data()` afterwards
    [[nodiscard]] const DataRoot& data() const { return *root; }

    // Written by the identity module when it starts, before any other thread reads them.
    MachineConfig config;
    std::string config_error;
    std::string network_enforcement = "proxy-only";

    std::atomic<int> pending_remote_removals{0};    // shared items still to be withdrawn (client/local-storage)
    std::atomic<long long> messaging_unread{0};     // for the tray and the status
    std::atomic<bool> wipe_on_exit{false};          // "Delete everything" was confirmed

    // Set by the run loop.
    std::function<void(bool force)> quit;
    std::function<json()> status;

    // Sends an event to the window when it is open. Any thread.
    void notify(contract::WindowEvent event, json data = json::object()) const {
        bus.publish(events::WindowNotice{event, std::move(data)});
    }
    // Opens the window at a route. Any thread.
    void open_window(const std::string& route) const;
    // Shows a toast that opens `route` (a Thread id or "#/..."). Any thread.
    void toast(const std::string& title, const std::string& body, const std::string& route) const;

    // The policy in force, null while none is valid (callers fail closed).
    [[nodiscard]] std::shared_ptr<const policy::EffectivePolicy> policy() const;
    // The value of a key the policy in force sets; nullopt when it does not set it.
    [[nodiscard]] std::optional<json> policy_value(const std::string& key) const;
    [[nodiscard]] std::string user_principal() const;
    [[nodiscard]] bool connected() const;  // to the control plane
    // The user's choice in settings, else the Windows display language (cs, de, otherwise en).
    [[nodiscard]] std::string ui_language() const;
    // A new Thread with its origin, announced to the Inbox (see new_thread in modules/common.h).
    Result<std::string> new_thread(const std::string& title, const std::string& origin, const json& ref, bool unread) const;
};

// The base of the host's modules: its place in the list, and the ends of its subscriptions and slots.
class HostModule : public CapabilityModule {
public:
    HostModule(ModuleContext& host, std::string_view name, std::vector<std::string_view> needs = {})
        : host_(host), svc_(host.services), name_(name), needs_(std::move(needs)) {}
    [[nodiscard]] std::string_view name() const final { return name_; }
    [[nodiscard]] std::vector<std::string_view> needs() const final { return needs_; }

    // Subscriptions end first, so no event reaches a stopping module; then the services that only live callers may use;
    // then the module's own threads.
    void stop() final {
        subscriptions_.clear();
        withdraw(until_stop_);
        on_stop();
    }
    void release() final {
        kept_subscriptions_.clear();
        withdraw(until_release_);
        on_release();
    }

protected:
    virtual void on_stop() {}
    virtual void on_release() {}

    template <class E>
    void on(std::function<void(const E&)> handler) {
        subscriptions_.push_back(host_.bus.subscribe<E>(std::move(handler)));
    }
    // Subscribes until release(), for a handler that must also see what queued work publishes while the pools drain. It may
    // use only the module's own state and services published until release().
    template <class E>
    void on_until_release(std::function<void(const E&)> handler) {
        kept_subscriptions_.push_back(host_.bus.subscribe<E>(std::move(handler)));
    }
    // Publishes a service until release(). Work queued before quitting still finds it while the pools drain: without the
    // policy, the signed-in user or the agent that work would run on defaults and could change or lose stored data.
    // Publish only what start() can no longer fail after.
    template <class T>
    std::shared_ptr<T> publish(ServiceSlot<T>& slot, std::shared_ptr<T> service) {
        return publish_in(until_release_, slot, std::move(service));
    }
    // Publishes a service until stop(), for one whose queued work is skipped once Skowork quits. Such work reads the slot
    // again when it runs.
    template <class T>
    std::shared_ptr<T> publish_until_stop(ServiceSlot<T>& slot, std::shared_ptr<T> service) {
        return publish_in(until_stop_, slot, std::move(service));
    }

    ModuleContext& host_;
    HostServices& svc_;

private:
    using Withdrawals = std::vector<std::function<void()>>;

    template <class T>
    static std::shared_ptr<T> publish_in(Withdrawals& until, ServiceSlot<T>& slot, std::shared_ptr<T> service) {
        slot.set(service);
        until.emplace_back([&slot] { slot.clear(); });
        return service;
    }
    static void withdraw(Withdrawals& slots) {
        for (auto it = slots.rbegin(); it != slots.rend(); ++it) (*it)();
        slots.clear();
    }

    std::string_view name_;
    std::vector<std::string_view> needs_;
    std::vector<Subscription> subscriptions_;
    std::vector<Subscription> kept_subscriptions_;  // until release()
    Withdrawals until_stop_;
    Withdrawals until_release_;
};

}  // namespace wb
