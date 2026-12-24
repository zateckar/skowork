// client/event-triage (improve-proactive-durable-work D1, D2): takes eligible mail and calendar changes in through the mail
// sync's page transaction, and Teams messages, and raises suggestion Threads (origin system) the user starts or dismisses.
#include "app/agent_service.h"
#include "app/mail_trust.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "app/triage_rpc.h"
#include "eval/decision_log.h"
#include "eval/quality.h"
#include "eval/registry.h"
#include "inbox/inbox_service.h"
#include "storage/app_store.h"
#include "triage/triage.h"

#include <algorithm>

namespace wb {
namespace {

class TriageModule final : public HostModule {
public:
    explicit TriageModule(ModuleContext& host)
        : HostModule(host, module_names::triage,
                     {module_names::storage, module_names::decision_log, module_names::agent, module_names::inbox, module_names::mail}) {}

    void register_rpc() override {
#ifdef SKOWORK_DEV_ENDPOINTS
        // improve-item-preparation 6.2: prepare a chosen item for review, as automatic preparation would.
        host_.rpc.add(methods::dev_triage_prepare, RpcExposure::ui_and_pipe, [this](const json& p) -> Result<json> {
            const auto triage = svc_.triage.get();
            if (!triage) return make_error("unavailable", "Triage is not running.");
            auto t = triage->prepare_for_review(jstr(p, "scope"), jstr(p, "item_id"));
            if (!t) return t.error();
            return json{{"thread_id", *t}};
        });
#endif
    }

    Status start() override {
        store_ = svc_.store.get();
        agent_ = svc_.agent.get();
        inbox_ = svc_.inbox.get();
        mail_ = svc_.mail.get();
        model_ = svc_.model.get();
        decisions_ = svc_.user_decisions.get();
        triage_ = publish_until_stop(svc_.triage, std::make_shared<triage::TriageService>(env()));
        // The mail sync has not started yet. These call the service itself, not its slot: a page synced while Skowork quits
        // is still taken in with its transaction.
        mail_->set_page_sink([t = triage_.get()](const std::vector<mail::PageChange>& c) { return t->take_in(c); });
        mail_->on_cycle([t = triage_.get()] { t->cycle_completed(); });
        on<events::MailChanged>([this](const events::MailChanged&) { triage_->sweep(); });  // disconnect, exclusions: withdrawn suggestions
        on<events::MailSent>([this](const events::MailSent& e) { closed(triage_->user_replied(e.conversation, e.sent_at)); });
        on<events::TeamsEventSeen>([this](const events::TeamsEventSeen& seen) { teams_event(seen.event); });
        register_triage_rpc(host_.rpc, svc_.triage.getter());
        host_.forget.on_forget("source", "event-triage", [this](const std::string& id) { return id == "triage" ? triage_->delete_data() : Status{}; });
        host_.forget.on_forget("thread", "event-triage", [this](const std::string& id) { return triage_->thread_deleted(id); });
        triage_->start();
        return {};
    }

    void on_stop() override {
        if (triage_) triage_->stop();
    }
    void on_release() override {
        triage_.reset();
        decisions_.reset();
        model_.reset();
        mail_.reset();
        inbox_.reset();
        agent_.reset();
        store_.reset();
    }

private:
    static void closed(int n) {
        if (n) log::info(kAppLog, "closed " + std::to_string(n) + " suggestion(s) the user replied to");
    }

    // add-teams-triage: messages addressed to the user can become suggestion Threads in the Inbox. The user's own message
    // closes the Teams work it answered (close-replied-work D5).
    void teams_event(const teams::TeamsEvent& e) {
        if (Status s = triage_->take_in_teams(e.kind, e.conversation_id, e.message_id); !s) log::warn("triage", "teams intake: " + s.error().message);
        if (e.kind == "teams.message" && e.mine) closed(triage_->user_replied_teams(e.conversation_id));
    }

