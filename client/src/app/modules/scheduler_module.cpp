// client/scheduler (add-scheduled-and-remote-tasks design D9): Triggers over the agent runtime and the Inbox, file Trigger
// folders, logon and unlock, the calendar offsets, Remote tasks, and the Triggers Skills suggest (client/skills).
#include "app/agent_service.h"
#include "app/automations_rpc.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "app/periodic_pass.h"
#include "channel/control_channel.h"
#include "inbox/inbox_service.h"
#include "mail/graph_parse.h"
#include "platform/win.h"
#include "policy/enforcer.h"
#include "scheduler/file_watcher.h"
#include "scheduler/icu_zone.h"
#include "scheduler/mail_sources.h"
#include "scheduler/remote_tasks.h"
#include "scheduler/scheduler.h"
#include "scheduler/skill_triggers.h"
#include "scheduler/task_tools.h"
#include "skills/catalog.h"
#include "storage/app_store.h"
#include "tools/text.h"

#include <wtsapi32.h>

#include <thread>

namespace wb {
namespace {

class SchedulerModule final : public HostModule {
public:
    explicit SchedulerModule(ModuleContext& host)
        : HostModule(host, module_names::scheduler,
                     {module_names::storage, module_names::identity, module_names::agent, module_names::skills, module_names::inbox, module_names::runs}) {}

    Status start() override {
        store_ = svc_.store.get();
        agent_ = svc_.agent.get();
        inbox_ = svc_.inbox.get();
        channel_ = svc_.channel.get();
        extractor_ = svc_.extractor.get();
        sched_ = publish(svc_.scheduler, std::make_shared<scheduler::Scheduler>(env()));
        // The scheduler, the file watch and the calendar offsets run in the background, one pass at a time
        // (fix-feed-live-updates design D5): a slow pass does not hold the window, and the next starts only after it ended.
        periodic_ = std::make_unique<PeriodicPass>(
            [this](std::function<void()> fn) { host_.pool.post(std::move(fn)); },
            [this](bool calendar_due) {
                if (triggers_changed_.exchange(false)) files_->set(sched_->file_triggers());
                files_->poll();
                sched_->tick();
                if (calendar_due) offsets_->tick(system_clock().unix_millis());
            });
        files_ = std::make_unique<scheduler::FileWatcher>(
            system_clock(), [this](const std::string& id, const std::vector<scheduler::FileStat>& f) { sched_->file_scan(id, f); });
        offsets_ = std::make_unique<scheduler::CalendarOffsets>(
            *sched_, [this](long long from, long long to) { return calendar_items(from, to); },
            [this] {
                const auto mail = svc_.mail.get();
                const std::string a = mail ? mail->account() : std::string{};
                const auto at = a.rfind('@');
                return at == std::string::npos ? std::string{} : a.substr(at + 1);
            });
        sched_->start();
        add_tools(host_, scheduler::task_tools([this] { return sched_.get(); }), "tasks tool");
        start_skill_offers();
        start_remote_tasks();
        register_methods();
        subscribe();
        session_event("logon");
        offer_skill_triggers_later({});
        return {};
    }

    void ready() override {
        if (host_.policy()) MainThread::post([this] { policy_changed(); });
    }

    void tick(unsigned t) override { periodic_->offer(t % 15 == 5); }

