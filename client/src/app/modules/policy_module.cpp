// Policy enforcement and the tool sandbox (client/policy-enforcement, client/tool-sandbox): the signed Policy bundle, the
// handler that decides every tool call, folder grants, the approval log and the egress proxy.
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "apps/apps.h"
#include "base/strings.h"
#include "channel/control_channel.h"
#include "channel/control_plane.h"
#include "identity/token_manager.h"
#include "mcp/manager.h"
#include "platform/win.h"
#include "policy/enforcer.h"
#include "policy/manager.h"
#include "policy/store.h"
#include "sandbox/proxy.h"
#include "sandbox/sandbox.h"
#include "storage/app_store.h"
#include "telemetry/collector.h"
#include "tools/shell.h"

#include <algorithm>

namespace wb {
namespace {

class PolicyModule final : public HostModule {
public:
    explicit PolicyModule(ModuleContext& host)
        : HostModule(host, module_names::policy, {module_names::storage, module_names::identity}) {}

    // Policy visibility, "why denied" and folder grants (client/policy-enforcement). The UI only in release builds.
    void register_rpc() override {
        constexpr RpcExposure ex = kUiAndDevPipe;
        RpcRegistry& rpc = host_.rpc;
        rpc.add(methods::policy_summary, ex, [this](const json&) -> Result<json> { return summary(); });
        rpc.add(methods::policy_refresh, ex, [this](const json&) -> Result<json> {
            const auto policy = svc_.policy.get();
            if (!policy) return make_error("unavailable", "policy enforcement is not running");
            if (Status s = policy->refresh(); !s) return s.error();
            return policy->status();
        });
#ifdef SKOWORK_DEV_ENDPOINTS
        // How the policy in force would decide a tool call, without running it (end-to-end tests of rollouts).
        rpc.add(methods::policy_evaluate, RpcExposure::ui_and_pipe, [this](const json& p) -> Result<json> {
            const auto enforcer = svc_.enforcer.get();
            if (!enforcer) return make_error("unavailable", "policy enforcement is not running");
            runtime::ToolCallInfo call;
            call.tool = jstr(p, "tool");
            const auto risk = runtime::parse_risk(jstr(p, "risk", "external"));
            if (call.tool.empty() || !risk) return make_error("invalid_params", "tool and a valid risk are required");
            call.risk = *risk;
            call.risk_declared = true;
            call.run.unattended = jbool(p, "unattended");
            const policy::Verdict v = enforcer->evaluate(call);
            return json{{"decision", policy::to_string(v.decision)}, {"rule", v.rule}, {"source", v.source}, {"reason", v.reason},
                        {"policy_version", v.policy_version}};
        });
#endif
        rpc.add(methods::policy_explain, ex, [this](const json& p) -> Result<json> {
            const auto decisions = svc_.decisions.get();
            if (!decisions) return make_error("unavailable", "no approval log");
            const auto r = decisions->for_call(jstr(p, "call_id"));
            if (!r) return make_error("not_found", "no policy decision was recorded for this call");
            json j = policy::to_json(*r);
            const auto cur = host_.policy();
            j["groups"] = cur ? json(cur->bundle().groups) : json::array();
            return j;
        });
        rpc.add(methods::policy_log, ex, [this](const json& p) -> Result<json> {
            const auto decisions = svc_.decisions.get();
            if (!decisions) return make_error("unavailable", "no approval log");
            json out = json::array();
            for (const auto& r : decisions->recent(static_cast<int>(std::clamp<long long>(jint(p, "limit", 100), 1, 1000))))
                out.push_back(policy::to_json(r));
            return json{{"records", out}};
        });
        rpc.add(methods::policy_grants_add, ex, [this](const json& p) { return add_grant(p); });
        rpc.add(methods::policy_grants_remove, ex, [this](const json& p) -> Result<json> {
            const auto grants = svc_.grants.get();
            if (!grants) return make_error("unavailable", "policy enforcement is not running");
            auto folder = policy::canonicalize(jstr(p, "folder"));
            if (Status s = grants->revoke(folder ? *folder : jstr(p, "folder")); !s) return s.error();
            return json{{"ok", true}};
        });
    }

