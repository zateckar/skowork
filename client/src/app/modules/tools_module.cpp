// client/core-tools (add-core-tools-and-mcp): the file, shell, web, image and skills.save tools, on the path API of
// client/policy-enforcement and in the tool sandbox.
#include "app/agent_service.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "app/skill_save_tool.h"
#include "platform/win.h"
#include "policy/enforcer.h"
#include "sandbox/sandbox.h"
#include "skills/catalog.h"
#include "storage/agent_skills.h"
#include "storage/app_store.h"
#include "tools/files.h"
#include "tools/image.h"
#include "tools/shell.h"
#include "tools/web.h"

namespace wb {
namespace {

// Seen File Content lives with the Threads in app.db (protect-unread-overwrites design D1).
class StoredSeenFiles final : public tools::SeenFiles {
public:
    explicit StoredSeenFiles(runtime::RunStore& s) : store_(s) {}
    std::optional<tools::FileState> get(const std::string& thread_id, const std::string& path) override {
        const auto row = store_.seen_file(thread_id, path);
        if (!row) return std::nullopt;
        return tools::FileState{row->size, row->modified, row->sha256};
    }
    void put(const std::string& thread_id, const std::string& path, const tools::FileState& s) override {
        if (Status st = store_.set_seen_file(thread_id, path, {s.size, s.modified, s.sha256}); !st)
            log::warn(kAppLog, "seen file record: " + st.error().message);
    }

private:
    runtime::RunStore& store_;
};

class ToolsModule final : public HostModule {
public:
    explicit ToolsModule(ModuleContext& host) : HostModule(host, module_names::tools, {module_names::policy, module_names::agent}) {}

    Status start() override {
        sandbox_ = svc_.sandbox.get();
        tools::SandboxExtractorOptions xo;
        xo.worker_exe = exe_dir() / L"skowork-worker.exe";
        xo.sandbox = sandbox_.get();
        xo.crash_dir = [this] { return crash_dir(host_); };
        xo.on_crash = [this](const std::filesystem::path& d, const std::string& p) { on_crash(host_, d, p); };
        extractor_ = publish(svc_.extractor, std::make_shared<DocumentExtractor>(tools::sandbox_extractor(xo)));
        seen_ = publish<tools::SeenFiles>(svc_.seen_files, std::make_shared<StoredSeenFiles>(svc_.agent.get()->runtime().store()));

        const auto policy = [this] { return host_.policy(); };
        const auto rules = [this] {
            const auto e = svc_.enforcer.get();
            return e ? e->path_rules_now() : policy::PathRules{};
        };
        const std::string workspace = narrow((host_.data().root() / "workspace").wstring());
        const std::string quarantine = narrow((host_.data().root() / "quarantine").wstring());

        tools::FileToolsEnv fe;
        fe.extract = extractor_->extract;
        fe.policy = policy;
        fe.rules = rules;
        fe.workspace = workspace;
        fe.seen = seen_;
        std::vector<runtime::ToolDef> defs = tools::file_tools(std::move(fe));

        tools::ShellToolEnv se;
        se.policy = policy;
        se.rules = rules;
        se.workspace = workspace;
        se.sandbox = sandbox_.get();
        se.quarantine_dir = quarantine;
        defs.push_back(tools::shell_tool(std::move(se)));

        tools::WebToolEnv we;
        we.policy = policy;
        we.quarantine_dir = quarantine;
        we.extract = extractor_->extract;
        // Web Fetch Question (add-web-fetch-question design D1): the small role, attributed to the calling Run.
        we.small_context_window = [this]() -> long long {
            const auto model = svc_.model.get();
            const auto info = model ? model->role_info(model::Role::small) : std::nullopt;
            return info ? info->context_window : 0;
        };
        we.ask_small = [this](const std::string& system, const std::string& user, runtime::ToolContext& ctx) {
            model::ChatRequest req;
            req.role = model::Role::small;
            req.messages = {{"system", system, {}, {}, {}}, {"user", user, {}, {}, {}}};
            req.run_id = ctx.run_id;
            req.thread_id = ctx.thread_id;
            req.feature = "web_fetch_question";
            if (ctx.control) req.cancel = ctx.control->http_token();
            return ask_model(host_, std::move(req));
        };
        defs.push_back(tools::web_fetch_tool(std::move(we)));

        // image.generate (add-image-generation): images through the gateway's image role, stored in the Thread.
        tools::ImageToolEnv ie;
        ie.generate = [model = svc_.model.get()](const model::ImageRequest& r, const model::RequestContext& c) { return model->generate_images(r, c); };
        defs.push_back(tools::image_generate_tool(std::move(ie)));

        // skills.save (client/skills Agent-Created Skills; add-agent-created-skills): the agent saves a private Skill
        // through the Skill editor's rules, and the record of the Skill is kept in app.db.
        defs.push_back(skill_save_tool([this] { return agent_skill_env(); }));
        add_tools(host_, std::move(defs), "tool registration");
        return {};
    }

    void on_release() override {
        seen_.reset();
        extractor_.reset();
        sandbox_.reset();
    }

private:
    skills::AgentSkillEnv agent_skill_env() {
        skills::AgentSkillEnv ase;
        ase.private_dir = host_.data().root() / "skills" / "private";
        ase.previous_dir = host_.data().root() / "skills" / "previous";
        ase.other_tier = [this](const std::string& name) -> std::optional<std::string> {
            if (const auto catalog = svc_.skill_catalog.get())
                for (const auto& u : catalog->usable())
                    if (u.skill.manifest.name == name && u.tier != skills::Tier::priv) return skills::to_string(u.tier);
            return std::nullopt;
        };
        ase.created_by_agent = [this](const std::string& name) {
            const auto store = svc_.store.get();
            return store && AgentSkillRecords(store->db()).find(name).has_value();
        };
        ase.record = [this](const std::string& name, const std::string& thread, bool created) {
            const auto store = svc_.store.get();
            if (!store) return;
            AgentSkillRecords records(store->db());
            const long long now = system_clock().unix_millis();
            if (created) (void)records.create(name, thread, now);
            else (void)records.touch(name, now);
        };
        ase.user_names = [] { return user_display_names(); };
        ase.reload = [this] {
            if (const auto catalog = svc_.skill_catalog.get()) catalog->reload();
            host_.bus.publish(events::SkillsChanged{});  // a Skill saved here
        };
        return ase;
    }

    std::shared_ptr<sandbox::Sandbox> sandbox_;
    std::shared_ptr<DocumentExtractor> extractor_;
    std::shared_ptr<tools::SeenFiles> seen_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_tools_module(ModuleContext& host) { return std::make_unique<ToolsModule>(host); }

}  // namespace wb
