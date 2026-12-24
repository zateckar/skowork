// client/knowledge-graph: the knowledge service on kg.db with its Sources (files, mail, calendar, Teams, Chats, Threads,
// meetings), its tools, and its part of the forget cascade.
#include "app/agent_service.h"
#include "app/knowledge_rpc.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "apps/apps.h"
#include "base/strings.h"
#include "channel/control_channel.h"
#include "channel/control_plane.h"
#include "eval/decision_log.h"
#include "eval/quality.h"
#include "eval/registry.h"
#include "host/workers.h"
#include "identity/token_manager.h"
#include "messaging/messaging.h"
#include "policy/enforcer.h"
#include "storage/database.h"
#include "storage/keystore.h"
#include "storage/withdrawal_outbox.h"

#include <algorithm>
#include <cstdlib>

namespace wb {
namespace {

class KnowledgeModule final : public HostModule {
public:
    explicit KnowledgeModule(ModuleContext& host)
        : HostModule(host, module_names::knowledge, {module_names::storage, module_names::decision_log, module_names::model, module_names::agent}) {}

    Status start() override {
        KeyStore keys(host_.data().keys());
        if (Status s = keys.load(); !s) return make_error("storage", "key store: " + s.error().message);
        auto key = keys.get_or_create("kg.db");
        if (!key) return make_error("storage", "kg.db key: " + key.error().message);
        MigrationOutcome outcome;
        auto db = knowledge::open_kg_database(host_.data().file("kg.db"), *key, outcome);
        if (!db) return make_error("storage", "kg.db: " + db.error().message);
        if (outcome.degraded) log::error(kAppLog, "kg.db migration failed; running read-only: " + outcome.failure);
        model_ = svc_.model.get();
        decisions_ = svc_.user_decisions.get();
        knowledge_ = publish_until_stop(svc_.knowledge, std::make_shared<knowledge::KnowledgeService>(env(), std::make_unique<knowledge::KgStore>(std::move(*db))));
        add_tools(host_, knowledge_->tools(), "knowledge tool");
        subscribe();
        register_forget();
        register_knowledge_rpc(host_.rpc, svc_.knowledge.getter(),
                               [this](const std::string& type, const std::string& id) { return host_.forget.forget(type, id); }, open_file);
        // Indexing resumes as soon as the host lifts a deferral (client/desktop-host Background Work Deferral).
        host_.gate.on_change([this] {
            if (const auto k = svc_.knowledge.get()) k->wake();
        });
        return {};
    }

    void ready() override { knowledge_->start(); }

    void on_stop() override {
        if (knowledge_) knowledge_->stop();
    }
    void on_release() override {
        knowledge_.reset();
        decisions_.reset();
        model_.reset();
    }

private:
    void subscribe() {
        on<events::MailEventSeen>([this](const events::MailEventSeen& e) {
            if (e.event.kind == "mail.sent") return;  // for the Agenda and triage only (close-replied-work)
            knowledge_->mail_event(e.event.kind, e.event.id);
        });
        // A message re-indexes its conversation day.
        on<events::TeamsEventSeen>([this](const events::TeamsEventSeen& e) {
            knowledge_->teams_item(teams::TeamsService::day_id(e.event.conversation_id, e.event.at_ms), false);
        });
        // The threads Source: a Thread is indexed when a Run in it finishes (client/knowledge-graph).
        on<events::ThreadFinished>([this](const events::ThreadFinished& e) { knowledge_->thread_finished(e.thread_id); });
        on<events::MeetingTranscribed>([this](const events::MeetingTranscribed& e) {
            const meeting::MeetingRecord& m = e.meeting;
            std::vector<knowledge::Turn> turns;
            for (const auto& x : e.turns) turns.push_back({jstr(x, "speaker"), jstr(x, "text"), m.started_at + jint(x, "start_ms")});
            knowledge_->meeting_transcript(m.id, m.title, m.started_at, turns, m.thread_id.empty() ? std::string{} : "skowork://thread/" + m.thread_id);
        });
        on<events::MeetingRemoved>([this](const events::MeetingRemoved& e) { knowledge_->meeting_removed(e.id); });
        on<events::PolicyChanged>([this](const events::PolicyChanged&) { host_.pool.post([this] { knowledge_->policy_changed(); }); });
    }