    Status start() override {
        store_ = svc_.store.get();
        // Policy bundles: fetched after sign-in, on policy-changed and every 6 hours.
        policy::PolicyManager::Deps pd;
        pd.fetch_bundle = [this]() -> Result<json> {
            const auto channel = svc_.channel.get();
            const auto cp = svc_.control_plane.get();
            const std::string base = channel ? channel->services().policy : std::string{};
            if (base.empty() || !cp) return make_error("unavailable", "not registered with the control plane");
            return cp->call_json("GET", base + "/bundle");
        };
        pd.fetch_keys = [this]() -> Result<json> {
            const auto cp = svc_.control_plane.get();
            if (!cp) return make_error("unavailable", "not registered with the control plane");
            return cp->call_json("GET", "/.well-known/policy-keys.json");
        };
        pd.user_principal = [this] { return host_.user_principal(); };
        pd.on_change = [this](const std::shared_ptr<const policy::EffectivePolicy>& p) {
            log::info(kAppLog, p ? "policy version " + std::to_string(p->version()) + " applies to the next tool call" : "policy cleared");
            host_.bus.publish(events::PolicyChanged{p});
        };
        policy_ = publish(svc_.policy, std::make_shared<policy::PolicyManager>(*store_, system_clock(), pd));
        decisions_ = publish(svc_.decisions, std::make_shared<policy::DecisionLog>(store_->db()));
        decisions_->set_observer([this](const policy::DecisionRecord& r) {
            if (const auto t = svc_.telemetry.get()) telemetry::record_decision(*t, r);
        });
        grants_ = publish(svc_.grants, std::make_shared<policy::FolderGrants>(store_->db()));
        start_sandbox();
        start_enforcer();

        on<events::ConnectionChanged>([this](const events::ConnectionChanged& e) {
            if (e.up) refresh("connected");
        });
        svc_.channel.get()->on_push(contract::push::policy_changed, [this](const PushEnvelope&) { refresh("policy-changed"); });
        // The cached bundle first, so every later module starts with the policy in force: the last accepted bundle, valid
        // until it expires (offline use). Its identity.offline_sign_in applies before the first refresh (client/identity).
        policy_->load_cached();
        host_.pool.post([this] {
            if (const auto tokens = svc_.tokens.get()) tokens->start();
        });
        return {};
    }

    void tick(unsigned t) override {
        // At least every 6 hours (client/policy-enforcement Policy Retrieval And Refresh).
        if (t % 60 == 15 && host_.connected() && policy_->refresh_due()) refresh("periodic");
    }

    void on_release() override {
        enforcer_.reset();
        sandbox_.reset();
        proxy_.reset();
        grants_.reset();
        decisions_.reset();
        policy_.reset();
        store_.reset();
    }

    void add_status(json& j) const override {
        const auto p = svc_.policy.get();
        j["policy"] = p ? p->status() : json{{"state", "none"}};
    }

private:
    void refresh(const char* why) {
        if (refreshing_.exchange(true)) return;
        host_.pool.post([this, why] {
            if (const Status s = policy_->refresh(); !s) log::warn(kAppLog, std::string("policy refresh (") + why + "): " + s.error().message);
            refreshing_ = false;
        });
    }

    // The egress proxy checks hosts against the policy in force at each request and logs every refusal.
    void start_sandbox() {
        proxy_ = publish(svc_.egress_proxy, std::make_shared<sandbox::EgressProxy>(
            [this](const std::string& host) -> policy::RuleVerdict {
                const auto p = policy_->current();
                if (!p) return {false, "fail-closed", "no valid policy is in force"};
                return policy::check_egress_host(host, p->strings("network.egress_allow"), p->strings("network.egress_deny"));
            },
            [this](const sandbox::EgressProxy::Owner& o, const std::string& host, const policy::RuleVerdict& v) {
                const auto p = policy_->current();
                policy::DecisionRecord r;
                r.kind = "egress";
                r.run_id = o.run_id;
                r.call_id = o.call_id;
                r.tool = o.tool;
                r.outcome = "deny";
                r.rule = v.rule;
                r.source = p ? p->source(v.rule) : "fail-closed";
                r.policy_version = p ? p->version() : 0;
                r.reason = "connection to " + host + " refused: " + v.reason;
                (void)decisions_->record(r);
            }));
        sandbox_ = publish(svc_.sandbox, std::make_shared<sandbox::Sandbox>(proxy_.get()));
    }