    triage::TriageEnv env() {
        triage::TriageEnv te;
        te.decisions = decisions_.get();
        te.quality = [this](const std::string& counter) {
            if (const auto q = svc_.quality.get())
                q->add(eval::utc_day(system_clock().unix_millis()), "triage", counter, eval::Variant::defaults(eval::Step::triage).instruction_id());
        };
        te.db = &store_->db();
        te.clock = &system_clock();
        te.mail = &mail_->store();
        te.teams = [this](const std::string& conversation_id, const std::string& message_id) -> std::optional<triage::TriageChat> {
            const auto t = svc_.teams.get();
            if (!t || !t->enabled()) return std::nullopt;
            const auto m = t->message(conversation_id, message_id);
            const auto c = t->conversation(conversation_id);
            if (!m || !c) return std::nullopt;
            triage::TriageChat out;
            out.conversation = t->display_name(*c);
            out.sender = m->sender_name.empty() ? m->sender_email : m->sender_name;
            out.address = m->sender_email;
            out.text = m->text;
            out.at_ms = m->at_ms;
            out.addressed = c->type == "chat" || m->mentions_me;
            out.mine = m->mine;
            out.system = m->system;
            out.kind = c->type;                // improve-triage-judgement D1
            out.mentions = m->mentions_me;
            return out;
        };
        te.user_emails = [this] { return user_identity(host_).emails; };
        te.author = [this](const std::string& address) {
            const auto trust = svc_.mail_trust.get();
            return trust ? trust->author_phrase(address) : std::string{};
        };
        te.model = model_.get();
        te.background_paused = [this] { return host_.gate.paused(); };
        te.create_thread = [this](const std::string& title, const json& ref) { return host_.new_thread(title, "system", ref, /*unread=*/true); };
        // Every write of triage reaches the list at once (client/work-inbox Live List Entries).
        const auto announced = [this](const std::string& id, Status s) {
            if (s) inbox_->thread_changed(id);
            return s;
        };
        te.rename_thread = [this, announced](const std::string& id, const std::string& title) { return announced(id, inbox_->store().rename(id, title)); };
        te.mark_unread = [this, announced](const std::string& id) { return announced(id, inbox_->store().set_unread(id, true)); };
        te.delete_thread = [this](const std::string& id) {
            host_.pool.post([this, id] { (void)host_.forget.forget("thread", id); });
            return Status{};
        };
        te.set_origin_ref = [this, announced](const std::string& id, const json& ref) { return announced(id, inbox_->store().set_origin(id, "system", ref)); };
        te.start_run = [this](const std::string& id, const std::string& text, const runtime::StartOptions& o) { return agent_->runtime().start_run(id, text, o); };
        te.cancel_runs = [this](const std::string& id) {
            if (const auto run = agent_->runtime().store().active_run(id)) (void)agent_->runtime().cancel(run->id, "no action needed");
        };
        te.archive_thread = [this, announced](const std::string& id) { return announced(id, inbox_->store().set_archived(id, true)); };
        // improve-item-preparation D5, D6.
        te.set_archived = [this, announced](const std::string& id, bool on) { return announced(id, inbox_->store().set_archived(id, on)); };
        te.mark_read = [this, announced](const std::string& id) { return announced(id, inbox_->store().set_unread(id, false)); };
        te.user_touched = [this](const std::string& id) {
            auto& run_store = agent_->runtime().store();
            for (const auto& r : agent_->runtime().runs(id)) {
                // A Run the user started (a message, Start work) or a question the user answered.
                if (runtime::started_by_user(r)) return true;
                for (const auto& a : run_store.actions_of_run(r.id))
                    if (!a.open() && jstr(a.resolution, "kind") == "answer") return true;
            }
            return false;
        };
        te.last_answer = [this](const std::string& id) {
            auto& run_store = agent_->runtime().store();
            std::string best_at, answer;
            for (const auto& r : agent_->runtime().runs(id))
                for (const auto& a : run_store.actions_of_run(r.id))
                    if (a.kind == "question" && !a.open() && jstr(a.resolution, "kind") == "answer" && a.resolved_at > best_at) {
                        best_at = a.resolved_at;
                        answer = jstr(a.resolution, "answer");
                    }
            return answer;
        };
        te.teams_replied = [this](const std::string& conversation_id, const std::string& message_id) {
            const auto t = svc_.teams.get();
            return t && t->enabled() && t->user_replied(conversation_id, message_id);
        };
        te.changed = [this] { host_.notify(contract::events::triage_changed); };
        te.unattended_may_read = [this] {
            // As for Agenda preparation: an Unattended run that may not even read would only fail.
            const auto v = host_.policy_value("unattended.allowed_risk");
            return !v || (v->is_array() && std::find(v->begin(), v->end(), json("read")) != v->end());
        };
        te.local_day = [](long long ms) {
            const long long local = ms + static_cast<long long>(local_offset_at(ms)) * 60'000;
            return iso8601_utc(sys_clock::time_point(std::chrono::milliseconds(local))).substr(0, 10);
        };
        return te;
    }

    std::shared_ptr<AppStore> store_;
    std::shared_ptr<AgentService> agent_;
    std::shared_ptr<inbox::InboxService> inbox_;
    std::shared_ptr<mail::MailService> mail_;
    std::shared_ptr<model::ModelClient> model_;
    std::shared_ptr<eval::DecisionLog> decisions_;
    std::shared_ptr<triage::TriageService> triage_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_triage_module(ModuleContext& host) { return std::make_unique<TriageModule>(host); }

}  // namespace wb