    void register_forget() {
        host_.forget.on_forget("thread", "knowledge-graph", [this](const std::string& id) { return knowledge_->thread_forgotten(id); });
        host_.forget.on_forget("source", "knowledge-graph", [this](const std::string& id) {
            const std::string kind = starts_with(id, "knowledge:") ? id.substr(10) : id;
            const auto& kinds = knowledge::source_kinds();
            if (std::find(kinds.begin(), kinds.end(), kind) == kinds.end()) return Status{};
            return knowledge_->forget_source(kind);
        });
        host_.forget.on_forget("item", "knowledge-graph", [this](const std::string& id) {
            const size_t colon = id.find(':');
            if (colon != std::string::npos) knowledge_->store().remove_item(id.substr(0, colon), id.substr(colon + 1));
            return Status{};
        });
        host_.forget.on_forget("entity", "knowledge-graph", [this](const std::string& id) {
            return starts_with(id, "knowledge:") ? knowledge_->forget_entity(std::atoll(id.c_str() + 10)) : Status{};
        });
    }

    // Only documents and plain text: the default action of a script or source file may run it.
    static Status open_file(const std::string& path) {
        const std::string kind = knowledge::file_kind(path);
        if (!knowledge::is_document_kind(kind) && kind != "md" && kind != "txt")
            return make_error("unsupported", "Only documents and text files open from a citation.");
        if (!open_in_shell(path, L"open")) return make_error("open_failed", "The file could not be opened.");
        return {};
    }

    knowledge::KnowledgeEnv env() {
        knowledge::KnowledgeEnv ke;
        ke.decisions = decisions_.get();
        ke.quality = [this](const std::string& counter, long long n) {
            if (const auto q = svc_.quality.get())
                q->add(eval::utc_day(system_clock().unix_millis()), "knowledge", counter,
                       eval::Variant::defaults(eval::Step::knowledge).instruction_id(), n);
        };
        ke.clock = &system_clock();
        ke.policy = [this](const std::string& name) { return host_.policy_value(name); };
        ke.index = [this](const std::string& method, const json& params) -> Result<json> {
            const auto workers = svc_.workers.get();
            if (!workers) return make_error("unavailable", "no worker host");
            return workers->call(WorkerRole::index, method, params);
        };
        ke.extract_document = [this](const std::string& kind, const std::string& bytes) -> Result<std::string> {
            const auto extractor = svc_.extractor.get();
            if (!extractor) return make_error("unavailable", "document extraction is not available");
            runtime::ToolContext ctx;
            return extractor->extract(kind, bytes, ctx);
        };
        ke.embed = [this](const std::vector<std::string>& texts, const model::RequestContext& ctx) { return model_->embed(texts, ctx); };
        ke.rerank = [this](const std::string& q, const std::vector<std::string>& passages, const model::RequestContext& ctx) {
            return model_->rerank(q, passages, ctx);
        };
        ke.chat = [this](const model::ChatRequest& req) { return model_->chat(req, {}); };
        ke.read_permitted = [this](const std::string& path) {
            const auto enforcer = svc_.enforcer.get();
            if (!enforcer) return false;
            auto final_path = policy::canonicalize(path);
            return final_path && policy::check_path(*final_path, policy::Access::read, enforcer->path_rules_now()).allowed;
        };
        ke.deferred = [this] { return host_.quota.indexing_paused() || !host_.gate.may_run(WorkKind::indexing); };
        ke.changed = [this] { host_.notify(contract::events::knowledge_changed); };
        add_sources(ke);
        add_user(ke);
        add_sharing(ke);
        return ke;
    }

    // The mail, calendar and Teams items, the Chats and the Threads that knowledge reads from their own stores.
    void add_sources(knowledge::KnowledgeEnv& ke) {
        ke.mail_item = [this](const std::string& kind, const std::string& id) -> std::optional<json> {
            if (kind == "teams") {  // Teams Chat Source: a conversation day
                const auto t = svc_.teams.get();
                return t ? t->knowledge_item(id) : std::nullopt;
            }
            const auto mail = svc_.mail.get();
            if (!mail || !mail->connected()) return std::nullopt;
            const auto agent = svc_.agent.get();
            return knowledge_mail_item(mail->store(), kind, id, agent ? &agent->runtime().store() : nullptr);
        };
        ke.mail_ids = [this](const std::string& kind) {
            if (kind == "teams") {
                const auto t = svc_.teams.get();
                return t ? t->knowledge_ids() : std::vector<std::string>{};
            }
            const auto mail = svc_.mail.get();
            return mail && mail->connected() ? knowledge_mail_ids(mail->store(), kind) : std::vector<std::string>{};
        };
        ke.mail_message = [this](const std::string& id) -> std::optional<json> {
            const auto mail = svc_.mail.get();
            return mail ? knowledge_mail_message(mail->store(), id) : std::nullopt;
        };
        ke.messaging_chat = [this](const std::string& id) -> std::optional<json> {
            const auto m = svc_.messaging.get();
            json c = m ? m->chat(id) : json();
            if (c.is_null()) return std::nullopt;
            return json{{"chat", std::move(c)}, {"messages", m->messages(id, messaging::kKeptPerChat)}};
        };
        ke.thread = [this](const std::string& id) -> std::optional<json> {
            const auto agent = svc_.agent.get();
            return agent ? knowledge_thread_item(agent->runtime().store(), id) : std::nullopt;
        };
        ke.thread_ids = [this] {
            std::vector<std::string> out;
            if (const auto agent = svc_.agent.get())
                for (const auto& t : agent->runtime().store().list_threads(5000)) out.push_back(t.id);
            return out;
        };
    }

