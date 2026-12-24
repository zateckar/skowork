// The agent runtime (client/agent-runtime; add-agent-runtime design D11). It is created before the capabilities that add
// tools to it; the runs module starts it once they have.
#include "app/agent_service.h"
#include "agenda/service.h"
#include "app/agenda_intake.h"
#include "app/mail_trust.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "app/skill_authoring.h"
#include "browser/service.h"
#include "channel/control_channel.h"
#include "computer/service.h"
#include "identity/token_manager.h"
#include "inbox/inbox_store.h"
#include "knowledge/knowledge_service.h"
#include "mail/mail_service.h"
#include "policy/enforcer.h"
#include "report/daily_report.h"
#include "runtime/run_context.h"
#include "scheduler/scheduler.h"
#include "skills/catalog.h"
#include "skills/sync.h"
#include "storage/app_store.h"
#include "telemetry/collector.h"
#include "telemetry/service.h"
#include "triage/triage.h"

#include <limits>

namespace wb {
namespace {

// A Run's browser tabs close when it ends (client/browser-use Browser Lifecycle); its desktop control and element
// references go (client/computer-use).
struct DesktopRunEnd final : runtime::Hook {
    explicit DesktopRunEnd(const HostServices& s) : svc(s) {}
    const HostServices& svc;
    void run_end(const runtime::RunInfo& run, runtime::RunState, const std::string&) override {
        if (const auto b = svc.browser.get()) b->run_ended(run.run_id);
        if (const auto c = svc.computer.get()) c->run_ended(run.run_id);
    }
};

// Agenda preparation is read-only (client/agenda Preparation Has No Effects): its Runs and their Child Runs may call
// read-risk tools only, whatever the policy allows. The Daily report's Runs are read-only the same way (client/daily-report
// Daily Report Has No Effects), by Thread.
struct ReadOnlyRuns final : runtime::Hook {
    explicit ReadOnlyRuns(const HostServices& s) : svc(s) {}
    const HostServices& svc;
    runtime::ToolDecision before_tool_call(const runtime::ToolCallInfo& call) override {
        if (call.risk != runtime::Risk::read)
            if (const auto r = svc.report.get(); r && r->is_report_thread(call.run.thread_id))
                return runtime::ToolDecision::deny("The Daily report only reads; it does not send, write or change anything.");
        const auto a = svc.agenda.get();
        if (!a) return runtime::ToolDecision::allow();
        return agenda_preparation_decision(call, [&a](const std::string& run) { return a->is_preparation_run(run); });
    }
};

class AgentModule final : public HostModule {
public:
    explicit AgentModule(ModuleContext& host)
        : HostModule(host, module_names::agent, {module_names::storage, module_names::policy, module_names::model, module_names::skills}) {}

    Status start() override {
        store_ = svc_.store.get();
        model_ = svc_.model.get();
        trust_ = std::make_shared<MailTrust>(trust_env());
        auto created = AgentService::create(store_->db(), *model_, config(), svc_.enforcer.get(),
                                            {std::make_shared<DesktopRunEnd>(svc_),
                                             std::make_shared<telemetry::RunCollector>([this] { return svc_.telemetry.get().get(); }),
                                             std::make_shared<ReadOnlyRuns>(svc_),
                                             // After the policy and the read-only rules: it can only add an Approval
                                             // (add-knowledge-trust design D9, D11).
                                             std::make_shared<MailTrustHook>(*trust_)});
        if (!created) return make_error(created.error().code, "agent runtime: " + created.error().message);
        publish(svc_.mail_trust, trust_);
        agent_ = publish<AgentService>(svc_.agent, std::move(*created));
        agent_->set_resolution_listener([this](const runtime::ActionItem& a, const std::string& decision) {
            if (const auto e = svc_.enforcer.get()) e->record_resolution(a.run_id, a.call_id, jstr(a.payload, "tool"), decision);
        });
        agent_->set_event_sink([this](const json& e) {
            host_.bus.publish(events::RunEventEmitted{e});
            if (jstr(e, "kind") != "run.state") return;
            const std::string st = jstr(e.value("data", json::object()), "state");
            if (st == "succeeded" || st == "failed" || st == "cancelled") host_.bus.publish(events::ThreadFinished{jstr(e, "thread_id")});
        });
        agent_->register_rpc(host_.rpc, kUiAndDevPipe);
        return {};
    }

