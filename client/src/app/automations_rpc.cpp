#include "app/automations_rpc.h"

#include <memory>

namespace wb {

void register_automations_rpc(RpcRegistry& rpc, AutomationsRpcEnv env) {
    auto e = std::make_shared<AutomationsRpcEnv>(std::move(env));
    const auto unavailable = [] { return make_error("unavailable", "the scheduler is not running"); };
    rpc.add(methods::automations_list, RpcExposure::ui, [e, unavailable](const json&) -> Result<json> {
        scheduler::Scheduler* s = e->scheduler();
        if (!s) return unavailable();
        const std::string zone_id = e->local_zone ? e->local_zone() : std::string("UTC");
        json remote = json::array();
        if (e->db) {
            auto q = e->db->prepare("SELECT task_id, issuer_name, state, thread_id, note, created_at FROM remote_tasks ORDER BY created_at DESC LIMIT 50");
            while (q.step())  // created_at in unix ms; the window shows it in its own format
                remote.push_back({{"task_id", q.col_text(0)}, {"issuer_name", q.col_text(1)}, {"state", q.col_text(2)},
                                  {"thread_id", q.col_text(3)}, {"note", q.col_text(4)}, {"created_at", q.col_int(5)}});
        }
        return json{{"triggers", s->list()}, {"kinds", s->available_kinds()}, {"local_zone", zone_id}, {"remote", remote}};
    });
    rpc.add(methods::automations_get, RpcExposure::ui, [e, unavailable](const json& p) -> Result<json> {
        scheduler::Scheduler* s = e->scheduler();
        if (!s) return unavailable();
        auto t = s->get(jstr(p, "id"));
        if (!t) return t.error();
        if (e->first_message_seq)
            for (auto& o : (*t)["history"])
                if (const std::string run = jstr(o, "run_id"); !run.empty())
                    if (const auto seq = e->first_message_seq(run)) o["msg_seq"] = *seq;
        return t;
    });
    rpc.add(methods::automations_save, RpcExposure::ui, [e, unavailable](const json& p) -> Result<json> {
        scheduler::Scheduler* s = e->scheduler();
        if (!s) return unavailable();
        const json def = p.contains("definition") ? p["definition"] : json::object();
        const std::string id = jstr(p, "id");
        return id.empty() ? s->create(def, "user") : s->update(id, def);
    });
    rpc.add(methods::automations_delete, RpcExposure::ui, [e, unavailable](const json& p) -> Result<json> {
        scheduler::Scheduler* s = e->scheduler();
        if (!s) return unavailable();
        if (Status st = s->remove(jstr(p, "id")); !st) return st.error();
        return json::object();
    });
    rpc.add(methods::automations_run_now, RpcExposure::ui, [e, unavailable](const json& p) -> Result<json> {
        scheduler::Scheduler* s = e->scheduler();
        if (!s) return unavailable();
        return s->run_now(jstr(p, "id"));
    });
}

}  // namespace wb
