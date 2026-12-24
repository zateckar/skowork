// client/agenda (add-agenda): its own intake from mail, calendar, meetings, Chats and Teams, the detection queue,
// reminders, read-only preparation, and sending a prepared draft.
#include "app/agenda_intake.h"
#include "app/agenda_reply.h"
#include "app/agenda_rpc.h"
#include "app/agent_service.h"
#include "app/mail_trust.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "base/source_ref.h"
#include "base/strings.h"
#include "eval/decision_log.h"
#include "inbox/inbox_service.h"
#include "messaging/messaging.h"
#include "policy/enforcer.h"
#include "storage/app_store.h"

#include <algorithm>

namespace wb {
namespace {

class AgendaModule final : public HostModule {
public:
    explicit AgendaModule(ModuleContext& host)
        : HostModule(host, module_names::agenda, {module_names::storage, module_names::decision_log, module_names::model, module_names::agent, module_names::inbox}) {}

    void register_rpc() override {
        RpcRegistry& rpc = host_.rpc;
        rpc.add(methods::agenda_draft, RpcExposure::ui, [this](const json& p) { return draft(jstr(p, "id")); });
        rpc.add(methods::agenda_send_draft, RpcExposure::ui, [this](const json& p) { return send_draft(p); });
        rpc.add(methods::agenda_open_draft_in_outlook, RpcExposure::ui, [this](const json& p) { return open_draft_in_outlook(p); });
    }

    Status start() override {
        store_ = svc_.store.get();
        model_ = svc_.model.get();
        decisions_ = svc_.user_decisions.get();
        agenda_ = publish_until_stop(svc_.agenda, std::make_shared<agenda::Service>(store_->db(), env()));
        subscribe();
        // Forgetting a Source removes what the Agenda took from it (client/agenda Agenda Data Deletion).
        host_.forget.on_forget("source", "agenda", [this](const std::string& id) { return id == "agenda" ? agenda_->delete_all() : Status{}; });
        register_agenda_rpc(host_.rpc, svc_.agenda.getter());
        return {};
    }

    void tick(unsigned t) override {
        // Detection at most every 60 seconds, reminders and automatic preparation.
        if (t % 5 != 2 || ticking_.exchange(true)) return;
        host_.pool.post([this] {
            if (const auto a = svc_.agenda.get(); a && !host_.gate.paused()) a->tick();
            ticking_ = false;
        });
    }

    void on_release() override {
        agenda_.reset();
        decisions_.reset();
        model_.reset();
        store_.reset();
    }

    void add_status(json& j) const override {
        const auto a = svc_.agenda.get();
        j["agenda"] = a ? json{{"available", a->available()}, {"enabled", a->active()}} : json{{"available", false}, {"enabled", false}};
    }

private:
    agenda::Env env() {
        agenda::Env ae;
        ae.decisions = decisions_.get();
        ae.policy = [this](const std::string& key) { return host_.policy_value(key); };
        ae.model = model_.get();
        ae.now = [] { return system_clock().unix_millis(); };
        ae.tz_offset_min = [](long long ms) { return local_offset_at(ms); };
        ae.identity = [this] { return user_identity(host_); };
        ae.start_preparation = [this](const agenda::Item& item, const std::string& thread_id, const std::string& message,
                                      const std::string& preamble, bool unattended) -> Result<agenda::Preparation> {
            const auto agent = svc_.agent.get();
            if (!agent) return make_error("unavailable", "The agent is not running.");
            std::string thread = thread_id;
            if (thread.empty()) {
                auto t = host_.new_thread(item.title, "agenda", json{{"agenda_item", item.id}, {"title", item.title}, {"link", "#/agenda"}}, /*unread=*/false);
                if (!t) return t.error();
                thread = *t;
            }
            runtime::StartOptions o;
            o.unattended = unattended;
            // The item's text comes from mail, meetings and Chats: untrusted content with the Agenda item as its source.
            o.untrusted = runtime::Provenance{"agenda", item.id, iso8601_utc_now(), false};
            o.preamble = preamble;
            auto run = agent->runtime().start_run(thread, message, o);
            if (!run) return run.error();
            return agenda::Preparation{thread, *run};
        };
        ae.notify = [this](const std::string& title, const std::string& body, const std::string& route) { host_.toast(title, body, route); };
        ae.hold_reminders = [this] { return host_.gate.inputs().presentation; };
        ae.user_replied = [this](const std::string& conversation, long long after_ms) {
            const auto mail = svc_.mail.get();
            return mail && mail->store().user_replied(conversation, after_ms);
        };
        ae.teams_replied = [this](const std::string& conversation_id, const std::string& message_id) {
            const auto t = svc_.teams.get();
            return t && t->user_replied(conversation_id, message_id);
        };
        ae.source_author = [this](const agenda::ItemSource& s) { return source_author(s); };
        ae.close_preparation = [this](const std::string& thread_id, const std::string& run_id) {
            const auto agent = svc_.agent.get();
            const auto inbox = svc_.inbox.get();
            if (!agent || !inbox) return;
            if (const auto run = agent->runtime().store().active_run(thread_id); run && (run_id.empty() || run->id == run_id))
                (void)agent->runtime().cancel(run->id, "the user replied");
            if (inbox->store().set_archived(thread_id, true)) inbox->thread_changed(thread_id);
        };
        ae.changed = [this] { host_.notify(contract::events::agenda_changed); };
        return ae;
    }

