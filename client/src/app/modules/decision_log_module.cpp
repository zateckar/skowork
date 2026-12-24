// What the user decided about proposals (client/evaluation User Decision Log) and the Quality Counters (client/telemetry).
#include "app/modules/common.h"
#include "app/modules/modules.h"
#include "eval/decision_log.h"
#include "eval/quality.h"
#include "storage/app_store.h"
#include "telemetry/service.h"

namespace wb {
namespace {

class DecisionLogModule final : public HostModule {
public:
    explicit DecisionLogModule(ModuleContext& host) : HostModule(host, module_names::decision_log, {module_names::storage}) {}

    Status start() override {
        const auto store = svc_.store.get();
        decisions_ = publish(svc_.user_decisions, std::make_shared<eval::DecisionLog>(store->db()));
        quality_ = publish(svc_.quality, std::make_shared<eval::QualityCounters>(store->db()));
        // A forgotten Source takes its decision log entries with it (client/evaluation User Decision Log).
        host_.forget.on_forget("source", "decision-log", [this](const std::string& id) {
            if (id == "mail" || id == "calendar" || id == "teams") return decisions_->forget_source(id);
            if (id == "meetings") return decisions_->forget_source("meeting");
            return Status{};
        });
        return {};
    }

    void tick(unsigned t) override {
        // Entries older than 365 days go (hourly; cheap when there is nothing to prune).
        if (t % 3600 == 900) (void)decisions_->prune(system_clock().unix_millis());
        // Finished days are collected and sent hourly; each day once.
        const auto telemetry = svc_.telemetry.get();
        if (!telemetry || t % 3600 != 1200) return;
        const long long now = system_clock().unix_millis();
        const bool on = telemetry->level() != telemetry::Level::off;
        // Nothing is counted while telemetry is off, and nothing counted then is sent later (review minor 11).
        if (on) quality_->collect(now);
        (void)quality_->flush(
            [&telemetry](const std::vector<telemetry::Field>& f) { telemetry->emit(telemetry::Event::quality_daily, f); }, now, on);
    }

    void on_release() override {
        quality_.reset();
        decisions_.reset();
    }

private:
    std::shared_ptr<eval::DecisionLog> decisions_;
    std::shared_ptr<eval::QualityCounters> quality_;
};

}  // namespace

std::unique_ptr<CapabilityModule> make_decision_log_module(ModuleContext& host) { return std::make_unique<DecisionLogModule>(host); }

}  // namespace wb
