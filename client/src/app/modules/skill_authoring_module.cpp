// Skill authoring (client/skills; add-skills design D10): the editor, Save as skill, test runs and publishing.
#include "app/agent_service.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "app/skill_authoring.h"
#include "base/url.h"
#include "channel/control_channel.h"
#include "channel/control_plane.h"
#include "inbox/inbox_service.h"
#include "skills/catalog.h"
#include "storage/agent_skills.h"
#include "storage/app_store.h"

namespace wb {
namespace {

// The JSON body of a registry answer, or its error.
Result<json> registry_answer(const Result<HttpResponse>& r) {
    if (!r) return r.error();
    auto j = parse_json(r->body);
    if (r->status < 200 || r->status >= 300) {
        const std::string http = "HTTP " + std::to_string(r->status);
        const json* e = j ? jobj(*j, "error") : nullptr;
        return make_error(e ? jstr(*e, "code", "http") : "http", e ? jstr(*e, "message", http) : http);
    }
    if (!j) return make_error("http", "the registry's answer could not be read");
    return std::move(*j);
}

class SkillAuthoringModule final : public HostModule {
public:
    explicit SkillAuthoringModule(ModuleContext& host)
        : HostModule(host, module_names::skill_authoring, {module_names::skills, module_names::agent, module_names::inbox}) {}

    Status start() override {
        authoring_ = publish(svc_.skill_authoring, std::make_shared<SkillAuthoring>(env()));
        authoring_->register_rpc(host_.rpc, kUiAndDevPipe);
        return {};
    }
    void on_release() override { authoring_.reset(); }

private:
    // The registry's address; empty while not registered.
    std::string registry() const {
        const auto c = svc_.channel.get();
        return c ? c->services().skills : std::string{};
    }

    SkillAuthoringEnv env() {
        SkillAuthoringEnv env;
        env.private_dir = host_.data().root() / "skills" / "private";
        env.previous_dir = host_.data().root() / "skills" / "previous";
        env.reload = [this] {
            if (const auto catalog = svc_.skill_catalog.get()) catalog->reload();
            host_.bus.publish(events::SkillsChanged{});  // a Skill saved or installed here
        };
        env.forget_agent_record = [this](const std::string& name) {
            if (const auto store = svc_.store.get()) (void)AgentSkillRecords(store->db()).forget(name);
        };
        env.conversation = [this](const std::string& thread) {
            const auto agent = svc_.agent.get();
            return agent ? agent->runtime().conversation(thread) : std::vector<model::ChatMessage>{};
        };
        env.title = [this](const std::string& thread) {
            const auto inbox = svc_.inbox.get();
            const auto e = inbox ? inbox->store().entry(thread) : std::nullopt;
            return e ? e->title : std::string();
        };
        env.tool_risk = [this](const std::string& tool) {
            if (const auto agent = svc_.agent.get())
                for (const auto& f : agent->runtime().tool_facts())
                    if (f.id == tool) return f.risk;
            return std::string();
        };
        env.user_names = [] { return user_display_names(); };
        env.model = [this](const std::string& thread, const std::string& system, const std::string& user) {
            model::ChatRequest req;
            req.role = model::Role::main;
            req.messages = {{"system", system, {}, {}, {}}, {"user", user, {}, {}, {}}};
            req.thread_id = thread;
            req.feature = "skill_draft";
            return ask_model(host_, std::move(req));
        };
        env.create_thread = [this](const std::string& title, const json& ref) { return host_.new_thread(title, "system", ref, /*unread=*/false); };
        env.send = [this](const std::string& thread, const std::string& text) -> Status {
            const auto agent = svc_.agent.get();
            if (!agent) return make_error("unavailable", "the agent runtime is not running");
            auto r = agent->runtime().send_message(thread, text, runtime::MessageMode::queue);
            if (!r) return r.error();
            return {};
        };
        env.publish_scopes = [this] {
            const auto p = host_.policy();
            const json* v = p ? p->find("skills.publish") : nullptr;
            return v && v->is_array() ? json_strings(*v) : std::vector<std::string>{"shared"};
        };
        env.groups = [this] {
            const auto p = host_.policy();
            return p ? p->bundle().groups : std::vector<std::string>{};
        };
        const auto unregistered = [] { return make_error("unavailable", "not registered with the control plane"); };
        env.publish = [this, unregistered](const std::string& query, const std::string& zip) -> Result<json> {
            const auto cp = svc_.control_plane.get();
            const std::string base = registry();
            if (base.empty() || !cp) return unregistered();
            CallOptions o;
            o.content_type = "application/zip";
            o.idle_timeout = std::chrono::milliseconds(60000);
            return registry_answer(cp->call("POST", base + "/packages?" + query, zip, o));
        };
        env.mine = [this, unregistered]() -> Result<json> {
            const auto cp = svc_.control_plane.get();
            const std::string base = registry();
            if (base.empty() || !cp) return unregistered();
            return cp->call_json("GET", base + "/mine");
        };
        env.withdraw = [this, unregistered](const std::string& name, const std::string& version) -> Result<json> {
            const auto cp = svc_.control_plane.get();
            const std::string base = registry();
            if (base.empty() || !cp) return unregistered();
            CallOptions o;
            o.content_type = "application/json";
            return registry_answer(cp->call("POST", base + "/" + url_encode(name) + "/versions/" + url_encode(version) + "/withdraw", "{}", o));
        };
        return env;
    }

    std::shared_ptr<SkillAuthoring> authoring_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_skill_authoring_module(ModuleContext& host) { return std::make_unique<SkillAuthoringModule>(host); }

}  // namespace wb