    // Who wrote a source, as one phrase; empty when that is not known.
    std::string source_author(const agenda::ItemSource& s) const {
        const auto trust = svc_.mail_trust.get();
        if (!trust) return {};
        const auto mail = svc_.mail.get();
        if (s.kind == "mail" && mail) {
            if (const auto m = mail->store().message(s.source_id)) return trust->author_phrase(m->from.address);
        } else if (s.kind == "calendar" && mail) {
            if (const auto e = mail->store().event(s.source_id)) return trust->author_phrase(e->organizer.address);
        } else if (s.kind == "teams") {
            const auto t = svc_.teams.get();
            const auto id = split_teams_item_id(s.source_id);
            if (t && id)
                if (const auto m = t->message(id->conversation, id->part)) return m->mine ? "the user" : trust->author_phrase(m->sender_email);
        }
        return {};
    }

    void subscribe() {
        on<events::MailEventSeen>([this](const events::MailEventSeen& e) { mail_event(e.event); });
        // The user sent mail in a conversation (close-replied-work D2, D3): the Agenda closes the work it answered.
        on<events::MailSent>([this](const events::MailSent& e) { closed(agenda_->user_replied(e.conversation, e.sent_at)); });
        on<events::TeamsEventSeen>([this](const events::TeamsEventSeen& e) { teams_event(e.event); });
        // A message pushed to the user (client/user-messaging). Direct Chats address the user; in a team Chat the user
        // must be named.
        on<events::ChatMessageReceived>([this](const events::ChatMessageReceived& e) {
            const auto m = svc_.messaging.get();
            const json* msg = jobj(e.payload, "message");
            if (!m || !msg) return;
            const json chat = m->chat(jstr(e.payload, "chat", jstr(*msg, "chat")));
            if (auto s = agenda_chat_item(e.payload, chat, m->me(), system_clock().unix_millis())) agenda_->offer(*s);
        });
        on<events::MeetingTranscribed>([this](const events::MeetingTranscribed& e) {
            if (auto s = agenda_meeting_item(e.meeting, e.turns)) agenda_->offer(*s);
        });
        on<events::MeetingRemoved>([this](const events::MeetingRemoved& e) { agenda_->withdraw("meeting", e.id); });
    }

    static void closed(int n) {
        if (n) log::info(kAppLog, "closed " + std::to_string(n) + " Agenda item(s) the user replied to");
    }

    // Mail and calendar intake (client/agenda Agenda Item Sources): received mail and created or changed events, read from
    // the local copy; deletions and cancellations withdraw what they supported. The initial sync's backfill is skipped.
    void mail_event(const mail::MailEvent& e) {
        const auto mail = svc_.mail.get();
        if (!mail) return;
        if (e.kind == "mail.deleted") return agenda_->withdraw("mail", e.id);
        if (e.kind == "event.cancelled") return agenda_->withdraw("calendar", e.id);
        if (jbool(e.detail, "backfill", false)) return;
        std::optional<agenda::SourceItem> s;
        if (e.kind == "mail.received") s = mail_item(mail->store(), e.id);
        else if (e.kind == "event.created" || e.kind == "event.updated") s = calendar_item(mail->store(), e.id);
        if (s) agenda_->offer(*s);
    }

    std::optional<agenda::SourceItem> mail_item(mail::MailStore& store, const std::string& id) const {
        const auto m = store.message(id);
        if (!m || m->withheld) return std::nullopt;
        const agenda::Identity me = user_identity(host_);
        const auto mine = [&me](const std::string& address) {
            return std::find(me.emails.begin(), me.emails.end(), to_lower(address)) != me.emails.end();
        };
        agenda::SourceItem s;
        s.kind = "mail";
        s.id = m->id;
        s.conversation = m->conversation_id;
        s.title = m->subject;
        s.text = m->body.empty() ? m->preview : m->body;
        s.author = m->from.name.empty() ? m->from.address : m->from.name;
        s.author_is_user = mine(m->from.address);
        // Addressed directly means To; Cc alone needs the user's name in the text (design D2).
        for (const auto& p : m->to) {
            ++s.recipients;
            if (mine(p.address)) s.user_addressed = true;
        }
        s.recipients += static_cast<int>(m->cc.size());
        s.at_ms = m->received_at;
        s.link = m->web_link;
        return s;
    }

