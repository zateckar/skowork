// client/daily-report (design D7): the report written once a working day at the user's time, from the sources that
// report::collect_digest chooses.
#include "app/agent_service.h"
#include "app/mail_trust.h"
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "base/time.h"
#include "inbox/inbox_service.h"
#include "report/collect.h"
#include "report/daily_report.h"
#include "storage/app_store.h"
#include "triage/triage.h"

#include <chrono>
#include <mutex>
#include <thread>

namespace wb {
namespace {

constexpr char kReportThreads[] = "daily_report.threads";
constexpr char kUnapprovedUntil[] = "daily_report.unapproved_until";

class ReportModule final : public HostModule {
public:
    explicit ReportModule(ModuleContext& host)
        : HostModule(host, module_names::report, {module_names::storage, module_names::agent, module_names::inbox}) {}

    void register_rpc() override {
        const ServiceMethods<report::DailyReport> m(host_.rpc, RpcExposure::ui, svc_.report.getter(), "The Daily report is not available.");
        m.add(methods::daily_report_status, [](report::DailyReport& r, const json&) -> Result<json> { return r.status(); });
        m.add_status(methods::daily_report_configure, [](report::DailyReport& r, const json& p) { return r.configure(p); });
        host_.rpc.add(methods::daily_report_write_now, RpcExposure::ui, [this](const json&) { return write_now(); });
    }

    Status start() override {
        store_ = svc_.store.get();
        report_ = publish_until_stop(svc_.report, std::make_shared<report::DailyReport>(env()));
        host_.forget.on_forget("source", "daily-report", [this](const std::string& id) { return id == "daily_report" ? report_->forget() : Status{}; });
        return {};
    }

    void tick(unsigned t) override {
        if (t % 5 != 4 || writing_.exchange(true)) return;
        host_.pool.post([this] {
            const Writing release{writing_};
            try {
                if (const auto r = svc_.report.get()) r->tick();
            } catch (const std::exception& e) {
                log::warn(kAppLog, std::string("daily report: ") + e.what());
            } catch (...) {
                log::warn(kAppLog, "daily report: unknown error");
            }
        });
    }