    // The mandatory policy handler: decisions from the Policy bundle in force.
    void start_enforcer() {
        policy::EnforcerEnv env;
        env.policy = [this] { return policy_->current(); };
        std::error_code ec;
        const auto workspace = host_.data().root() / "workspace";
        std::filesystem::create_directories(workspace, ec);
        env.workspace = narrow(workspace.wstring());
        env.data_root = narrow(host_.data().root().wstring());
        env.grants = [this] { return grants_->list(); };
        env.app_folders = [this](const std::string& run_id) {
            const auto apps = svc_.apps.get();
            return apps ? apps->folders_for(run_id) : std::vector<std::string>{};
        };
        env.log = decisions_.get();
        env.unavailable = [this](const std::string& id) -> std::optional<std::string> {
            if (starts_with(id, "mcp:")) {
                const auto m = svc_.mcp.get();
                return m ? m->tool_unavailable(id) : std::optional<std::string>("the MCP client is not running");
            }
            if (id != "shell.run") return std::nullopt;
            tools::ShellToolEnv se;
            se.policy = [this] { return policy_->current(); };
            return tools::shell_unavailable(se);
        };
        enforcer_ = publish(svc_.enforcer, std::make_shared<policy::PolicyEnforcer>(std::move(env)));
    }

    json summary() {
        const auto manager = svc_.policy.get();
        json j = manager ? manager->status() : json{{"state", "none"}};
        const auto p = manager ? manager->current() : nullptr;
        j["grants"] = json::array();
        if (const auto grants = svc_.grants.get())
            for (const auto& g : grants->list()) j["grants"].push_back({{"folder", g.folder}, {"write", g.write}});
        if (!p) {
            j["explanation"] = "No valid policy is in force. Only your own Threads can be read until Skowork refreshes its policy.";
            return j;
        }
        const auto val = [&](const char* key) { const json* v = p->find(key); return v ? *v : json(); };
        j["models"] = p->is_set("llm.models") ? val("llm.models") : json("server default");
        j["tools"] = {{"rules", val("tools.rules")}, {"risk", val("tools.risk")}, {"shell_mode", p->string("tools.shell.mode", "off")},
                      {"computer_mode", p->string("tools.computer.mode", "off")}};
        tools::ShellToolEnv se;
        se.policy = [p] { return p; };
        const auto why = tools::shell_unavailable(se);
        j["tools"]["shell_executable"] = p->string("tools.shell.executable", "powershell");
        j["tools"]["shell_unavailable"] = why ? json(*why) : json(nullptr);
        j["unattended"] = {{"allowed_risk", val("unattended.allowed_risk")}, {"rules", val("unattended.rules")}};
        j["filesystem"] = {{"read", val("filesystem.read")}, {"write", val("filesystem.write")}, {"deny", val("filesystem.deny")},
                           {"grantable", val("filesystem.grantable")}};
        j["network"] = {{"egress_allow", val("network.egress_allow")}, {"egress_deny", val("network.egress_deny")},
                        {"enforcement", host_.network_enforcement}};
        j["sources"] = p->bundle().src;
        return j;
    }

    Result<json> add_grant(const json& p) {
        const auto grants = svc_.grants.get();
        if (!grants) return make_error("unavailable", "policy enforcement is not running");
        const auto cur = host_.policy();
        if (!cur) return make_error("policy_denied", "no valid policy is in force");
        auto folder = policy::canonicalize(jstr(p, "folder"));
        if (!folder) return folder.error();
        const std::string root = narrow(host_.data().root().wstring());
        std::vector<std::string> grantable;
        for (const auto& g : cur->strings("filesystem.grantable")) grantable.push_back(policy::expand_environment(g, {{"SKOWORK_DATA", root}}));
        // The client's data root is never grantable (Filesystem Defaults).
        const auto data_root = policy::canonicalize(root);
        if (!data_root || (!data_root->empty() && policy::path_within(*folder, *data_root)))
            return make_error("policy_denied", "the Skowork data folder cannot be granted");
        if (Status s = grants->grant(*folder, jbool(p, "write"), grantable); !s) return s.error();
        return json{{"folder", *folder}, {"write", jbool(p, "write")}};
    }

    std::shared_ptr<AppStore> store_;
    std::shared_ptr<policy::PolicyManager> policy_;
    std::shared_ptr<policy::DecisionLog> decisions_;
    std::shared_ptr<policy::FolderGrants> grants_;
    std::shared_ptr<sandbox::EgressProxy> proxy_;
    std::shared_ptr<sandbox::Sandbox> sandbox_;
    std::shared_ptr<policy::PolicyEnforcer> enforcer_;
    std::atomic<bool> refreshing_{false};
};

}  // namespace

std::unique_ptr<CapabilityModule> make_policy_module(ModuleContext& host) { return std::make_unique<PolicyModule>(host); }

}  // namespace wb
