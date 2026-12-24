// client/skills: the Skills of the registry, synced and verified, and the catalogue of the five tiers on disk.
#include "app/agent_service.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "base/encoding.h"
#include "channel/control_channel.h"
#include "channel/control_plane.h"
#include "mcp/manager.h"
#include "platform/crypto.h"
#include "platform/win.h"
#include "skills/catalog.h"
#include "skills/sync.h"
#include "storage/app_store.h"

namespace wb {
namespace {

class SkillsModule final : public HostModule {
public:
    explicit SkillsModule(ModuleContext& host)
        : HostModule(host, module_names::skills, {module_names::storage, module_names::identity, module_names::policy, module_names::model}) {}

    void register_rpc() override {
        RpcRegistry& rpc = host_.rpc;
        // The Skills section of Settings: every name with its active copy and what the others are.
        rpc.add(methods::skills_catalog, kUiAndDevPipe, [this](const json& p) -> Result<json> {
            const auto catalog = svc_.skill_catalog.get();
            if (!catalog) return json{{"skills", json::array()}};
            if (jbool(p, "reload")) catalog->reload();
            json list = catalog->list();
            // Registry Skills: the version to roll back to, a pin, a pending update (Skill Updates And Rollback).
            if (const auto sync = svc_.skill_sync.get())
                for (const json& st : sync->state())
                    for (json& item : list)
                        if (jstr(item, "name") == jstr(st, "name") && jstr(item, "tier") == jstr(st, "tier")) {
                            item["previous"] = st["previous"];
                            item["held"] = st["held"];
                            item["offer"] = st["offer"];
                        }
            return json{{"skills", std::move(list)}};
        });
        rpc.add(methods::skills_rollback, RpcExposure::ui,
                [this](const json& p) { return change(p, [](skills::SkillSync& s, skills::Tier t, const std::string& n) { return s.rollback(t, n); }); });
        rpc.add(methods::skills_update, RpcExposure::ui,
                [this](const json& p) { return change(p, [](skills::SkillSync& s, skills::Tier t, const std::string& n) { return s.update(t, n); }); });
        rpc.add(methods::skills_sync, kUiAndDevPipe, [this](const json&) -> Result<json> {
            const auto sync = svc_.skill_sync.get();
            if (!sync) return make_error("unavailable", "Skills are not running");
            auto r = sync->sync();
            if (r) synced_at_ = system_clock().unix_seconds();
            return r;
        });
    }

    Status start() override {
        sync_ = publish(svc_.skill_sync, std::make_shared<skills::SkillSync>(sync_env()));
        catalog_ = publish(svc_.skill_catalog, std::make_shared<skills::Catalog>(catalog_env()));
        on<events::ConnectionChanged>([this](const events::ConnectionChanged& e) {
            if (e.up) sync("connected");
        });
        const auto channel = svc_.channel.get();
        channel->on_push(contract::push::skills_changed, [this](const PushEnvelope&) { sync("skills-changed"); });
        // Skill Revocation: removed at once, and the subagents running it stop (the sync would catch up a missed push).
        channel->on_push(contract::push::skill_revoked, [this](const PushEnvelope& e) {
            // A payload that is not an object must not throw here: this runs on the channel's own thread.
            host_.pool.post([this, name = jstr(e.payload, "name"),
                             versions = e.payload.contains("versions") ? e.payload["versions"] : json(json::array()),
                             reason = jstr(e.payload, "reason", "revoked")] { sync_->revoke(name, versions, reason); });
        });
        return {};
    }

    void tick(unsigned t) override {
        if (t % 600 == 45 && host_.connected() && system_clock().unix_seconds() - synced_at_.load() >= 24 * 3600) sync("periodic");
    }

    void on_release() override {
        catalog_.reset();
        sync_.reset();
    }

private:
    Result<json> change(const json& p, const std::function<Status(skills::SkillSync&, skills::Tier, const std::string&)>& apply) {
        const auto t = skills::parse_tier(jstr(p, "tier"));
        if (!t || *t == skills::Tier::builtin || *t == skills::Tier::priv)
            return make_error("invalid_params", "tier must be org, group or shared");
        const auto sync = svc_.skill_sync.get();
        if (!sync) return make_error("unavailable", "Skills are not running");
        if (Status s = apply(*sync, *t, jstr(p, "name")); !s) return s.error();
        return json{{"ok", true}};
    }

    // Skill Sync: at start, after reconnecting, on a skills-changed push and at least every 24 hours.
    void sync(const char* why) {
        if (syncing_.exchange(true)) return;
        host_.pool.post([this, why] {
            auto r = sync_->sync();
            if (r) {
                synced_at_ = system_clock().unix_seconds();
                for (const char* k : {"installed", "updated", "offered", "removed", "refused"})
                    if (const json* a = jarr(*r, k); a && !a->empty())
                        log::info(kAppLog, std::string("skills ") + k + " (" + why + "): " + a->dump());
            } else {
                log::warn(kAppLog, std::string("skill sync (") + why + "): " + r.error().message);
            }
            syncing_ = false;
        });
    }

