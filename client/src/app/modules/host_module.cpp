// The host itself: version and status, background work and power, diagnostics, and the development hooks that belong to
// no capability (client/desktop-host).
#include "app/build_info.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "app/notices.h"

#include <algorithm>
#include <chrono>

namespace wb {
namespace {

class HostCapability final : public HostModule {
public:
    explicit HostCapability(ModuleContext& host) : HostModule(host, module_names::host) {}

    void register_rpc() override {
        RpcRegistry& rpc = host_.rpc;
        rpc.add(methods::app_version, RpcExposure::ui_and_pipe, [](const json&) -> Result<json> {
            return json{{"version", kVersion}, {"channel", kChannel}, {"commit", kCommit},
                        {"pid", ::GetCurrentProcessId()}, {"notices", third_party_notices()}};
        });
        rpc.add(methods::app_status, RpcExposure::ui_and_pipe, [this](const json&) -> Result<json> { return host_.status(); });
        rpc.add(methods::app_quit, RpcExposure::ui_and_pipe, [this](const json&) -> Result<json> {
            host_.quit(false);
            return json{{"ok", true}};
        });
        rpc.add(methods::background_pause, RpcExposure::ui_and_pipe, [this](const json& p) -> Result<json> {
            host_.gate.pause_for(jint(p, "minutes") * 60);
            return json{{"paused_until", host_.gate.paused_until()}};
        });
        rpc.add(methods::diagnostics_verbose, RpcExposure::ui, [](const json& p) -> Result<json> {
            const auto minutes = std::clamp<std::int64_t>(jint(p, "minutes"), 0, 24 * 60);
            log::set_verbose_until(std::chrono::system_clock::now() + std::chrono::minutes(minutes));
            return json{{"verbose_minutes", minutes}};
        });
#ifdef SKOWORK_DEV_ENDPOINTS
        // The registered methods, for the end-to-end check that the client serves the whole contract (D1).
        rpc.add(methods::dev_methods, RpcExposure::ui_and_pipe,
                [this](const json&) -> Result<json> { return json{{"methods", host_.rpc.names()}}; });
        // Calls a method that is exposed to the window only, as the window would (manual acceptance runs).
        rpc.add(methods::dev_call, RpcExposure::ui_and_pipe, [this](const json& p) -> Result<json> {
            // Window lookup: pipe-only methods (eval.*) are not reachable through dev.call (add-evaluation-export D1).
            const auto h = host_.rpc.find(jstr(p, "method"), /*from_pipe=*/false);
            if (!h) return make_error("not_found", "unknown method");
            return (*h)(p.contains("params") ? p["params"] : json::object());
        });
        rpc.add(methods::dev_power, RpcExposure::ui_and_pipe, [this](const json& p) -> Result<json> {
            power_simulated_ = true;
            host_.gate.update(PowerInputs{jbool(p, "battery_saver"), jbool(p, "presentation")});
            return json{{"ok", true}};
        });
#endif
    }

    Status start() override {
        on<events::PolicyChanged>([this](const events::PolicyChanged& e) {
            const json* battery = e.policy ? e.policy->find("ui.background_on_battery") : nullptr;
            host_.gate.set_background_on_battery(battery && battery->is_boolean() && battery->get<bool>());
        });
        host_.gate.update(probe_.read());
        return {};
    }

    void tick(unsigned t) override {
        if (t % 5 == 1 && !power_simulated_) host_.gate.update(probe_.read());
    }

    void add_status(json& j) const override {
        j["version"] = {{"version", kVersion}, {"channel", kChannel}, {"commit", kCommit}};
        const PowerInputs in = host_.gate.inputs();
        j["background"] = {{"paused_until", host_.gate.paused_until()},
                           {"battery_saver", in.battery_saver},
                           {"presentation", in.presentation},
                           {"indexing_hold", host_.gate.hold_reason(WorkKind::indexing)},
                           {"storage_indexing_paused", host_.quota.indexing_paused()}};
        j["diagnostics"] = {{"verbose_until", log::verbose_until_unix()}};
    }

private:
    SystemPowerProbe probe_;
    std::atomic<bool> power_simulated_{false};
};

}  // namespace

std::unique_ptr<CapabilityModule> make_host_module(ModuleContext& host) { return std::make_unique<HostCapability>(host); }

}  // namespace wb