    void add_user(knowledge::KnowledgeEnv& ke) {
        ke.directory = [this](const std::string& upn) -> Result<json> {
            const auto mail = svc_.mail.get();
            if (!mail) return make_error("not_connected", "mail is not running");
            return mail->directory_user(upn);
        };
        ke.user = [this]() -> std::pair<std::string, std::string> {
            const auto mail = svc_.mail.get();
            std::string email = mail ? mail->account() : std::string{};
            if (email.empty()) email = host_.user_principal();
            return {std::string{}, email};
        };
        // add-common-sense-knowledge-triage design D5, D6: the account principal is another name of the user, and the
        // user's Local Apps are the agent's own work products.
        ke.user_names = [this]() -> std::vector<std::string> {
            if (!svc_.tokens) return {};
            return {host_.user_principal()};
        };
        ke.local_apps = [this] {
            std::vector<std::string> out;
            const auto apps = svc_.apps.get();
            if (!apps) return out;
            for (const auto& a : apps->list()) {
                out.push_back(a.id);
                if (!a.manifest.name.empty()) out.push_back(a.manifest.name);
            }
            return out;
        };
    }

    // control-plane/team-knowledge (add-knowledge-sharing): only while the control channel is connected.
    void add_sharing(knowledge::KnowledgeEnv& ke) {
        const auto offline = [] { return make_error("offline", "The control plane is not connected."); };
        ke.team = [this, offline](const std::string& method, const std::string& path, const json& body) -> Result<json> {
            const auto cp = svc_.control_plane.get();
            if (!cp || !host_.connected()) return offline();
            return cp->call_json(method, path, body);
        };
        // Category publications send their previewed bytes unchanged, with the schema version they are written in.
        ke.publication = [this, offline](const std::string& method, const std::string& path, const std::string& body) -> Result<json> {
            const auto cp = svc_.control_plane.get();
            if (!cp || !host_.connected()) return offline();
            CallOptions o;
            o.headers.emplace_back("skowork-publication-version", "1");
            return cp->call_json_raw(method, path, body, o);
        };
        ke.pending_item_withdrawal = [this](const std::string& remote_id) -> Result<bool> {
            const auto tokens = svc_.tokens.get();
            if (!tokens) return make_error("unavailable", "Cannot check pending shared-data removal.");
            return WithdrawalOutbox(host_.data().file("withdrawals.dpapi"))
                .has_item(host_.config.idp_issuer, host_.config.control_plane_url, tokens->subject(), remote_id);
        };
        ke.retry_withdrawals = [this](const std::function<Status(const std::string&)>& remove) { retry_withdrawals(remove); };
    }

    void retry_withdrawals(const std::function<Status(const std::string&)>& remove) {
        const auto tokens = svc_.tokens.get();
        if (!tokens || host_.pending_remote_removals.load() == 0) return;
        const std::string subject = tokens->subject();
        if (subject.empty()) return;  // removals wait for a sign-in; only the bound account may send them
        const WithdrawalOutbox outbox(host_.data().file("withdrawals.dpapi"));
        const auto result = outbox.retry_items(host_.config.idp_issuer, host_.config.control_plane_url, subject, remove);
        if (!result) {
            log::warn(kAppLog, "pending shared-data removal: " + result.error().message);
            return;
        }
        if (result->completed) log::info(kAppLog, "pending shared-data removal: " + std::to_string(result->completed) + " confirmed");
        // The status poll shows the new count; the first-run notice ends with the last record.
        if (const auto state = outbox.load()) host_.pending_remote_removals = static_cast<int>(state->entries.size());
    }

    std::shared_ptr<model::ModelClient> model_;
    std::shared_ptr<eval::DecisionLog> decisions_;
    std::shared_ptr<knowledge::KnowledgeService> knowledge_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_knowledge_module(ModuleContext& host) { return std::make_unique<KnowledgeModule>(host); }

}  // namespace wb