    // Skill installation from the registry (client/skills Skill Sync; design D5, D8).
    skills::SyncEnv sync_env() {
        skills::SyncEnv ye;
        ye.data_dir = host_.data().root() / "skills";
        const auto registry = [this](std::string& base) -> std::shared_ptr<ControlPlaneClient> {
            const auto c = svc_.channel.get();
            base = c ? c->services().skills : std::string{};
            return base.empty() ? nullptr : svc_.control_plane.get();
        };
        const auto unregistered = [] { return make_error("unavailable", "not registered with the control plane"); };
        ye.fetch_list = [registry, unregistered]() -> Result<json> {
            std::string base;
            const auto cp = registry(base);
            if (!cp) return unregistered();
            return cp->call_json("GET", base + "/sync");
        };
        ye.fetch_content = [registry, unregistered](const std::string& digest) -> Result<std::string> {
            std::string base;
            const auto cp = registry(base);
            if (!cp) return unregistered();
            CallOptions o;
            o.idle_timeout = std::chrono::milliseconds(60000);
            auto r = cp->call("GET", base + "/content/" + digest, {}, o);
            if (!r) return r.error();
            if (r->status != 200) return make_error("http", "Skill download: HTTP " + std::to_string(r->status));
            return std::move(r->body);
        };
        ye.fetch_keys = [this, unregistered]() -> Result<json> {
            const auto cp = svc_.control_plane.get();
            if (!cp) return unregistered();
            return cp->call_json("GET", "/.well-known/skowork-skill-keys.json");
        };
        ye.post_usage = [registry, unregistered](const json& body) -> Status {
            std::string base;
            const auto cp = registry(base);
            if (!cp) return unregistered();
            auto r = cp->call_json("POST", base + "/usage", body);
            if (!r) return r.error();
            return {};
        };
        ye.sha256_hex = [](std::string_view b) { return hex_encode(sha256(b)); };
        ye.verify_jws = [](const std::string& jws, const json& keys) -> Result<json> {
            const auto jwt = parse_jwt(jws);
            if (!jwt || jwt->alg() != "ES256" || jstr(jwt->header, "typ") != skills::kSkillSignatureTyp)
                return make_error("signature", "not a Skill signature");
            if (Status s = verify_jwt_signature(*jwt, keys); !s) return s.error();
            return jwt->payload;
        };
        ye.install_from = [this] {
            const auto p = host_.policy();
            const json* v = p ? p->find("skills.install_from") : nullptr;
            return v && v->is_array() ? json_strings(*v) : std::vector<std::string>{"org", "group", "shared"};
        };
        ye.auto_update = [this] {
            const auto p = host_.policy();
            const json* v = p ? p->find("skills.auto_update") : nullptr;
            return !(v && v->is_boolean() && !v->get<bool>());
        };
        ye.security_event = [this](const std::string& kind, const std::string& message) {
            if (const auto store = svc_.store.get()) (void)store->security_event(kind, message);
            log::warn(kAppLog, "skills: " + kind + ": " + message);
        };
        ye.stop_skill = [this](const std::string& name, const std::string& reason) {
            if (const auto agent = svc_.agent.get()) agent->runtime().stop_skill(name, reason);
        };
        ye.changed = [this] {
            if (const auto catalog = svc_.skill_catalog.get()) catalog->reload();
            host_.bus.publish(events::SkillsChanged{});
        };
        return ye;
    }

    // The Skill catalogue (client/skills Skill Load Tiers): built-in Skills next to the executable, the others under the
    // data root.
    skills::CatalogEnv catalog_env() {
        skills::CatalogEnv se;
        se.verify = [this](skills::Tier tier, const std::filesystem::path& folder) { return sync_->verify_installed(tier, folder); };
        se.builtin_dir = exe_dir() / L"skills";
        se.data_dir = host_.data().root() / "skills";
        se.locked = [this] {
            const auto p = host_.policy();
            const json* v = p ? p->find("skills.locked") : nullptr;
            return v ? json_strings(*v) : std::vector<std::string>{};
        };
        se.mcp_unavailable = [this](const std::string& server) -> std::optional<std::string> {
            const auto m = svc_.mcp.get();
            return m ? m->server_unavailable(server) : std::optional<std::string>("the MCP client is not running");
        };
        se.tools = [this] {
            const auto agent = svc_.agent.get();
            return agent ? agent->runtime().tool_facts() : std::vector<skills::ToolFacts>{};
        };
        return se;
    }

    std::shared_ptr<skills::SkillSync> sync_;
    std::shared_ptr<skills::Catalog> catalog_;
    std::atomic<bool> syncing_{false};
    std::atomic<long long> synced_at_{0};  // unix seconds of the last successful sync
};

}  // namespace

std::unique_ptr<CapabilityModule> make_skills_module(ModuleContext& host) { return std::make_unique<SkillsModule>(host); }

}  // namespace wb