    // The main loop has ended, so no new pass is offered; the one in flight finishes first.
    void on_stop() override {
        while (periodic_ && periodic_->busy()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }

    void on_release() override {
        offsets_.reset();
        files_.reset();
        {
            const std::lock_guard lock(remote_mx_);
            remote_.reset();
        }
        offers_.reset();
        periodic_.reset();
        sched_.reset();
        extractor_.reset();
        channel_.reset();
        inbox_.reset();
        agent_.reset();
        store_.reset();
    }

private:
    void subscribe() {
        on<events::PolicyChanged>([this](const events::PolicyChanged&) { MainThread::post([this] { policy_changed(); }); });
        on<events::SkillsChanged>([this](const events::SkillsChanged& e) { offer_skill_triggers_later(e.name); });
        on<events::MailEventSeen>([this](const events::MailEventSeen& seen) {
            const mail::MailEvent& e = seen.event;
            if (e.kind != "mail.received" || jbool(e.detail, "backfill", false)) return;
            const json item = e.detail;
            sched_->source_event("mail", e.id, scheduler::mail_trigger_detail(e.kind, e.id, jstr(item, "folder")),
                                 [item](const json& c) { return scheduler::mail_matches(c, item); });
        });
        on<events::MailChanged>([this](const events::MailChanged&) { update_mail_sources(); });
        on<events::MailAvailability>([this](const events::MailAvailability&) { update_mail_sources(); });
        on<events::MeetingEvent>([this](const events::MeetingEvent& e) {
            const json m = e.meeting;
            sched_->source_event("meeting", jstr(m, "meeting_id") + ":" + e.event,
                                 meeting::meeting_trigger_detail(e.event, jstr(m, "meeting_id"), jstr(m, "thread_id"), jstr(m, "event_id")),
                                 [m](const json& c) { return meeting::meeting_matches(c, m); });
        });
        on<events::MeetingAvailability>([this](const events::MeetingAvailability& e) {
            if (e.available) sched_->register_source("meeting", {meeting::validate_meeting_conditions});
            else sched_->unregister_source("meeting");
        });
        on<events::SessionUnlocked>([this](const events::SessionUnlocked&) { session_event("unlock"); });
    }

    void policy_changed() {
        if (sched_) sched_->policy_changed();
    }

    // The mail and calendar Trigger kinds exist while the mailbox is connected ("mail source unavailable").
    void update_mail_sources() {
        const auto mail = svc_.mail.get();
        if (mail && mail->connected()) {
            sched_->register_source("mail", {scheduler::validate_mail_conditions});
            sched_->register_source("calendar", {scheduler::validate_calendar_conditions});
        } else {
            sched_->unregister_source("mail");
            sched_->unregister_source("calendar");
        }
    }

    std::vector<scheduler::CalendarItem> calendar_items(long long from, long long to) {
        std::vector<scheduler::CalendarItem> out;
        const auto mail = svc_.mail.get();
        if (!mail) return out;
        for (const auto& e : mail->store().events_between(from, to))
            if (!e.withheld && !e.masked && !e.cancelled) out.push_back({e.id, e.start_at, e.end_at, mail::event_json(e, false)});
        return out;
    }

    std::function<std::optional<json>(const std::string&)> policy_find() {
        return [this](const std::string& key) -> std::optional<json> {
            const auto p = host_.policy();
            const json* v = p ? p->find(key) : nullptr;
            return v ? std::optional<json>(*v) : std::nullopt;
        };
    }

    scheduler::SchedulerEnv env() {
        scheduler::SchedulerEnv se;
        se.db = &store_->db();
        se.clock = &system_clock();
        se.owner = host_.user_principal();
        se.installation_id = channel_->installation_id();
        se.policy = policy_find();
        se.paused = [this] { return host_.gate.paused(); };
        se.runtime_slots = [this] {
            const auto p = host_.policy();
            const json* v = p ? p->find("llm.max_concurrent_runs") : nullptr;
            return v && v->is_number_integer() ? v->get<int>() : runtime::RuntimeConfig{}.max_concurrent_runs;
        };
        se.create_thread = [this](const std::string& title, const std::string& kind, const json& ref) { return host_.new_thread(title, kind, ref, /*unread=*/false); };
        se.thread_exists = [this](const std::string& id) { return agent_->runtime().thread_exists(id); };
        // Each Occurrence links its Thread to it and marks the Thread unread (Thread Mode).
        se.set_origin = [this](const std::string& id, const std::string& kind, const json& ref) {
            (void)inbox_->store().set_origin(id, kind, ref);
            (void)inbox_->store().set_unread(id, true);
            inbox_->thread_changed(id);
        };
        se.start_run = [this](const std::string& thread, const std::string& text, const runtime::StartOptions& o) {
            return agent_->runtime().start_run(thread, text, o);
        };
        se.find_run = [this](const runtime::Origin& o) -> std::optional<std::string> {
            const auto r = agent_->runtime().run_by_origin(o);
            return r ? std::optional<std::string>(r->id) : std::nullopt;
        };
        se.run_state = [this](const std::string& id) -> std::optional<scheduler::RunView> {
            const auto r = agent_->runtime().run(id);
            if (!r) return std::nullopt;
            scheduler::RunView v;
            v.state = r->state;
            v.reason = r->reason;
            if (r->state == runtime::RunState::failed && r->reason == "interrupted by shutdown") {
                const json rec = agent_->runtime().recovery_status(id);
                v.stopped = jbool(rec, "stopped");
                v.continuation = jstr(rec, "continuation");
                const json* unknown = jobj(rec, "unknown");
                v.unknown_effect = !v.stopped && v.continuation.empty() && unknown && unknown->is_array() && !unknown->empty();
            }
            return v;
        };
        se.cancel_run = [this](const std::string& id, const std::string& why) { return agent_->runtime().cancel(id, why); };
        se.notify = [this](const std::string& kind, const std::string& reason, const std::string& thread) { inbox_->notify_outcome(kind, thread, reason); };
        se.zone = [](const std::string& id) { return scheduler::icu_zone(id); };
        se.local_zone = [] { return scheduler::local_zone_id(); };
        se.folder_allowed = [this](const std::filesystem::path& folder) {
            const auto enforcer = svc_.enforcer.get();
            if (!enforcer) return false;
            std::error_code ec;
            const auto full = std::filesystem::weakly_canonical(folder, ec);
            const std::string path = policy::normalize_final_path(narrow((ec ? folder : full).wstring()));
            return policy::check_path(path, policy::Access::read, enforcer->path_rules_now()).allowed;
        };
        se.changed = [this] {
            triggers_changed_ = true;
            host_.notify(contract::events::automations_changed);
        };
        return se;
    }

    // client/skills Suggested Triggers: offered once per Skill version, created only on the user's "Create".
    void start_skill_offers() {
        scheduler::SkillTriggerEnv te;
        te.db = &store_->db();
        te.clock = &system_clock();
        te.ask = [this](const std::string& prompt, const std::vector<std::string>& choices) -> Result<std::string> {
            auto a = inbox_->raise("skill-triggers", prompt, choices, "");
            if (!a) return a.error();
            return a->id;
        };
        te.create = [this](const json& def) { return sched_->create(def, "user"); };
        offers_ = std::make_unique<scheduler::SkillTriggerOffers>(std::move(te));
        inbox_->register_capability("skill-triggers", [this](const runtime::ActionItem& item, const std::string& answer) {
            host_.pool.post([this, id = item.id, answer] {
                const auto r = offers_->on_answer(id, answer);
                if (r && !(*r)["failed"].empty()) log::warn(kAppLog, "suggested Triggers not created: " + (*r)["failed"].dump());
            });
        });
    }

    // Every usable Skill (or the one named) whose version suggests Triggers and was not offered yet gets the Question.
    // Draft test runs never offer.
    void offer_skill_triggers_later(const std::string& only) {
        host_.pool.post([this, only] {
            const auto catalog = svc_.skill_catalog.get();
            if (!catalog) return;
            for (const auto& u : catalog->usable()) {
                const auto& m = u.skill.manifest;
                if (!only.empty() && m.name != only) continue;
                if (m.triggers.is_array() && !m.triggers.empty()) (void)offers_->offer(m.name, m.version, m.triggers);
            }
        });
    }

    // Remote tasks: claims and client messages through the control channel, the acceptance Question through the Inbox,
    // execution as Occurrences of the scheduler. Pushes are handled off the channel thread.
    void start_remote_tasks() {
        remote_ = std::make_unique<scheduler::RemoteTasks>(remote_env());
        sched_->on_occurrence([this](const scheduler::OccurrenceInfo& o) {
            // Not under remote_mx_: accepting a Remote task can report its occurrence synchronously. remote_ is released
            // only after the pools have drained and the Runs have stopped.
            if (remote_) remote_->on_occurrence(o);
        });
        const auto later = [this](std::function<void(scheduler::RemoteTasks&)> fn) {
            host_.pool.post([this, fn = std::move(fn)] {
                const std::lock_guard lock(remote_mx_);
                if (remote_) fn(*remote_);
            });
        };
        inbox_->register_capability("remote-tasks", [later](const runtime::ActionItem& item, const std::string& answer) {
            later([id = item.id, answer](scheduler::RemoteTasks& r) { r.on_answer(id, answer); });
        });
        channel_->on_push(contract::push::remote_task, [later](const PushEnvelope& e) {
            later([e](scheduler::RemoteTasks& r) { r.on_remote_task(e.id, e.payload); });
        });
        channel_->on_push(contract::push::remote_task_claimed, [later](const PushEnvelope& e) {
            later([e](scheduler::RemoteTasks& r) { r.on_claimed_elsewhere(e.payload); });
        });
        channel_->on_push(contract::push::remote_task_cancelled, [later](const PushEnvelope& e) {
            later([e](scheduler::RemoteTasks& r) { r.on_cancelled(e.payload); });
        });
        channel_->on_reply([later](const std::string& kind, long long ref, const json& payload) {
            later([kind, ref, payload](scheduler::RemoteTasks& r) { r.on_reply(kind, ref, payload); });
        });
    }

    scheduler::RemoteTasksEnv remote_env() {
        scheduler::RemoteTasksEnv re;
        re.db = &store_->db();
        re.clock = &system_clock();
        re.scheduler = [this] { return sched_.get(); };
        re.send = [this](const std::string& type, long long ref, const json& payload) { return channel_->send(type, ref, payload); };
        re.policy = policy_find();
        re.create_thread = [this](const std::string& title, const json& ref) { return host_.new_thread(title, "remote", ref, /*unread=*/true); };
        re.attachment_text = [this](const std::string& name, const std::string& bytes) -> Result<std::string> {
            if (const std::string doc = tools::document_kind(name); !doc.empty()) {
                runtime::ToolContext ctx;
                ctx.call_id = "attachment";
                return extractor_->extract(doc, bytes, ctx);
            }
            auto decoded = tools::decode_text(bytes);
            if (!decoded) return make_error("unsupported_attachment", "not a text file or a supported document");
            return std::move(decoded->text);
        };
        re.add_attachment = [this](const std::string& thread, const std::string& name, const std::string& text, const runtime::Provenance& p) {
            const json prov = {{"source_kind", p.source_kind}, {"source_id", p.source_id}, {"at", p.at}, {"trusted", p.trusted}};
            return agent_->runtime().store().add_attachment(thread, "", "", name, text, prov);
        };
        re.raise = [this](const std::string& thread, const std::string& prompt, const std::vector<std::string>& choices) -> Result<std::string> {
            auto a = inbox_->raise("remote-tasks", prompt, choices, thread);
            if (!a) return a.error();
            return a->id;
        };
        re.withdraw = [this](const std::string& action, const std::string& why) { (void)agent_->runtime().withdraw_standalone(action, why); };
        re.run_result = [this](const std::string& run) {
            std::string answer;
            for (const auto& ev : agent_->runtime().events(run))
                if (ev.kind == "message" && jstr(ev.payload, "role") == "assistant" && !jstr(ev.payload, "content").empty())
                    answer = jstr(ev.payload, "content");
            return answer;
        };
        re.changed = [this] { host_.notify(contract::events::automations_changed); };
        return re;
    }

    // The Automations section's host methods (client/scheduler Automations Section). UI only.
    void register_methods() {
        AutomationsRpcEnv e;
        e.scheduler = [this] { return sched_.get(); };
        e.db = &store_->db();
        e.first_message_seq = [this](const std::string& run) -> std::optional<long long> {
            for (const auto& ev : agent_->runtime().events(run))
                if (ev.kind == "message") return ev.seq;
            return std::nullopt;
        };
        e.local_zone = [] { return scheduler::local_zone_id(); };
        register_automations_rpc(host_.rpc, std::move(e));
    }

    // Session Triggers: "logon" once per logon session (keyed by its logon time), "unlock" on every unlock.
    void session_event(const std::string& event) {
        std::string key = std::to_string(system_clock().unix_millis());
        if (event == "logon") {
            WTSINFOW* info = nullptr;
            DWORD bytes = 0;
            if (::WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfo,
                                              reinterpret_cast<LPWSTR*>(&info), &bytes) && info) {
                key = std::to_string(info->LogonTime.QuadPart);
                ::WTSFreeMemory(info);
            }
        }
        sched_->session_event(event, key);
    }

    std::shared_ptr<AppStore> store_;
    std::shared_ptr<AgentService> agent_;
    std::shared_ptr<inbox::InboxService> inbox_;
    std::shared_ptr<ControlChannel> channel_;
    std::shared_ptr<DocumentExtractor> extractor_;
    std::shared_ptr<scheduler::Scheduler> sched_;
    std::unique_ptr<PeriodicPass> periodic_;
    std::unique_ptr<scheduler::FileWatcher> files_;
    std::unique_ptr<scheduler::CalendarOffsets> offsets_;  // the calendar offset timers over the synced calendar
    std::atomic<bool> triggers_changed_{true};
    std::unique_ptr<scheduler::SkillTriggerOffers> offers_;
    std::mutex remote_mx_;
    std::unique_ptr<scheduler::RemoteTasks> remote_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_scheduler_module(ModuleContext& host) { return std::make_unique<SchedulerModule>(host); }

}  // namespace wb