    static std::optional<agenda::SourceItem> calendar_item(mail::MailStore& store, const std::string& id) {
        const auto ev = store.event(id);
        if (!ev || ev->withheld || ev->masked || ev->cancelled) return std::nullopt;
        agenda::SourceItem s;
        s.kind = "calendar";
        s.id = ev->id;
        s.conversation = ev->ical_uid;
        s.title = ev->subject;
        s.text = "Event: " + ev->subject + "\nStarts: " + iso8601_utc(sys_clock::time_point(std::chrono::milliseconds(ev->start_at))) +
                 (ev->location.empty() ? std::string{} : "\nLocation: " + ev->location) + "\n\n" + ev->body;
        s.author = ev->organizer.name.empty() ? ev->organizer.address : ev->organizer.name;
        s.author_is_user = ev->is_organizer;
        s.recipients = ev->attendees.is_array() ? static_cast<int>(ev->attendees.size()) : 0;
        s.user_addressed = true;  // the event is in the user's calendar
        s.at_ms = system_clock().unix_millis();
        s.link = ev->web_link;
        return s;
    }

    // Teams intake: new messages with the preceding messages as context (client/agenda Agenda Item Sources). The user's own
    // message closes the Teams work it answered (close-replied-work D5).
    void teams_event(const teams::TeamsEvent& e) {
        const auto t = svc_.teams.get();
        if (!t) return;
        if (e.kind == "teams.message" && e.mine) closed(agenda_->user_replied_teams(e.conversation_id));
        if (e.kind == "teams.deleted") return agenda_->withdraw("teams", teams_item_id(e.conversation_id, e.message_id));
        if (e.kind != "teams.message") return;
        const auto m = t->message(e.conversation_id, e.message_id);
        const auto c = t->conversation(e.conversation_id);
        if (!m || !c) return;
        const auto before = t->messages(e.conversation_id, m->at_ms - 3LL * 86'400'000, m->at_ms + 1, 6);
        agenda_->offer(agenda_teams_item(*m, *c, t->display_name(*c), before, e.addressed));
    }

    // ---- Sending A Prepared Draft (client/agenda) ----

    Result<json> draft(const std::string& id) {
        const auto a = svc_.agenda.get();
        const auto agent = svc_.agent.get();
        if (!a || !agent) return make_error("unavailable", "The Agenda is not available.");
        json item;
        for (const auto& it : a->list().value("items", json::array()))
            if (jstr(it, "id") == id) item = it;
        if (item.is_null()) return make_error("not_found", "That Agenda item is not open.");
        const std::string thread = jstr(item, "prep_thread_id");
        std::string text;
        if (!thread.empty())
            for (const auto& m : agent->runtime().store().conversation(thread))
                if (m.role == "assistant")
                    if (auto d = agenda::extract_draft(m.content); !d.empty()) text = d;
        const auto mail = svc_.mail.get();
        json out = agenda_reply_prefill(
            item, text,
            [&mail](const std::string& sid) -> std::optional<mail::StoredMessage> {
                if (!mail) return std::nullopt;
                return mail->store().message(sid);
            },
            [this](const std::string& sid) -> std::optional<TeamsReplySource> {
                const auto t = svc_.teams.get();
                const auto ref = split_teams_item_id(sid);
                if (!t || !ref) return std::nullopt;
                const auto m = t->message(ref->conversation, ref->part);
                if (!m) return std::nullopt;
                const auto c = t->conversation(m->conversation_id);
                return TeamsReplySource{*m, c ? t->display_name(*c) : std::string("Teams")};
            },
            mail ? mail->account() : std::string{});
        // Offered only where policy allows the call (tools.rules); the call itself is checked again on press.
        const auto permitted = [this](const std::string& tool) {
            const auto enforcer = svc_.enforcer.get();
            const auto def = mail_tool(tool);
            return enforcer && def && enforcer->tool_permitted(tool, runtime::effective_risk(*def, json::object()));  // rules, risk classes, defaults
        };
        out["outlook"] = mail && mail->connection() && mail->connection()->local() && permitted("mail.draft");
        out["can_send"] = mail && mail->available() && permitted("mail.send");
        // Evidence In Prepared Drafts: what the preparation's evidence does not carry, above Send.
        if (const auto trust = svc_.mail_trust.get(); trust && !thread.empty() && !jstr(out, "body").empty())
            out["mail_check"] = trust->check_json(thread, out, false);
        return out;
    }

