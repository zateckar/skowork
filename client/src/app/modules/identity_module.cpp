// Sign-in and the managed connection to the control plane (client/identity, client/control-channel).
#include "app/agent_service.h"
#include "app/build_info.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "base/encoding.h"
#include "base/strings.h"
#include "channel/control_channel.h"
#include "channel/control_plane.h"
#include "identity/token_manager.h"
#include "platform/crypto.h"
#include "platform/win.h"
#include "policy/manager.h"
#include "sandbox/enforcement.h"
#include "storage/app_store.h"
#include "telemetry/service.h"

namespace wb {
namespace {

constexpr char kInstallationIdKey[] = "installation.id";

std::string new_installation_id() {
    auto b = random_bytes(16);
    b[6] = static_cast<std::uint8_t>((b[6] & 0x0F) | 0x40);
    b[8] = static_cast<std::uint8_t>((b[8] & 0x3F) | 0x80);
    const std::string h = hex_encode(b);
    return h.substr(0, 8) + "-" + h.substr(8, 4) + "-" + h.substr(12, 4) + "-" + h.substr(16, 4) + "-" + h.substr(20);
}

#ifdef SKOWORK_DEV_ENDPOINTS
// Development sign-in for end-to-end tests: records the authorize URL instead of opening a browser; the test
// completes the flow and calls the loopback redirect URI like the browser would.
class DevRecordLauncher final : public BrowserLauncher {
public:
    Status open(const std::string& url) override {
        const std::lock_guard lock(mx_);
        url_ = url;
        return {};
    }
    std::string last_url() {
        const std::lock_guard lock(mx_);
        return url_;
    }

private:
    std::mutex mx_;
    std::string url_;
};
#endif

class IdentityModule final : public HostModule {
public:
    // Storage is checked in start(), so that the machine configuration is read (and reported) without it too.
    explicit IdentityModule(ModuleContext& host) : HostModule(host, module_names::identity) {}

    void register_rpc() override {
        host_.rpc.add(methods::identity_sign_in, RpcExposure::ui, [this](const json&) -> Result<json> {
            const auto tokens = svc_.tokens.get();
            if (!tokens) return make_error("unconfigured", host_.config_error);
            return rpc_ok(tokens->begin_sign_in());
        });
        host_.rpc.add(methods::identity_sign_out, RpcExposure::ui, [this](const json&) -> Result<json> {
            const auto tokens = svc_.tokens.get();
            if (!tokens) return make_error("unconfigured", host_.config_error);
            return rpc_ok(tokens->sign_out());
        });
#ifdef SKOWORK_DEV_ENDPOINTS
        host_.rpc.add(methods::dev_authorize_url, RpcExposure::ui_and_pipe, [this](const json&) -> Result<json> {
            const auto launcher = svc_.launcher.get();
            auto* rec = dynamic_cast<DevRecordLauncher*>(launcher.get());
            return json{{"url", rec ? rec->last_url() : std::string{}}};
        });
#endif
    }

    Status start() override {
        auto c = host_.launch.config_file ? load_machine_config_file(*host_.launch.config_file) : load_machine_config();
        if (!c) {
            host_.config_error = c.error().message;
            return make_error("unconfigured", "machine configuration: " + host_.config_error);
        }
        host_.config = *c;
        const auto store = svc_.store.get();
        if (!store) {
            host_.config_error = "local storage unavailable";
            return make_error("storage", host_.config_error);
        }
        host_.network_enforcement = sandbox::detect_network_enforcement();
        if (const auto t = svc_.telemetry.get())
            t->emit(telemetry::Event::sandbox_enforcement, {{telemetry::Attr::network_enforcement, host_.network_enforcement}});

        IdentityConfig ic;
        ic.issuer = host_.config.idp_issuer;
        ic.client_id = host_.config.idp_client_id;
        ic.redirect_uri = host_.config.idp_redirect_uri;
        ic.scope = host_.config.idp_scope;
        std::shared_ptr<BrowserLauncher> launcher;
#ifdef SKOWORK_DEV_ENDPOINTS
        if (host_.config.dev_browser == "record") launcher = std::make_shared<DevRecordLauncher>();
#endif
        if (!launcher) launcher = std::make_shared<SystemBrowserLauncher>();
        launcher_ = publish(svc_.launcher, std::move(launcher));
        tokens_ = publish(svc_.tokens, std::make_shared<TokenManager>(ic, *store, system_clock(), *launcher_));
        cp_ = publish(svc_.control_plane, std::make_shared<ControlPlaneClient>(host_.config.control_plane_url, *tokens_));
        channel_ = publish(svc_.channel, std::make_shared<ControlChannel>(*cp_, *tokens_, *store, system_clock(), registration(*store), hooks()));

        // Offline sign-in (client/identity Offline Sign-In Policy): off ends a stored offline session at once.
        on_until_release<events::PolicyChanged>([this](const events::PolicyChanged& e) {
            if (e.policy) tokens_->set_offline_sign_in(e.policy->string("identity.offline_sign_in", "on") != "off");
        });
        tokens_->on_state_changed([this](AuthState s) {
            log::info(kAppLog, std::string("identity state: ") + to_string(s));
            auth_changed();
        });
        tokens_->on_new_access_token([this](const std::string&, long long) { auth_changed(); });
        return {};
    }

