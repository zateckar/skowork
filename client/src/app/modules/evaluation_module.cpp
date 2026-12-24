// client/evaluation (add-evaluation-export): pipe-only export and replay, refused while policy.evaluation.export is off.
#include "app/build_info.h"
#include "app/eval_rpc.h"
#include "app/mail_trust.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "eval/decision_log.h"
#include "eval/eval_jobs.h"
#include "eval/eval_service.h"
#include "eval/setting.h"
#include "knowledge/knowledge_service.h"
#include "storage/app_store.h"
#include "triage/triage.h"

#include <mutex>

namespace wb {
namespace {

class EvaluationModule final : public HostModule {
public:
    explicit EvaluationModule(ModuleContext& host) : HostModule(host, module_names::evaluation, {module_names::storage}) {}

    void register_rpc() override {
        register_eval_rpc(host_.rpc, [this] { return service(); }, [this] { return enabled(); });
    }

    Status start() override {
        store_ = svc_.store.get();
        decisions_ = svc_.user_decisions.get();
        model_ = svc_.model.get();
        const std::lock_guard lock(mx_);
        open_ = true;
        return {};
    }

    void tick(unsigned t) override {
        // A running export or replay stops when policy.evaluation.export is turned off (review minor 13).
        if (t % 10 != 7 || enabled()) return;
        const std::lock_guard lock(mx_);
        if (eval_) eval_->cancel_all();
    }

    // An export or replay reads the stores, the model and the stt worker: it is told to stop first, and its threads have
    // joined before those go.
    void begin_stop() override {
        const std::lock_guard lock(mx_);
        open_ = false;
        if (eval_) eval_->cancel_all();
    }
    void on_release() override {
        eval_.reset();
        model_.reset();
        decisions_.reset();
        store_.reset();
    }

private:
    bool enabled() const {
        const auto p = host_.policy();
        return p && eval::export_enabled(*p);
    }

    // Made on first use.
    eval::EvalService* service() {
        const std::lock_guard lock(mx_);
        if (!open_) return nullptr;
        if (!eval_) eval_ = std::make_unique<eval::EvalJobs>(export_env(), replay_env());
        return eval_.get();
    }

    // The Sources are looked up when each export runs: one that starts after the first eval call is still exported.
    eval::ExportEnv export_env() {
        eval::ExportEnv xe;
        xe.mail = [this]() -> mail::MailStore* {
            const auto m = svc_.mail.get();
            return m ? &m->store() : nullptr;
        };
        xe.teams = svc_.teams.getter();
        xe.meetings = [this]() -> meeting::MeetingStore* {
            const auto m = svc_.meetings.get();
            return m ? &m->store() : nullptr;
        };
        xe.app_db = &store_->db();
        xe.decisions = decisions_.get();
        xe.facts_of = [this](const std::string& source, const std::string& ext_id) -> json {
            const auto knowledge = svc_.knowledge.get();
            const auto item = knowledge ? knowledge->store().item(source, ext_id) : std::nullopt;
            if (!item) return json::array();
            const json detail = knowledge->item_detail(item->id);
            return detail.contains("facts") ? detail["facts"] : json::array();
        };
        xe.now = [] { return system_clock().unix_millis(); };
        xe.client_version = kVersion;
        return xe;
    }

    eval::ReplayEnv replay_env() {
        eval::ReplayEnv re;
        re.model = model_.get();
        re.responsibilities = [this] {
            const auto t = svc_.triage.get();
            return t ? jstr(t->status(), "responsibilities") : std::string{};
        };
        re.identity = [this] { return user_identity(host_); };
        re.tz_offset_min = [](long long ms) { return local_offset_at(ms); };
        re.author = [this](const std::string& address) {
            const auto trust = svc_.mail_trust.get();
            return trust ? trust->author_phrase(address) : std::string{};
        };
        re.user_name = [this] { return user_identity(host_).name; };
        re.now = [] { return system_clock().unix_millis(); };
        re.speech = [this](const json& request) {
            return transcribe(host_, json{{"tracks", request.value("tracks", json::array())},
                                          {"language", jstr(request, "language")},
                                          {"vocabulary", request.value("vocabulary", json::array())},
                                          {"settings", request.value("settings", json::object())},
                                          {"diarize", !request.contains("diarize") || jbool(request, "diarize")}});
        };
        re.speech_busy = [this] {
            const auto m = svc_.meetings.get();
            return m && (m->capturing() || !m->store().in_states({"transcribing"}).empty());
        };
        return re;
    }

    std::shared_ptr<AppStore> store_;
    std::shared_ptr<eval::DecisionLog> decisions_;
    std::shared_ptr<model::ModelClient> model_;
    std::mutex mx_;
    bool open_ = false;
    std::unique_ptr<eval::EvalService> eval_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_evaluation_module(ModuleContext& host) { return std::make_unique<EvaluationModule>(host); }

}  // namespace wb