    void on_release() override {
        agent_.reset();
        trust_.reset();  // after the agent: its hook holds a reference to it
        model_.reset();
        store_.reset();
    }

    void add_status(json& j) const override {
        const auto agent = svc_.agent.get();
        j["agent"] = {{"available", agent != nullptr}, {"executing_runs", agent ? agent->executing_runs() : 0},
                      {"start_blocked", start_blocked().value_or("")}, {"offline", offline()}};
    }

private:
    // Why no Run may start now.
    std::optional<std::string> start_blocked() const {
        const auto tokens = svc_.tokens.get();
        const auto channel = svc_.channel.get();
        if (!tokens || tokens->state() != AuthState::signed_in) return "not signed in";
        if (!channel || channel->services().gateway.empty()) return "not registered with the control plane";
        if (channel->locked()) return "locked";
        if (channel->version_blocked()) return "this version is below the required minimum; update Skowork";
        if (!channel->connected()) return "disconnected from the control plane";
        return std::nullopt;
    }
    // Signed in and registered, only the connection is missing (client/control-channel Offline Operation).
    bool offline() const {
        const auto tokens = svc_.tokens.get();
        const auto channel = svc_.channel.get();
        return tokens && tokens->state() == AuthState::signed_in && channel && !channel->services().gateway.empty() &&
               !channel->locked() && !channel->version_blocked() && !channel->connected();
    }

    // What the client knows about the trust of mail; it reads the services when asked, so it can exist before them. The
    // pointers stay valid for the call: their owners destroy the services only after the threads that use them have ended.
    MailTrustEnv trust_env() {
        MailTrustEnv e;
        e.runs = [this]() -> runtime::RunStore* {
            const auto agent = svc_.agent.get();
            return agent ? &agent->runtime().store() : nullptr;
        };
        e.mail = [this]() -> mail::MailStore* {
            const auto mail = svc_.mail.get();
            return mail && mail->available() ? &mail->store() : nullptr;
        };
        e.account = [this] {
            const auto me = user_identity(host_).emails;
            return me.empty() ? std::string{} : me.front();
        };
        e.addresses = [this] { return user_identity(host_).emails; };
        e.internal_domains = [this] {
            std::vector<std::string> out;
            if (const auto v = host_.policy_value("knowledge.internal_domains"); v && v->is_array())
                for (const auto& x : *v)
                    if (x.is_string()) out.push_back(x.get<std::string>());
            return out;
        };
        e.origins_current = [this] {
            const auto k = svc_.knowledge.get();
            return !k || k->origins_current();  // without knowledge nothing old can support a mail
        };
        e.routine_replies = [this] {
            const auto t = svc_.triage.get();
            return t && t->routine_replies();
        };
        e.model = [this]() -> model::IChatModel* { return svc_.model.get().get(); };
        e.now = [] { return system_clock().unix_millis(); };
        e.tz_offset_min = [](long long ms) { return local_offset_at(ms); };
        return e;
    }

