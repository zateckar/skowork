// client/model-access: the model client over the LLM gateway, with its limits read from the policy in force.
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "channel/control_channel.h"
#include "identity/token_manager.h"
#include "model/transport.h"
#include "storage/app_store.h"

#include <limits>

namespace wb {
namespace {

class ModelModule final : public HostModule {
public:
    explicit ModelModule(ModuleContext& host)
        : HostModule(host, module_names::model, {module_names::storage, module_names::identity, module_names::policy}) {}

    Status start() override {
        if (svc_.store.get()->read_only()) return make_error("storage", "local storage is read-only");
        tokens_ = svc_.tokens.get();
        auth_ = std::make_unique<model::TokenManagerAuth>(*tokens_);
        model::ModelClientConfig mc;
        mc.gateway_url = [this] {
            const auto c = svc_.channel.get();
            return c ? c->services().gateway : std::string{};
        };
        mc.installation_id = [this] {
            const auto c = svc_.channel.get();
            return c ? c->installation_id() : std::string{};
        };
        // client/model-access Request Timeouts: read on every request, so a policy change applies to the next one.
        const auto seconds = [this](const char* key) {
            const long long s = policy_number(key);
            return std::chrono::milliseconds(s > 0 ? s * 1000 : 0);
        };
        mc.connect_timeout_now = [seconds] { return seconds("llm.timeouts.connect_seconds"); };
        mc.idle_timeout_now = [seconds] { return seconds("llm.timeouts.idle_seconds"); };
        mc.max_images_per_request_now = [this] {
            const long long n = policy_number("llm.max_images_per_request");
            return n > 0 && n <= std::numeric_limits<int>::max() ? static_cast<int>(n) : 0;
        };
        model_ = publish(svc_.model, std::make_shared<model::ModelClient>(mc, *auth_, transport_));
        on<events::ConnectionChanged>([this](const events::ConnectionChanged& e) {
            if (e.up) host_.pool.post([this] {
                if (auto r = model_->refresh_roles(); !r.ok())
                    log::warn(kAppLog, "model roles: " + r.failure().code + " " + r.failure().message);
            });
        });
        return {};
    }

    // fix-client-quit D1: model requests in flight end now; background work is not awaited. Work they were doing stays
    // queued and is done after the next start.
    void begin_stop() override { model_->close(); }

    void on_release() override {
        model_.reset();
        auth_.reset();
        tokens_.reset();
    }

private:
    long long policy_number(const char* key) const {
        const auto p = host_.policy();
        const json* v = p ? p->find(key) : nullptr;
        return v && v->is_number_integer() ? v->get<long long>() : 0;
    }

    model::WinHttpTransport transport_;
    std::shared_ptr<TokenManager> tokens_;
    std::unique_ptr<model::TokenManagerAuth> auth_;
    std::shared_ptr<model::ModelClient> model_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_model_module(ModuleContext& host) { return std::make_unique<ModelModule>(host); }

}  // namespace wb
