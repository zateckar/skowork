// The agent browser (client/browser-use) and computer use (client/computer-use), with their tools.
#include "app/agent_service.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "browser/service.h"
#include "computer/service.h"
#include "inbox/inbox_service.h"
#include "platform/win.h"
#include "policy/store.h"
#include "sandbox/proxy.h"
#include "ui/bundles.h"
#include "ui/text16.h"

namespace wb {
namespace {

// The agent browser behind the egress proxy, its refusals in the decision log.
class BrowserModule final : public HostModule {
public:
    explicit BrowserModule(ModuleContext& host) : HostModule(host, module_names::browser, {module_names::policy, module_names::agent}) {}

    void register_rpc() override {
        // Whether browser use is available, and why not (client/browser-use Chrome Policy Compatibility).
        host_.rpc.add(methods::browser_status, kUiAndDevPipe, [this](const json&) -> Result<json> { return status(); });
    }

    Status start() override {
        proxy_ = svc_.egress_proxy.get();
        browser::BrowserEnv be;
        be.policy = [this] { return host_.policy(); };
        be.data_root = host_.data().root();
        be.quarantine_dir = narrow((host_.data().root() / "quarantine").wstring());
        be.proxy = proxy_.get();
        be.prepare_image = [this](const std::vector<std::uint8_t>& png) -> Result<model::ImagePart> {
            const auto model = svc_.model.get();
            if (!model) return make_error("unavailable", "the model client is not running");
            return model->prepare_image(png);
        };
        if (const std::string idp = browser::url_host(host_.config.idp_issuer); !idp.empty()) be.idp_hosts.push_back(idp);
        be.on_denied = [this](const std::string& run_id, const std::string& url, const policy::RuleVerdict& v) {
            const auto decisions = svc_.decisions.get();
            if (!decisions) return;
            const auto p = host_.policy();
            policy::DecisionRecord r;
            r.kind = "egress";
            r.run_id = run_id;
            r.tool = "browser";
            r.outcome = "deny";
            r.rule = v.rule;
            r.source = p ? p->source(v.rule) : "fail-closed";
            r.policy_version = p ? p->version() : 0;
            r.reason = "browser request to " + browser::url_host(url) + " refused: " + v.reason;
            (void)decisions->record(r);
        };
        browser_ = publish(svc_.browser, std::make_shared<browser::BrowserService>(std::move(be)));
        add_tools(host_, browser::browser_tools(browser_), "browser tool");
        return {};
    }

    void tick(unsigned t) override {
        if (t % 15 == 7) host_.pool.post([b = browser_] { b->tick(); });  // it closes when idle (Browser Lifecycle)
    }

    void on_stop() override {
        if (browser_) browser_->shutdown();
    }
    void on_release() override {
        browser_.reset();
        proxy_.reset();
    }

    void add_status(json& j) const override { j["browser"] = status(); }

private:
    json status() const {
        const auto b = svc_.browser.get();
        if (!b) return {{"state", "unavailable"}, {"reason", "the agent runtime is not running"}};
        const auto s = b->state();
        return {{"state", s.state}, {"reason", s.reason}, {"policy", s.policy}, {"version", s.version},
                {"running", s.running}, {"headless", s.headless}};
    }

    std::shared_ptr<sandbox::EgressProxy> proxy_;
    std::shared_ptr<browser::BrowserService> browser_;
};

// The computer.* tools, offered while policy.tools.computer.mode is allow.
class ComputerModule final : public HostModule {
public:
    explicit ComputerModule(ModuleContext& host) : HostModule(host, module_names::computer, {module_names::policy, module_names::agent}) {}

    Status start() override {
        computer::ComputerEnv ce;
        ce.policy = [this] { return host_.policy(); };
        ce.image_limits = [this] {
            const auto model = svc_.model.get();
            return model ? model->config().image : model::ImageLimits{};
        };
        ce.vision_available = [this] {
            const auto model = svc_.model.get();
            return model && model->role_info(model::Role::vision).has_value();
        };
        ce.thread_title = [this](const std::string& thread_id) {
            const auto inbox = svc_.inbox.get();
            const auto e = inbox ? inbox->store().entry(thread_id) : std::nullopt;
            return e ? e->title : std::string{};
        };
        ce.banner = [this](const std::string& title, const std::string& hotkey) {
            const std::u16string s = ui::load_bundle(host_.ui_language())
                                         .get("computer.overlay", {{"thread", ui::to_utf16(title)}, {"hotkey", ui::to_utf16(hotkey)}});
            return std::wstring(s.begin(), s.end());
        };
        ce.cancel_run = [this](const std::string& run_id, const std::string& reason) {
            if (const auto agent = svc_.agent.get()) (void)agent->runtime().cancel(run_id, reason);
        };
        computer_ = publish<computer::ComputerService>(svc_.computer, computer::ComputerService::create(std::move(ce)));
        if (computer_) add_tools(host_, computer::computer_tools(computer_), "computer tool");
        return {};
    }

    void on_stop() override {
        if (computer_) computer_->shutdown();
    }
    void on_release() override { computer_.reset(); }

private:
    std::shared_ptr<computer::ComputerService> computer_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_browser_module(ModuleContext& host) { return std::make_unique<BrowserModule>(host); }
std::unique_ptr<CapabilityModule> make_computer_module(ModuleContext& host) { return std::make_unique<ComputerModule>(host); }

}  // namespace wb