    // Every capability has registered its push handlers and subscribed by now.
    void ready() override { channel_->start(); }

    void on_stop() override {
        if (channel_) channel_->stop();
    }
    void on_release() override {
        channel_.reset();
        cp_.reset();
        tokens_.reset();
        launcher_.reset();
    }

    void add_status(json& j) const override {
        json auth = {{"state", "unconfigured"}};
        if (const auto t = svc_.tokens.get())
            auth = {{"state", to_string(t->state())},
                    {"user", t->user_principal()},
                    {"last_error", t->last_error()},
                    {"access_token_expires_at", t->access_token_expiry()},
                    {"offline_sign_in", to_string(t->offline_sign_in_status())}};
        j["auth"] = std::move(auth);
        json cp = {{"url", host_.config.control_plane_url}, {"configured", host_.config_error.empty()}, {"config_error", host_.config_error}};
        if (const auto c = svc_.channel.get()) {
            cp["connected"] = c->connected();
            cp["push_up"] = c->push_up();
            cp["offline_since"] = c->connected() ? 0 : c->offline_since();
            cp["locked"] = c->locked();
            cp["version_blocked"] = c->version_blocked();
            cp["min_version"] = c->min_version();
            cp["installation_id"] = c->installation_id();
            cp["last_ack"] = c->last_ack();
        } else {
            cp["connected"] = false;
        }
        j["control_plane"] = std::move(cp);
    }

private:
    // Also called by a sign-in that completes while the module is being released.
    void auth_changed() const {
        if (const auto c = svc_.channel.get()) c->auth_changed();
    }

    static Result<json> rpc_ok(Status s) {
        if (!s) return s.error();
        return json{{"ok", true}};
    }

    static RegistrationInfo registration(AppStore& store) {
        std::string id = store.setting(kInstallationIdKey).value_or("");
        if (id.empty()) {
            id = new_installation_id();
            (void)store.set_setting(kInstallationIdKey, id);
        }
        RegistrationInfo info;
        info.installation_id = id;
        info.machine_name = narrow(computer_name());
        info.user_principal = narrow(wb::user_principal());
        info.version = kVersion;
        info.channel = kChannel;
        info.commit = kCommit;
        info.os_build = os_build();
        info.hardware_class = hardware_class();
        return info;
    }

    ControlChannel::Hooks hooks() {
        ControlChannel::Hooks h;
        h.connection_changed = [this](bool up) {
            log::info(kAppLog, up ? "control plane connected" : "control plane disconnected");
            host_.bus.publish(events::ConnectionChanged{up});
        };
        h.min_version = [](const std::string& v, bool blocked) {
            if (blocked) log::warn(kAppLog, "this version is below the required minimum " + v);
        };
        h.revoked = [this] {
            log::warn(kAppLog, "installation revoked: stopping all Runs");
            host_.bus.publish(events::AccessRevoked{});
        };
        h.locked_changed = [this](bool locked) {
            if (!locked) host_.bus.publish(events::AccessRestored{});
        };
        h.policy_version = [this] {
            const auto p = svc_.policy.get();
            return p ? p->version() : std::string{};
        };
        h.status = [this] {
            if (host_.gate.paused()) return std::string("paused");
            const auto agent = svc_.agent.get();
            return agent && agent->executing_runs() > 0 ? std::string("running") : std::string("idle");
        };
        h.network_enforcement = [this] { return host_.network_enforcement; };
        return h;
    }

    std::shared_ptr<BrowserLauncher> launcher_;
    std::shared_ptr<TokenManager> tokens_;
    std::shared_ptr<ControlPlaneClient> cp_;
    std::shared_ptr<ControlChannel> channel_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_identity_module(ModuleContext& host) { return std::make_unique<IdentityModule>(host); }

}  // namespace wb