    runtime::RuntimeConfig config() {
        runtime::RuntimeConfig rc;
        inbox::InboxStore settings(store_->db(), system_clock());
        rc.generated_surfaces = settings.setting("ui.generated_surfaces").value_or("false") == "true";
#ifdef SKOWORK_DEV_ENDPOINTS
        rc.generated_surfaces = rc.generated_surfaces || host_.launch.generated_surfaces;
#endif
        rc.policy_integer = [this](const std::string& key) -> std::optional<int> {
            const auto current = host_.policy();
            const json* value = current ? current->find(key) : nullptr;
            if (!value || !value->is_number_integer()) return std::nullopt;
            const auto number = value->get<long long>();
            if (number < 1 || number > std::numeric_limits<int>::max()) return std::nullopt;
            return static_cast<int>(number);
        };
        rc.start_gate = [this] { return start_blocked(); };
        rc.offline = [this] { return offline(); };  // add-offline-operation D1
        // Resumed and queued Unattended runs wait for a scheduler slot (client/scheduler design D9).
        rc.unattended_slots = [this] {
            const auto s = svc_.scheduler.get();
            return s ? s->slots() : 2;
        };
        rc.run_context = [this] { return runtime::format_run_context(runtime::collect_run_context(host_.user_principal())); };
        rc.run_time_line = [] { return runtime::format_run_time(runtime::collect_run_context({})); };
        // A Skill test Thread sees its draft in place of the Skill of that name (design D10).
        rc.skills = [this](const std::string& thread) {
            std::vector<runtime::SkillInfo> out;
            if (const auto catalog = svc_.skill_catalog.get())
                for (const auto& u : catalog->usable()) out.push_back({u.skill.manifest.name, u.skill.manifest.description});
            const auto authoring = svc_.skill_authoring.get();
            if (const auto d = authoring ? authoring->test_draft(thread) : std::nullopt) {
                std::erase_if(out, [&](const runtime::SkillInfo& s) { return s.name == d->manifest.name; });
                out.push_back({d->manifest.name, d->manifest.description});
            }
            return out;
        };
        rc.resolve_skill = [this](const std::string& thread, const std::string& name) -> Result<runtime::SkillRun> {
            if (const auto authoring = svc_.skill_authoring.get())
                if (auto d = authoring->test_skill(thread, name)) return *d;
            const auto catalog = svc_.skill_catalog.get();
            const auto u = catalog ? catalog->find(name) : std::nullopt;
            if (!u) return make_error("not_found", "no usable Skill is named " + name);
            return runtime::SkillRun{u->skill.manifest, u->skill.body, skills::to_string(u->tier), u->folder};
        };
        rc.skill_finished = [this](const std::string& thread, const std::string& name, bool ok) {
            if (const auto authoring = svc_.skill_authoring.get(); authoring && authoring->is_test_thread(thread)) return;
            if (const auto sync = svc_.skill_sync.get()) sync->record_run(name, ok);
            host_.bus.publish(events::SkillsChanged{name});  // a Skill's first use
        };
        return rc;
    }

    std::shared_ptr<AppStore> store_;
    std::shared_ptr<model::ModelClient> model_;
    std::shared_ptr<MailTrust> trust_;
    std::shared_ptr<AgentService> agent_;
};

// Runs start here, after every tool and the Inbox are in place, and stop first at quit.
class RunsModule final : public HostModule {
public:
    explicit RunsModule(ModuleContext& host) : HostModule(host, module_names::runs, {module_names::agent, module_names::inbox}) {}

    Status start() override {
        agent_ = svc_.agent.get();
        on<events::ConnectionChanged>([this](const events::ConnectionChanged& e) {
            // Requests written while offline start now (add-offline-operation D2); waiting Occurrences retry on their own.
            if (e.up) host_.pool.post([this] {
                const int n = agent_->runtime().resume_waiting();
                if (n > 0) log::info(kAppLog, std::to_string(n) + " waiting request(s) started after reconnecting");
            });
        });
        on<events::AccessRevoked>([this](const events::AccessRevoked&) { agent_->runtime().revoke(); });
        // Leaving the locked state (re-registration succeeded) lets Runs start again (design D11).
        on<events::AccessRestored>([this](const events::AccessRestored&) { agent_->runtime().restore_access(); });
        on<events::PolicyChanged>([this](const events::PolicyChanged&) { MainThread::post([this] { policy_changed(); }); });
        if (Status s = agent_->start(); !s) log::error(kAppLog, "agent runtime start: " + s.error().message);
        return {};
    }

    void ready() override {
        if (host_.policy()) MainThread::post([this] { policy_changed(); });
    }

    void tick(unsigned t) override {
        // Child Run waits: subagent Approvals expire and subagents end at their time limit (client/agent-runtime).
        if (t % 30 == 25) host_.pool.post([this] { agent_->runtime().expire_child_waits(); });
    }

    // A Run that was running is recovered as failed at the next start (client/agent-runtime).
    void begin_stop() override { agent_->shutdown(); }

    void on_release() override { agent_.reset(); }

private:
    void policy_changed() {
        if (agent_) agent_->runtime().policy_changed();
    }

    std::shared_ptr<AgentService> agent_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_agent_module(ModuleContext& host) { return std::make_unique<AgentModule>(host); }
std::unique_ptr<CapabilityModule> make_runs_module(ModuleContext& host) { return std::make_unique<RunsModule>(host); }

}  // namespace wb
