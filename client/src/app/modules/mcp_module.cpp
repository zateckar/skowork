// client/mcp-client (add-core-tools-and-mcp design D8): catalog servers from the Policy bundle, their tools in the runtime
// as mcp:<server>/<tool>. client/api-connectors: the same bundle, their operations as tools, calls through the control plane.
#include "app/agent_service.h"
#include "api_connectors/connectors.h"
#include "app/build_info.h"
#include "app/connectors_rpc.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "channel/control_channel.h"
#include "channel/control_plane.h"
#include "identity/token_manager.h"
#include "mcp/manager.h"
#include "platform/http.h"
#include "policy/egress.h"
#include "sandbox/sandbox.h"
#include "storage/app_store.h"

namespace wb {
namespace {

class McpModule final : public HostModule {
public:
    explicit McpModule(ModuleContext& host) : HostModule(host, module_names::mcp, {module_names::policy, module_names::agent}) {}

    Status start() override {
        sandbox_ = svc_.sandbox.get();
        guard_ = std::make_unique<policy::EgressGuard>([this] { return host_.policy(); });
        defs_ = publish(svc_.mcp_tools, std::make_shared<McpToolDefs>());
        mcp_ = publish(svc_.mcp, std::make_shared<mcp::McpManager>(mcp_env()));

        connectors::ManagerEnv ce;
        ce.policy = [this] { return host_.policy(); };
        ce.request = connector_request();
        ce.add_tool = [this](runtime::ToolDef d) { return add_tool(std::move(d)); };
        ce.remove_tool = [this](const std::string& id) { return remove_tool(id); };
        ce.on_status = [this] { host_.bus.publish(events::StatusChanged{}); };
        connectors_ = publish(svc_.connectors, std::make_shared<connectors::ConnectorManager>(std::move(ce)));
        register_connectors_rpc(host_.rpc, [this] { return connector_request(); });

        // The catalog arrives in the bundle (Catalog Updates Applied Live).
        on<events::PolicyChanged>([this](const events::PolicyChanged&) { apply(); });
        apply();  // the bundle in force now
        return {};
    }

    void tick(unsigned t) override {
        if (t % 30 == 20) host_.pool.post([m = mcp_] { m->tick(); });  // idle stop and retries (Server Lifecycle)
    }

    void on_stop() override {
        if (mcp_) mcp_->shutdown();
    }
    void on_release() override {
        connectors_.reset();
        mcp_.reset();
        defs_.reset();
        guard_.reset();
        sandbox_.reset();
    }

    void add_status(json& j) const override {
        const auto m = svc_.mcp.get();
        j["mcp"] = m ? m->status() : json::array();
        const auto c = svc_.connectors.get();
        j["api_connectors"] = c ? c->status() : json::array();
    }

private:
    void apply() {
        host_.pool.post([m = mcp_] { m->apply(); });
        host_.pool.post([c = connectors_] { c->apply(); });
    }

    Status add_tool(runtime::ToolDef d) {
        const auto agent = svc_.agent.get();
        if (!agent) return make_error("unavailable");
        return agent->runtime().add_tool(std::move(d));
    }
    bool remove_tool(const std::string& id) {
        const auto agent = svc_.agent.get();
        return agent && agent->runtime().remove_tool(id);
    }

    mcp::McpEnv mcp_env() {
        mcp::McpEnv me;
        me.policy = [this] { return host_.policy(); };
        me.sandbox = sandbox_.get();
        me.http = &http();
        me.guard = guard_.get();
        me.data_dir = host_.data().root() / "mcp";
        me.client_version = kVersion;
        me.fetch_package = [this](const std::string& sha) -> Result<std::string> {
            const auto channel = svc_.channel.get();
            const auto cp = svc_.control_plane.get();
            const std::string base = channel ? channel->services().mcp : std::string{};
            if (base.empty() || !cp) return make_error("unavailable", "not registered with the control plane");
            CallOptions o;
            o.idle_timeout = std::chrono::milliseconds(60000);
            auto r = cp->call("GET", base + "/packages/" + sha, {}, o);
            if (!r) return r.error();
            if (r->status != 200) return make_error("http", "package download: HTTP " + std::to_string(r->status));
            return std::move(r->body);
        };
        // use-idp-tokens-for-mcp D1: the same identity-provider token the control plane gets.
        me.user_token = [this](bool force) -> Result<std::string> {
            const auto tokens = svc_.tokens.get();
            if (!tokens) return make_error("unavailable", "not signed in");
            auto t = tokens->access_token();
            if (!t || !force) return t;
            return tokens->refresh_after_unauthorized(*t);
        };
        me.security_event = [this](const std::string& kind, const json& detail) {
            if (const auto store = svc_.store.get()) (void)store->security_event(kind, detail.dump());
        };
        me.add_tool = [this](runtime::ToolDef d) {
            defs_->put(d);
            return add_tool(std::move(d));
        };
        me.remove_tool = [this](const std::string& id) {
            defs_->remove(id);
            return remove_tool(id);
        };
        me.on_status = [this] { host_.bus.publish(events::StatusChanged{}); };
        return me;
    }

    // The control-plane request of the signed-in client for the connector calls and the personal access token (the bearer
    // token is the client's own, as for every control-plane call).
    connectors::Request connector_request() {
        return [this](const std::string& method, const std::string& path, const std::string& body) -> Result<HttpResponse> {
            const auto cp = svc_.control_plane.get();
            if (!cp) return make_error("unavailable", "not registered with the control plane");
            CallOptions o;
            o.idle_timeout = std::chrono::milliseconds(60000);  // a connector call may take its full 30 s limit
            return cp->call(method, path, body, o);
        };
    }

    std::shared_ptr<sandbox::Sandbox> sandbox_;
    std::unique_ptr<policy::EgressGuard> guard_;
    std::shared_ptr<McpToolDefs> defs_;
    std::shared_ptr<mcp::McpManager> mcp_;
    std::shared_ptr<connectors::ConnectorManager> connectors_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_mcp_module(ModuleContext& host) { return std::make_unique<McpModule>(host); }

}  // namespace wb