    // A report being written ends before the services it reads stop.
    void on_stop() override {
        while (writing_.load()) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    void on_release() override {
        report_.reset();
        store_.reset();
    }

private:
    struct Writing {
        std::atomic<bool>& flag;
        ~Writing() { flag = false; }  // also when writing throws: on_stop() waits on this flag
    };

    // One writer at a time with the scheduled tick (at most one report per day).
    Result<json> write_now() {
        if (!svc_.report) return make_error("unavailable", "The Daily report is not available.");
        if (writing_.exchange(true)) return make_error("busy", "A Daily report is being written.");
        const Writing release{writing_};
        const auto r = svc_.report.get();
        if (!r) return make_error("unavailable", "The Daily report is not available.");  // quitting
        auto t = r->write_now();
        if (!t) return t.error();
        return json{{"thread_id", *t}};
    }

    report::Env env() {
        report::Env re;
        re.get = [this](const std::string& k) -> std::optional<std::string> {
            auto v = store_->setting(k);
            if (v && v->empty()) return std::nullopt;
            return v;
        };
        re.set = [this](const std::string& k, const std::string& v) { return store_->set_setting(k, v); };
        re.language = [this] { return host_.ui_language(); };
        re.policy = [this](const std::string& key) { return host_.policy_value(key); };
        re.now = [] { return system_clock().unix_millis(); };
        re.local = [](long long ms) {
            const std::tm lt = local_tm(ms);
            return report::LocalTime{lt.tm_year + 1900, lt.tm_mon + 1, lt.tm_mday, lt.tm_wday, lt.tm_hour, lt.tm_min};
        };
        re.paused = [this] { return host_.gate.paused(); };
        re.sources_ready = [this] {
            const auto mail = svc_.mail.get();
            const auto teams = svc_.teams.get();
            return (mail && mail->connected()) || (teams && teams->enabled());
        };
        re.collect = [this](long long since, long long now) { return collect(since, now); };
        re.start = [this](const std::string& title, const std::string& message, const std::string& digest, const std::string& preamble) {
            return start_run(title, message, digest, preamble);
        };
        re.notify = [this](const std::string& title, const std::string& route) { host_.toast(title, "", route); };
        re.changed = [this] { host_.notify(contract::events::daily_report_changed); };
        return re;
    }

    Result<std::string> start_run(const std::string& title, const std::string& message, const std::string& digest, const std::string& preamble) {
        const auto agent = svc_.agent.get();
        if (!agent) return make_error("unavailable", "The agent is not running.");
        json ref = {{"daily_report", true}, {"title", title}};
        // Mail Sent Without Approval: from the client's records, never from the model's answer. The time of the last list
        // is kept, so that a mail is listed once and none is missed.
        const long long listed_until = system_clock().unix_millis();
        const auto trust = svc_.mail_trust.get();
        if (trust)
            if (json sent = sent_without_approval(*trust, listed_until); !sent.empty()) ref["sent_without_approval"] = std::move(sent);
        auto t = host_.new_thread(title, "system", ref, /*unread=*/true);
        if (!t) return t.error();
        // Registered as a report Thread before the Run starts, so its very first tool call is already read-only.
        json threads = json::array();
        if (const auto prev = store_->setting(kReportThreads))
            if (auto j = parse_json(*prev); j && j->is_array()) threads = *j;
        threads.push_back(*t);
        (void)store_->set_setting(kReportThreads, threads.dump());
        runtime::StartOptions o;
        o.unattended = true;
        o.untrusted = runtime::Provenance{"daily-report", *t, iso8601_utc_now(), false};
        o.preamble = preamble;
        auto run = agent->runtime().start_run(*t, message + "\n\n" + digest, o);
        if (!run) return run.error();
        if (trust) (void)store_->set_setting(kUnapprovedUntil, std::to_string(listed_until));
        if (const auto triage = svc_.triage.get()) {
            // The information items in this report are not listed again (improve-triage-results D3).
            const std::lock_guard lock(info_mx_);
            triage->reported(info_);
            info_.clear();
        }
        return *t;
    }

    json sent_without_approval(MailTrust& trust, long long now) {
        const auto raw = store_->setting(kUnapprovedUntil);
        const long long from = raw && !raw->empty() ? std::strtoll(raw->c_str(), nullptr, 10) : now - 30LL * 86'400'000;
        json sent = json::array();
        for (const auto& m : trust.sent_without_approval(from + 1, now))
            if (sent.size() < 100) sent.push_back({{"to", m.to}, {"subject", m.subject}, {"thread_id", m.thread_id}, {"at", iso8601_utc_ms(m.at_ms)}});
        return sent;
    }

    report::Digest collect(long long since, long long now) {
        const auto trust = svc_.mail_trust.get();
        report::CollectSources src;
        const auto mail = svc_.mail.get();
        if (mail) src.user_address = mail->account();
        if (const auto raw = store_->setting("daily_report.settings")) src.settings = report::parse_settings(parse_json(*raw).value_or(json::object()));
        if (mail && mail->available()) {
            src.events = [&mail](long long from, long long to) { return events(mail->store(), from, to); };
            src.mail = [&mail, &trust](long long since_ms) { return messages(mail->store(), since_ms, trust.get()); };
        }
        const auto teams = svc_.teams.get();
        if (teams && teams->enabled())
            src.chats = [&teams, &trust](long long since_ms, long long floor_ms, size_t limit) {
                std::vector<report::CollectChat> out;
                for (const auto& m : teams->relevant_since(since_ms, floor_ms, limit)) {
                    const auto c = teams->conversation(m.conversation_id);
                    out.push_back({m.conversation_id, m.id, c ? teams->display_name(*c) : std::string("Teams"), c ? c->type : std::string{},
                                   m.sender_name, m.text, m.at_ms, m.mentions_me,
                                   trust ? jstr(trust->sender_origin(m.sender_name, m.sender_email, m.mine), "origin") : std::string{}});
                }
                return out;
            };
        const auto agenda = svc_.agenda.get();
        if (agenda && agenda->active()) src.agenda = [&agenda] { return agenda->list(); };
        const auto triage = svc_.triage.get();
        if (triage)
            src.triage = [this, &triage] {
                auto t = triage->digest();
                const std::lock_guard lock(info_mx_);
                info_ = t.info;  // marked reported once the report is written
                return t;
            };
        return report::collect_digest(src, since, now);
    }

    static std::vector<report::CollectEvent> events(mail::MailStore& store, long long from, long long to) {
        std::vector<report::CollectEvent> out;
        for (const auto& e : store.events_between(from, to))
            out.push_back({e.id, e.subject, e.location, e.organizer.name, e.organizer.address, e.start_at, e.end_at, e.cancelled,
                           e.withheld, e.masked, !e.online_url.empty(), e.all_day});
        return out;
    }

    static std::vector<report::CollectMail> messages(mail::MailStore& store, long long since_ms, MailTrust* trust) {
        mail::SearchQuery q;
        q.since = since_ms;
        q.limit = 200;
        std::vector<report::CollectMail> out;
        for (const auto& m : store.search(q)) {
            report::CollectMail x{m.id, m.subject, m.from.name, m.from.address, m.body, m.preview, {}, m.received_at,
                                  m.is_read, m.has_attachments, m.withheld, m.is_draft, false, {}};
            for (const auto& p : m.to) x.to.push_back(p.address);
            const auto f = store.folder(m.folder_id);
            if (f) x.own_folder = mail::own_mail_folder(*f);
            if (trust) x.origin = jstr(trust->message_origin(m, f ? to_lower(f->well_known) : std::string{}), "origin");
            out.push_back(std::move(x));
        }
        return out;
    }

    std::shared_ptr<AppStore> store_;
    std::shared_ptr<report::DailyReport> report_;
    std::atomic<bool> writing_{false};
    std::mutex info_mx_;
    std::vector<triage::TriageService::DigestItem> info_;  // collected for the report being written
};

}  // namespace

std::unique_ptr<CapabilityModule> make_report_module(ModuleContext& host) { return std::make_unique<ReportModule>(host); }

}  // namespace wb