    // The user's Send, with the whole message on screen, is the approval mail.send requires; no Run is involved.
    Result<json> send_draft(const json& p) {
        const auto send = mail_tool("mail.send");
        if (!send) return make_error("unavailable", "Mail is not available.");
        const json args = message_args(p);
        if (!args["to"].is_array() || args["to"].empty()) return make_error("bad_request", "The reply has no recipient.");
        if (trim(jstr(p, "body")).empty()) return make_error("bad_request", "The reply is empty.");
        runtime::ToolContext ctx;
        ctx.call_id = "agenda-send-" + std::to_string(system_clock().unix_millis());
        if (Status s = policy_check(*send, args, ctx.call_id); !s) return s.error();
        const auto r = send->run(ctx, args);
        // Skowork wrote it and the user approved it: not the user's own words (client/knowledge-graph Knowledge Origin).
        if (const auto agent = svc_.agent.get(); agent && (r.ok || r.outcome_unknown))
            (void)agent->runtime().store().record_sent_mail(ctx.call_id, args, false);
        // Started but not confirmed: the form closes, so a second press cannot send it twice.
        if (r.outcome_unknown)
            return json{{"sent", false},
                        {"unknown", true},
                        {"message", "The mail may have been sent. Check Sent Items in Outlook before sending it again."}};
        if (!r.ok) return make_error("send_failed", r.content);
        return json{{"sent", true}};
    }

    Result<json> open_draft_in_outlook(const json& p) {
        const auto mail = svc_.mail.get();
        const auto draft = mail_tool("mail.draft");
        if (!draft || !mail) return make_error("unavailable", "Mail is not available.");
        const json args = message_args(p);
        runtime::ToolContext ctx;
        ctx.call_id = "agenda-draft-" + std::to_string(system_clock().unix_millis());
        if (Status s = policy_check(*draft, args, ctx.call_id); !s) return s.error();
        const auto r = draft->run(ctx, args);
        if (!r.ok) return make_error("draft_failed", r.content);
        if (const auto agent = svc_.agent.get()) (void)agent->runtime().store().record_sent_mail(ctx.call_id, args, true);
        const auto j = parse_json(r.content);
        const std::string id = j ? jstr(*j, "draft_id") : std::string{};
        if (Status s = mail->open_in_outlook(id); !s) return s.error();
        return json{{"draft_id", id}};
    }

    static json message_args(const json& p) {
        json args = {{"to", p.value("to", json::array())}, {"cc", p.value("cc", json::array())}, {"subject", jstr(p, "subject")},
                     {"body", jstr(p, "body")}};
        if (!jstr(p, "reply_to").empty()) args["reply_to"] = jstr(p, "reply_to");
        return args;
    }

    std::optional<runtime::ToolDef> mail_tool(const std::string& id) const {
        const auto mail = svc_.mail.get();
        if (!mail) return std::nullopt;
        for (auto& t : mail->tools())
            if (t.id == id) return std::move(t);
        return std::nullopt;
    }

    // Policy decides these calls like any other (client/policy-enforcement): a deny stops them; the user's press, with
    // the whole message on screen, is the approval a require_approval decision asks for, and is recorded as such. A
    // rewrite is refused: the message sent must be exactly the one on screen.
    Status policy_check(const runtime::ToolDef& def, const json& args, const std::string& call_id) {
        const auto enforcer = svc_.enforcer.get();
        if (!enforcer) return make_error("unavailable", "the policy handler is not running");
        runtime::ToolCallInfo call;
        call.run.run_id = "user:agenda";
        call.call_id = call_id;
        call.tool = def.id;
        call.args = args;
        call.risk = runtime::effective_risk(def, args);
        call.risk_declared = runtime::risk_is_declared(def);
        if (def.resources_of) call.resources = def.resources_of(args);
        const runtime::ToolDecision d = enforcer->before_tool_call(call);
        if (d.kind == runtime::ToolDecision::Kind::deny) return make_error("denied", "Policy does not allow this: " + d.reason);
        if (d.kind == runtime::ToolDecision::Kind::rewrite) return make_error("denied", "Policy would change this message; it was not sent.");
        if (d.kind == runtime::ToolDecision::Kind::require_approval) enforcer->record_resolution(call.run.run_id, call_id, def.id, "approve");
        return {};
    }

    std::shared_ptr<AppStore> store_;
    std::shared_ptr<model::ModelClient> model_;
    std::shared_ptr<eval::DecisionLog> decisions_;
    std::shared_ptr<agenda::Service> agenda_;
    std::atomic<bool> ticking_{false};
};

}  // namespace

std::unique_ptr<CapabilityModule> make_agenda_module(ModuleContext& host) { return std::make_unique<AgendaModule>(host); }

}  // namespace wb
