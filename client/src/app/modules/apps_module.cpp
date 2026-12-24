// client/local-apps (add-local-apps): the app manager with the bundled runtime package next to Skowork.exe, its listener,
// the apps.* tools, the Apps view's methods and the MCP bridge.
#include "app/agent_service.h"
#include "app/apps_rpc.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "apps/apps.h"
#include "base/strings.h"
#include "platform/win.h"
#include "policy/enforcer.h"
#include "sandbox/sandbox.h"
#include "tools/files.h"

namespace wb {
namespace {

class AppsModule final : public HostModule {
public:
    explicit AppsModule(ModuleContext& host)
        : HostModule(host, module_names::apps, {module_names::policy, module_names::agent, module_names::tools}) {}

    void register_rpc() override {
#ifdef SKOWORK_DEV_ENDPOINTS
        host_.rpc.add(methods::dev_opened_urls, RpcExposure::ui_and_pipe, [this](const json&) -> Result<json> {
            const std::lock_guard lock(opened_mx_);
            return json{{"urls", opened_}};
        });
#endif
    }

    Status start() override {
        sandbox_ = svc_.sandbox.get();
        apps::AppsEnv ae;
        ae.root = host_.data().root() / "apps";
        ae.state_dir = host_.data().root() / "apps-state";
        ae.runtime_dir = exe_dir() / L"runtime" / L"node";
        ae.sandbox = sandbox_.get();
        ae.policy = [this] { return host_.policy(); };
        ae.tool_risk = [this](const std::string& id) -> std::optional<runtime::Risk> {
            const auto def = mcp_tool(id);
            if (!def || !runtime::tool_offered(*def)) return std::nullopt;
            return runtime::declared_risk(*def);
        };
        ae.call_tool = [this](const std::string& app, const std::string& tool, const json& args) { return mcp_call(app, tool, args); };
        ae.run_active = [this](const std::string& run_id) {
            const auto agent = svc_.agent.get();
            const auto r = agent ? agent->runtime().run(run_id) : std::nullopt;
            return r && !runtime::is_terminal(r->state);
        };
        ae.changed = [this] { host_.notify(contract::events::apps_changed); };
        apps_ = publish(svc_.apps, std::make_shared<apps::AppManager>(std::move(ae)));
        server_ = std::make_unique<apps::AppServer>(*apps_);

        const auto open_url = [this](const std::string& url) { this->open_url(url); };
        apps::AppToolsEnv te;
        te.apps = apps_.get();
        te.server = server_.get();
        te.open_url = open_url;
        te.created_file = [seen = svc_.seen_files.get()](const std::string& thread_id, const std::string& path) {
            tools::record_seen_file(*seen, thread_id, path);
        };
        add_tools(host_, apps::app_tools(std::move(te)), "apps tool");
        AppsRpcEnv re;
        re.apps = svc_.apps.getter();
        re.server = [this] { return server_.get(); };
        re.open_url = open_url;
        re.reveal = [](const std::string& folder) { return open_in_shell(folder, L"explore"); };
        register_apps_rpc(host_.rpc, std::move(re));
        return {};
    }

    void tick(unsigned t) override {
        if (t % 30 == 25) host_.pool.post([a = apps_] { a->tick(); });  // apps stop after 15 minutes without requests (App Lifecycle)
    }

    void on_stop() override {
        if (server_) server_->stop();
        if (apps_) apps_->shutdown();
    }
    void on_release() override {
        server_.reset();
        apps_.reset();
        sandbox_.reset();
    }

private:
    // Only the listener's own loopback URLs go to the browser.
    void open_url(const std::string& url) {
        if (!starts_with(url, "http://127.0.0.1:")) return;
#ifdef SKOWORK_DEV_ENDPOINTS
        if (host_.config.dev_open_urls == "record") {
            log::info(kAppLog, "dev: recorded app launch " + url.substr(0, url.find('?')));
            const std::lock_guard lock(opened_mx_);
            opened_.push_back(url);
            return;
        }
#endif
        if (Status s = open_in_shell(url, L"open"); !s) log::warn(kAppLog, "apps: " + s.error().message);
    }

    std::optional<runtime::ToolDef> mcp_tool(const std::string& id) const {
        const auto defs = svc_.mcp_tools.get();
        return defs ? defs->find(id) : std::nullopt;
    }

    // The MCP bridge's call (client/local-apps MCP Bridge): decided by client/policy-enforcement like any call, with the
    // origin app:<id>; nobody can approve it, so only an allow runs.
    Result<json> mcp_call(const std::string& app_id, const std::string& tool_id, const json& args) {
        const auto def = mcp_tool(tool_id);
        if (!def || !runtime::tool_offered(*def) || !def->run) return make_error("unavailable", tool_id + " is not available.");
        const auto enforcer = svc_.enforcer.get();
        if (!enforcer) return make_error("unavailable", "the policy handler is not running");
        runtime::ToolCallInfo call;
        call.run.run_id = "app:" + app_id;
        call.call_id = "app-" + app_id + "-" + std::to_string(++calls_);
        call.tool = tool_id;
        call.args = args;
        call.risk = runtime::effective_risk(*def, args);
        call.risk_declared = runtime::risk_is_declared(*def);
        if (def->resources_of) call.resources = def->resources_of(args);
        const runtime::ToolDecision d = enforcer->before_tool_call(call);
        if (d.kind != runtime::ToolDecision::Kind::allow) return make_error("denied", "Policy does not allow this call: " + d.reason);
        runtime::ToolContext ctx;
        ctx.run_id = call.run.run_id;
        ctx.call_id = call.call_id;
        const runtime::ToolOutput out = def->run(ctx, args);
        if (!out.ok) return make_error("tool_failed", out.content);
        json parsed = json::parse(out.content, nullptr, false);
        return parsed.is_discarded() ? json(out.content) : parsed;
    }

    std::shared_ptr<sandbox::Sandbox> sandbox_;
    std::shared_ptr<apps::AppManager> apps_;
    std::unique_ptr<apps::AppServer> server_;
    std::atomic<long long> calls_{0};
    std::mutex opened_mx_;  // dev_open_urls "record" (development builds)
    std::vector<std::string> opened_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_apps_module(ModuleContext& host) { return std::make_unique<AppsModule>(host); }

}  // namespace wb
