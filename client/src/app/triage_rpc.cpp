#include "app/triage_rpc.h"

namespace wb {

void register_triage_rpc(RpcRegistry& rpc, std::function<triage::TriageService*()> svc) {
    using Svc = triage::TriageService;
    const ServiceMethods<Svc> m(rpc, RpcExposure::ui, std::move(svc), "Triage is not available.");
    m.add(methods::triage_status, [](Svc& t, const json&) -> Result<json> { return t.status(); });
    m.add_status(methods::triage_configure, [](Svc& t, const json& p) { return t.configure(p); });
    m.add_status(methods::triage_ack_gap, [](Svc& t, const json&) { return t.acknowledge_gap(); });
    m.add_status(methods::triage_delete, [](Svc& t, const json&) { return t.delete_data(); });
    m.add(methods::triage_suggestion, [](Svc& t, const json& p) -> Result<json> { return t.suggestion(jstr(p, "thread_id")); });
    m.add_status(methods::triage_dismiss, [](Svc& t, const json& p) { return t.dismiss(jstr(p, "thread_id")); });
    m.add_status(methods::triage_no_action, [](Svc& t, const json& p) { return t.no_action(jstr(p, "thread_id")); });
    // improve-item-preparation D5: stop or resume automatic preparation of a recurring series.
    m.add_status(methods::triage_stop_series, [](Svc& t, const json& p) { return t.stop_series(jstr(p, "thread_id")); });
    m.add_status(methods::triage_resume_series, [](Svc& t, const json& p) { return t.resume_series(jstr(p, "series")); });
    m.add(methods::triage_start, [](Svc& t, const json& p) -> Result<json> {
        auto r = t.start_work(jstr(p, "thread_id"));
        if (!r) return r.error();
        return json{{"run_id", *r}};
    });
}

}  // namespace wb
