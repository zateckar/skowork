#include "shell/model.h"

#include <algorithm>
#include <cctype>

#include "base/time.h"

namespace wb::shell {

namespace {

std::string s(const json& j, const char* k) { return jstr(j, k); }

}  // namespace

std::optional<long long> iso_millis(std::string_view t) {
    // A moment to the second: a plain date ("2026-11-26") or a time without seconds is not one here.
    if (t.size() < 19 || (t[10] != 'T' && t[10] != ' ') || t[16] != ':') return std::nullopt;
    return parse_iso8601_ms(t);
}

ThreadEntry entry_from(const json& j) {
    ThreadEntry e;
    e.id = s(j, "id");
    e.title = s(j, "title");
    e.preview = s(j, "preview");
    e.last_activity = s(j, "last_activity");
    e.created_at = s(j, "created_at");
    if (const json* o = jobj(j, "origin")) {
        e.origin_kind = jstr(*o, "kind", "user");
        if (o->is_object() && o->contains("ref")) e.origin_ref = (*o)["ref"];
    }
    e.unread = jbool(j, "unread");
    e.archived = jbool(j, "archived");
    e.pinned = jbool(j, "pinned");
    e.folder_id = s(j, "folder_id");
    e.has_action = jbool(j, "has_action");
    e.running = jbool(j, "running");
    e.open_actions = jint(j, "open_actions");
    e.last_run_state = s(j, "last_run_state");
    const auto phase = s(j, "activity_phase");
    if (phase == "model" || phase == "tools" || phase == "idle") e.activity_phase = phase;
    e.active_tools = std::clamp(jint(j, "active_tools"), 0LL, 1024LL);
    e.kind = jstr(j, "kind", "thread");
    e.unread_count = jint(j, "unread_count");
    e.chat_kind = s(j, "chat_kind");
    e.presence = s(j, "presence");
    return e;
}

Counts counts_from(const json& j) { return {jint(j, "unread"), jint(j, "action"), jint(j, "running")}; }

RunInfo run_from(const json& j) {
    RunInfo r;
    r.id = s(j, "id");
    r.parent_run_id = s(j, "parent_run_id");
    r.state = s(j, "state");
    r.reason = s(j, "reason");
    r.role = s(j, "role");
    if (const json* o = jobj(j, "origin")) r.origin_kind = jstr(*o, "kind");
    r.unattended = jbool(j, "unattended");
    r.active_ms = jint(j, "active_ms");
    r.usage.calls = jint(j, "model_calls");
    if (const json* u = jobj(j, "usage"); u && u->is_object())
        r.usage = {jint(*u, "prompt"), jint(*u, "completion"), jint(*u, "reasoning"), r.usage.calls};
    r.created_at = s(j, "created_at");
    r.started_at = s(j, "started_at");
    r.ended_at = s(j, "ended_at");
    if (const json* ev = jobj(j, "events"); ev && ev->is_array())
        for (const json& e : *ev) {
            StoredEvent se;
            se.seq = jint(e, "seq");
            se.at = s(e, "at");
            se.kind = s(e, "kind");
            if (const json* p = jobj(e, "payload"); p && p->is_object()) se.payload = *p;
            r.events.push_back(std::move(se));
        }
    return r;
}

ActionItem action_from(const json& j) {
    ActionItem a;
    a.id = s(j, "id");
    a.thread_id = s(j, "thread_id");
    a.run_id = s(j, "run_id");
    a.kind = jstr(j, "kind") == "approval" ? "approval" : "question";
    a.call_id = s(j, "call_id");
    if (const json* p = jobj(j, "payload"); p && p->is_object()) a.payload = *p;
    a.created_at = s(j, "created_at");
    a.resolved_at = s(j, "resolved_at");
    if (j.is_object() && j.contains("resolution")) a.resolution = j["resolution"];
    a.raised_by = s(j, "raised_by");
    return a;
}

FeedSnapshot snapshot_from(const json& j) {
    FeedSnapshot f;
    if (const json* e = jobj(j, "entry")) f.entry = entry_from(*e);
    if (const json* a = jobj(j, "runs"); a && a->is_array())
        for (const json& r : *a) f.runs.push_back(run_from(r));
    if (const json* a = jobj(j, "subagents"); a && a->is_array())
        for (const json& r : *a) f.subagents.push_back(run_from(r));
    if (const json* a = jobj(j, "actions"); a && a->is_array())
        for (const json& x : *a) f.actions.push_back(action_from(x));
    if (const json* a = jobj(j, "queued"); a && a->is_array())
        for (const json& q : *a) f.queued.push_back({jint(q, "id"), s(q, "text"), s(q, "mode"), s(q, "created_at")});
    return f;
}

LiveRunEvent live_event_from(const json& j) {
    LiveRunEvent e;
    e.kind = s(j, "kind");
    e.run_id = s(j, "run_id");
    e.thread_id = s(j, "thread_id");
    e.seq = jint(j, "seq");
    e.at = s(j, "at");
    if (const json* d = jobj(j, "data"); d && d->is_object()) e.data = *d;
    return e;
}

}  // namespace wb::shell
