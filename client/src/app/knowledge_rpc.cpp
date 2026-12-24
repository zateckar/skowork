#include "app/knowledge_rpc.h"

#include "base/source_ref.h"
#include "base/strings.h"
#include "base/time.h"
#include "runtime/run_context.h"

#include <algorithm>
#include <set>

namespace wb {

void register_knowledge_rpc(RpcRegistry& rpc, std::function<knowledge::KnowledgeService*()> service,
                            std::function<Status(const std::string& type, const std::string& id)> forget,
                            std::function<Status(const std::string& path)> open_file) {
    using Svc = knowledge::KnowledgeService;
    const ServiceMethods<Svc> methods(rpc, RpcExposure::ui, std::move(service), "knowledge is not running");
    const auto done = &rpc_reply;
    const auto add = [&methods](contract::Method method, ServiceMethods<Svc>::Method fn) { methods.add(method, std::move(fn)); };
    add(methods::knowledge_status, [](Svc& s, const json&) -> Result<json> { return s.status(); });
    add(methods::knowledge_source_set, [done](Svc& s, const json& p) { return done(s.set_source_enabled(jstr(p, "kind"), jbool(p, "enabled", true))); });
    add(methods::knowledge_source_pause, [done](Svc& s, const json& p) { return done(s.set_source_paused(jstr(p, "kind"), jbool(p, "paused", true))); });
    add(methods::knowledge_source_reindex, [done](Svc& s, const json& p) { return done(s.reindex(jstr(p, "kind"))); });
    // Forgetting goes through the forget cascade, so every feature drops what it derived from the Source.
    add(methods::knowledge_source_forget, [done, forget](Svc& s, const json& p) {
        const std::string kind = jstr(p, "kind");
        if (forget) return done(forget("source", "knowledge:" + kind));
        return done(s.forget_source(kind));
    });
    add(methods::knowledge_item_forget, [done](Svc& s, const json& p) { return done(s.forget_item(jint(p, "item_id"))); });
    add(methods::knowledge_entity_forget, [done, forget](Svc& s, const json& p) {
        if (forget) return done(forget("entity", "knowledge:" + std::to_string(jint(p, "id"))));
        return done(s.forget_entity(jint(p, "id")));
    });
    add(methods::knowledge_entity_merge, [done](Svc& s, const json& p) { return done(s.merge_entities(jint(p, "from"), jint(p, "into"))); });
    add(methods::knowledge_entity_split, [](Svc& s, const json& p) -> Result<json> {
        auto r = s.split_entity(jint(p, "id"), jstr(p, "alias"));
        if (!r) return r.error();
        return json{{"id", *r}};
    });
    // Entities in pages: {entities, next}; pass next as `after` to continue.
    add(methods::knowledge_entities, [](Svc& s, const json& p) -> Result<json> {
        return s.entities_page(jstr(p, "query"), static_cast<int>(jint(p, "limit", 20)), p.value("after", json(nullptr)));
    });
    add(methods::knowledge_items, [](Svc& s, const json& p) -> Result<json> {
        return json{{"items", s.items(jstr(p, "query"), static_cast<int>(jint(p, "limit", 20)))}};
    });
    // The Knowledge view reads with the knowledge tools' state filter: {category, history} as they take them.
    add(methods::knowledge_entity, [](Svc& s, const json& p) -> Result<json> {
        const auto f = s.knowledge_filter(p);
        if (!f) return f.error();
        json e = s.entity_profile(jint(p, "id"), *f);
        if (e.is_null()) return make_error("not_found", "no such entity");
        return e;
    });
    add(methods::knowledge_categories, [](Svc& s, const json&) -> Result<json> { return json{{"categories", s.categories()}}; });
    // Inspectable Category Assignment: the user's category records and locked decisions (UI only, never agent tools).
    add(methods::knowledge_category_create, [](Svc& s, const json& p) -> Result<json> {
        auto r = s.create_category(jstr(p, "name"));
        if (!r) return r.error();
        return json{{"id", *r}};
    });
    add(methods::knowledge_category_rename, [done](Svc& s, const json& p) { return done(s.rename_category(jint(p, "id"), jstr(p, "name"))); });
    add(methods::knowledge_category_delete, [done](Svc& s, const json& p) { return done(s.delete_category(jint(p, "id"))); });
    add(methods::knowledge_category_merge, [done](Svc& s, const json& p) { return done(s.merge_categories(jint(p, "from"), jint(p, "into"))); });
    add(methods::knowledge_category_decide, [done](Svc& s, const json& p) {
        return done(s.decide_category(jint(p, "fact_id"), jint(p, "category_id"), jstr(p, "decision")));
    });
    add(methods::knowledge_category_reset, [done](Svc& s, const json& p) { return done(s.reset_category(jint(p, "fact_id"), jint(p, "category_id"))); });
    add(methods::knowledge_fact_categories, [](Svc& s, const json& p) { return s.fact_categories(jint(p, "fact_id")); });
    // Possible inconsistency review: the user's decisions, tied to the excerpts and knowledge generation shown (UI only).
    add(methods::knowledge_reviews, [](Svc& s, const json& p) -> Result<json> {
        const json after = p.value("after", json(nullptr));
        return s.reviews_page(static_cast<int>(jint(p, "limit", 50)), after.is_object() ? static_cast<int>(jint(after, "rank", -1)) : -1,
                              after.is_object() ? jint(after, "id") : 0);
    });
    add(methods::knowledge_review, [](Svc& s, const json& p) { return s.review(jint(p, "id")); });
    add(methods::knowledge_category_suggestions, [](Svc& s, const json& p) -> Result<json> {
        const json after = p.value("after", json(nullptr));
        return s.category_suggestions(after.is_object() ? jint(after, "fact_id") : 0, after.is_object() ? jint(after, "category_id") : 0,
                                      static_cast<int>(jint(p, "limit", 50)));
    });
    // Suggested new category names: listed, accepted (optionally under another name), renamed or dismissed (UI only).
    add(methods::knowledge_category_names, [](Svc& s, const json& p) -> Result<json> {
        return s.suggested_category_names(jint(p, "before", 0), static_cast<int>(jint(p, "limit", 20)));
    });
    add(methods::knowledge_category_name_accept, [](Svc& s, const json& p) { return s.accept_category_name(jint(p, "id"), jstr(p, "name")); });
    add(methods::knowledge_category_name_rename, [done](Svc& s, const json& p) { return done(s.rename_category_name(jint(p, "id"), jstr(p, "name"))); });
    add(methods::knowledge_category_name_dismiss, [done](Svc& s, const json& p) { return done(s.dismiss_category_name(jint(p, "id"))); });
    // Current knowledge in pages: {category: id, or 0 for Uncategorized; absent for all}, before the last id seen.
    add(methods::knowledge_facts, [](Svc& s, const json& p) -> Result<json> {
        std::optional<long long> category;
        if (p.contains("category") && p["category"].is_number_integer()) category = p["category"].get<long long>();
        return s.facts_page(category, jint(p, "before", 0), static_cast<int>(jint(p, "limit", 50)), jstr(p, "importance") == "low");
    });
    add(methods::knowledge_review_decide, [done](Svc& s, const json& p) {
        return done(s.decide_review(jint(p, "id"), jstr(p, "decision"), jstr(p, "reason"), jint(p, "generation")));
    });
    add(methods::knowledge_review_reopen, [done](Svc& s, const json& p) { return done(s.reopen_review(jint(p, "id"), jint(p, "generation"))); });
    add(methods::knowledge_review_history, [](Svc& s, const json& p) { return s.review_history(jint(p, "id")); });
    // Knowledge impact previews: a destructive or large change is confirmed against the revision it was previewed on.
    add(methods::knowledge_preview_import, [](Svc& s, const json& p) { return s.preview_import(jstr(p, "path")); });
    add(methods::knowledge_preview_exclusion, [](Svc& s, const json& p) { return s.preview_exclusion(jstr(p, "kind"), jstr(p, "value")); });
    add(methods::knowledge_preview_forget, [](Svc& s, const json& p) { return s.preview_forget(jint(p, "id")); });
    add(methods::knowledge_preview_page, [](Svc& s, const json& p) {
        return s.preview_page(jstr(p, "token"), jstr(p, "kind"), static_cast<int>(jint(p, "offset", 0)), static_cast<int>(jint(p, "limit", 50)));
    });
    add(methods::knowledge_preview_analysis, [](Svc& s, const json& p) {
        return s.preview_analysis(jstr(p, "token"), static_cast<int>(jint(p, "offset", 0)), static_cast<int>(jint(p, "limit", 50)));
    });
    add(methods::knowledge_preview_confirm, [](Svc& s, const json& p) {
        return s.confirm_preview(jstr(p, "token"), p.value("accept_incomplete", false));
    });
    add(methods::knowledge_preview_cancel, [done](Svc& s, const json& p) { return done(s.cancel_preview(jstr(p, "token"))); });
    // Source change reports: what each revision of an indexed item changed and which facts lost support.
    add(methods::knowledge_fact, [](Svc& s, const json& p) { return s.fact_detail(jint(p, "id")); });
    add(methods::knowledge_changes, [](Svc& s, const json& p) -> Result<json> {
        return s.change_reports(jint(p, "before", 0), static_cast<int>(jint(p, "limit", 50)), jint(p, "item_id", 0));
    });
    add(methods::knowledge_change, [](Svc& s, const json& p) {
        return s.change_report(jint(p, "id"), static_cast<int>(jint(p, "offset", 0)), static_cast<int>(jint(p, "limit", 50)));
    });
    // A citation of a file: opened only when it is an indexed item of the files Source, never an arbitrary path.
    add(methods::knowledge_open, [done, open_file](Svc& s, const json& p) -> Result<json> {
        const std::string ref = jstr(p, "ref");
        const auto it = s.store().item("files", ref);
        if (!it || !open_file) return make_error("not_found", "This source is not an indexed file.");
        return done(open_file(it->ext_id));
    });
    add(methods::knowledge_folder_add, [done](Svc& s, const json& p) { return done(s.add_folder(jstr(p, "path"))); });
    add(methods::knowledge_folder_remove, [done](Svc& s, const json& p) { return done(s.remove_folder(jstr(p, "path"))); });
    add(methods::knowledge_exclusion_add, [done](Svc& s, const json& p) { return done(s.add_exclusion(jstr(p, "kind"), jstr(p, "value"))); });
    add(methods::knowledge_exclusion_remove, [done](Svc& s, const json& p) { return done(s.remove_exclusion(jstr(p, "kind"), jstr(p, "value"))); });

    // ---- The Knowledge view (add-knowledge-sharing) ----
    // Imported documents: each path is added on its own; the answer lists the ones that failed with the reason.
    add(methods::knowledge_document_add, [](Svc& s, const json& p) -> Result<json> {
        json failed = json::array();
        int added = 0;
        for (const auto& path : p.value("paths", json::array())) {
            if (!path.is_string()) continue;
            if (Status st = s.add_document(path.get<std::string>()); st) ++added;
            else failed.push_back({{"path", path}, {"reason", st.error().message}});
        }
        if (added == 0 && !failed.empty()) return make_error("import_failed", jstr(failed[0], "reason"));
        return json{{"added", added}, {"failed", failed}};
    });
    add(methods::knowledge_document_remove, [done](Svc& s, const json& p) { return done(s.remove_document(jstr(p, "path"))); });
    add(methods::knowledge_notes, [](Svc& s, const json&) -> Result<json> { return json{{"notes", s.notes()}}; });
    add(methods::knowledge_note_get, [](Svc& s, const json& p) -> Result<json> {
        json n = s.note(jint(p, "id"));
        if (n.is_null()) return make_error("not_found", "no such note");
        return n;
    });
    add(methods::knowledge_note_save, [](Svc& s, const json& p) -> Result<json> {
        auto r = s.save_note(jint(p, "id"), jstr(p, "title"), jstr(p, "text"), p.value("origin", json(nullptr)));
        if (!r) return r.error();
        return json{{"id", *r}};
    });
    // Save as note (add-save-as-note): a draft for the editor; nothing is stored.
    add(methods::knowledge_note_draft_from_mail, [](Svc& s, const json& p) { return s.draft_from_mail(jint(p, "item_id")); });
    add(methods::knowledge_note_draft_from_chat, [](Svc& s, const json& p) { return s.draft_from_chat(jstr(p, "chat"), jstr(p, "period", "week")); });
    add(methods::knowledge_save_as_note, [](Svc& s, const json&) -> Result<json> { return json{{"enabled", s.config().save_as_note}}; });
    add(methods::knowledge_note_delete, [done](Svc& s, const json& p) { return done(s.delete_note(jint(p, "id"))); });
    add(methods::knowledge_browse, [](Svc& s, const json& p) -> Result<json> {
        return json{{"items", s.browse(jstr(p, "source"), jstr(p, "query"), static_cast<int>(std::clamp<long long>(jint(p, "limit", 100), 1, 500)))},
                    {"counts", s.source_counts()}};
    });
    add(methods::knowledge_item, [](Svc& s, const json& p) -> Result<json> {
        const auto f = s.knowledge_filter(p);
        if (!f) return f.error();
        json it = s.item_detail(jint(p, "id"), *f);
        if (it.is_null()) return make_error("not_found", "This item is no longer in your knowledge.");
        return it;
    });
    // The same retrieval the agent uses, with team knowledge.
    add(methods::knowledge_search, [](Svc& s, const json& p) -> Result<json> {
        const auto f = s.knowledge_filter(p);
        if (!f) return f.error();
        knowledge::SearchOptions o;
        o.limit = static_cast<int>(std::clamp<long long>(jint(p, "limit", 20), 1, 50));
        o.team = true;
        o.category = f->category;
        const auto r = s.search(trim(jstr(p, "query")), o);
        json passages = json::array();
        for (const auto& x : r.passages) {
            json j = {{"source", x.source}, {"title", x.title}, {"ref", x.ref}, {"text", x.text}, {"item_id", x.item_id}};
            if (x.date) j["date"] = iso8601_utc(sys_clock::time_point(std::chrono::milliseconds(x.date)));
            // The statement sits beside the passage it was extracted from; the passage stays the evidence (design D3).
            if (!x.statement.empty()) j["statement"] = x.statement;
            if (x.source == "team") {
                j["owner"] = x.owner;
                j["groups"] = x.groups;
            }
            passages.push_back(std::move(j));
        }
        json out = {{"passages", passages}, {"semantic", r.semantic}, {"team_searched", r.team_searched}};
        if (!r.team_note.empty()) out["team_note"] = r.team_note;
        return out;
    });
    add(methods::knowledge_fact_edit, [done](Svc& s, const json& p) { return done(s.edit_fact(jstr(p, "kind"), jint(p, "id"), jstr(p, "text"))); });
    add(methods::knowledge_fact_delete, [done](Svc& s, const json& p) { return done(s.delete_fact(jstr(p, "kind"), jint(p, "id"))); });
    add(methods::knowledge_fact_importance, [done](Svc& s, const json& p) { return done(s.set_fact_importance(jint(p, "id"), jstr(p, "level"))); });
    add(methods::knowledge_entity_rename, [done](Svc& s, const json& p) { return done(s.rename_entity(jint(p, "id"), jstr(p, "name"))); });
    const auto groups_of = [](const json& p) { return jstrings(p, "groups"); };
    // Category publications (task 10.2): options, the exact payload preview, its confirmation or cancellation, and the
    // publications made. UI only, never agent tools.
    add(methods::knowledge_publication_options, [](Svc& s, const json&) { return s.publication_options(); });
    add(methods::knowledge_publication_preview, [](Svc& s, const json& p) { return s.preview_publication(p); });
    add(methods::knowledge_publication_confirm, [](Svc& s, const json& p) { return s.confirm_publication(jstr(p, "token")); });
    add(methods::knowledge_publication_cancel, [done](Svc& s, const json& p) { return done(s.cancel_publication(jstr(p, "token"))); });
    add(methods::knowledge_publications, [](Svc& s, const json&) -> Result<json> { return s.publications(); });
    add(methods::knowledge_publication_withdraw, [](Svc& s, const json& p) { return s.withdraw_publication(jstr(p, "publication_id")); });
    add(methods::knowledge_sharing, [](Svc& s, const json&) -> Result<json> { return s.sharing(); });
    add(methods::knowledge_share, [done, groups_of](Svc& s, const json& p) { return done(s.share_item(jint(p, "item_id"), groups_of(p))); });
    add(methods::knowledge_unshare, [done](Svc& s, const json& p) { return done(s.unshare_item(jint(p, "item_id"))); });
    add(methods::knowledge_share_folder, [done, groups_of](Svc& s, const json& p) { return done(s.share_folder(jstr(p, "path"), groups_of(p))); });
    add(methods::knowledge_unshare_folder, [done](Svc& s, const json& p) { return done(s.unshare_folder(jstr(p, "path"))); });
}

namespace {

json people_json(const std::vector<mail::Person>& people) {
    json out = json::array();
    for (const auto& p : people)
        if (!p.address.empty()) out.push_back({{"name", p.name}, {"address", p.address}});
    return out;
}

}  // namespace

std::string mail_written_by(runtime::RunStore& runs, const mail::StoredMessage& m) {
    constexpr long long kWindowMs = 15 * 60 * 1000, kDraftWindowMs = 7 * 86'400'000LL;
    std::set<std::string> recipients, marks;
    for (const auto* list : {&m.to, &m.cc})
        for (const auto& p : *list) {
            recipients.insert(to_lower(trim(p.address)));
            marks.insert(runtime::sent_mail_mark(m.subject, p.address));
        }
    const std::string from = iso8601_utc_ms(m.received_at - kWindowMs).substr(0, 19), to = iso8601_utc_ms(m.received_at + kWindowMs);
    // A draft is sent by the user from Outlook, some time later.
    const std::string drafted = iso8601_utc_ms(m.received_at - kDraftWindowMs).substr(0, 19);
    const auto same = [&](const runtime::OperationRecord& op) {
        const json args = runtime::sent_mail_args(op.args, op.content);
        if (to_lower(trim(jstr(args, "subject"))) != to_lower(trim(m.subject))) return false;
        for (const char* key : {"to", "cc"})
            for (const auto& a : jstrings(args, key))
                if (recipients.count(to_lower(trim(a)))) return true;
        return false;
    };
    std::string found;
    for (const auto& op : runs.operations_of_tool("mail.send", from, to)) {
        if (!same(op)) continue;
        bool approved = false;
        for (const auto& action : runs.actions_of_run(op.run_id)) approved = approved || (action.kind == "approval" && action.call_id == op.call_id);
        if (!approved) return "skowork";  // of two that match, the less reliable one counts
        found = "skowork_approved";
    }
    for (const auto& mark : runs.sent_mail_marks(drafted, to)) {
        if ((!mark.draft && mark.at < from) || std::none_of(mark.marks.begin(), mark.marks.end(), [&](const std::string& x) { return marks.count(x) > 0; })) continue;
        if (!mark.approved) return "skowork";
        found = "skowork_approved";
    }
    if (found.empty())
        for (const auto& op : runs.operations_of_tool("mail.draft", drafted, to))
            if (same(op)) return "skowork_approved";
    return found;
}

bool reply_subject(std::string_view subject) {
    const std::string s = trim(subject);
    size_t n = 0;
    while (n < s.size() && n < 6 && ((s[n] >= 'a' && s[n] <= 'z') || (s[n] >= 'A' && s[n] <= 'Z'))) ++n;
    if (!n) return false;
    if (n < s.size() && s[n] == '[')  // "Re[2]:"
        while (n < s.size() && n < 12 && s[n] != ':') ++n;
    while (n < s.size() && s[n] == ' ') ++n;
    return n < s.size() && s[n] == ':';
}

std::optional<json> knowledge_mail_item(mail::MailStore& store, const std::string& kind, const std::string& id, runtime::RunStore* runs) {
    if (kind == "mail") {
        const auto m = store.message(id);
        if (!m || m->is_draft) return std::nullopt;
        if (m->withheld) return json{{"withheld", true}};
        std::vector<mail::Person> people{m->from};
        people.insert(people.end(), m->to.begin(), m->to.end());
        people.insert(people.end(), m->cc.begin(), m->cc.end());
        std::string body = m->body.empty() ? m->preview : m->body;
        const std::string from = m->from.name.empty() ? m->from.address : m->from.name + " <" + m->from.address + ">";
        const auto folder = store.folder(m->folder_id);
        const std::string where = folder ? to_lower(folder->well_known) : std::string{};
        json origin = {{"sent", where == "sentitems"}, {"junk", where == "junkemail"}};
        if (where == "sentitems" && runs) origin["written_by"] = mail_written_by(*runs, *m);
        // The subject of the user's reply is the other person's text: it must not become the user's own words.
        const bool left_out = where == "sentitems" && reply_subject(m->subject);
        if (left_out) origin["subject_left_out"] = true;
        const std::string subject = left_out ? std::string{} : "\nSubject: " + m->subject;
        return json{{"title", m->subject.empty() ? "(no subject)" : m->subject},
                    {"body", "From: " + from + subject + "\n\n" + body},
                    {"at", m->received_at},
                    {"ref", m->web_link.empty() ? mail_ref(m->id) : m->web_link},
                    {"withheld", false},
                    {"people", people_json(people)},
                    {"origin", std::move(origin)}};
    }
    const auto e = store.event(id);
    if (!e) return std::nullopt;
    if (e->withheld || e->masked) return json{{"withheld", true}};
    std::vector<mail::Person> people{e->organizer};
    for (const auto& a : e->attendees) people.push_back({jstr(a, "name"), jstr(a, "address")});
    return json{{"title", e->subject.empty() ? "(no subject)" : e->subject},
                {"body", e->body},
                {"at", e->start_at},
                {"location", e->location},
                {"ref", e->web_link.empty() ? calendar_ref(e->id) : e->web_link},
                {"withheld", false},
                {"people", people_json(people)},
                {"origin", {{"organizer", e->is_organizer}}}};
}

std::optional<json> knowledge_mail_message(mail::MailStore& store, const std::string& id) {
    const auto m = store.message(id);
    if (!m || m->is_draft) return std::nullopt;
    if (m->withheld) return json{{"withheld", true}};
    const auto person = [](const mail::Person& p) { return json{{"name", p.name}, {"address", p.address}}; };
    json to = json::array(), cc = json::array();
    for (const auto& p : m->to) to.push_back(person(p));
    for (const auto& p : m->cc) cc.push_back(person(p));
    return json{{"subject", m->subject}, {"from", person(m->from)}, {"to", to}, {"cc", cc}, {"at", m->received_at},
                {"body", m->body.empty() ? m->preview : m->body}, {"withheld", false}};
}

std::vector<std::string> knowledge_mail_ids(mail::MailStore& store, const std::string& kind) {
    return kind == "mail" ? store.all_message_ids() : store.event_ids();
}

std::optional<json> knowledge_thread_item(runtime::RunStore& runs, const std::string& thread_id) {
    if (!runs.thread_exists(thread_id)) return std::nullopt;
    long long at = 0;
    for (const auto& r : runs.runs_in_thread(thread_id))
        if (const auto ms = parse_iso8601_ms(r.ended_at.empty() ? r.created_at : r.ended_at)) at = std::max(at, *ms);
    // What started a Run that no user started (a Trigger, a triage event, a Remote task) is not the user's words, and
    // neither is a starting message made of someone else's content (add-knowledge-trust design D1).
    std::set<std::pair<std::string, long long>> not_the_users;  // Run id and event seq
    for (const auto& r : runs.runs_in_thread(thread_id)) {
        const bool automatic = r.unattended || r.origin.kind != runtime::OriginKind::user_message;
        for (const auto& e : runs.events(r.id)) {
            if (e.kind != "message" || jstr(e.payload, "role") != "user") continue;
            const json* p = jobj(e.payload, "provenance");
            if (automatic || (p && !jbool(*p, "trusted", true))) not_the_users.emplace(r.id, e.seq);
            break;
        }
    }
    json messages = json::array();
    // Without the run context the client adds to a Run's first message, titled by the Thread when it has a title
    // (add-common-sense-knowledge-triage design D4).
    std::string title = utf8_truncate(trim(runs.thread_title(thread_id)), 80);
    for (const auto& x : runs.thread_messages(thread_id, {})) {
        const auto& m = x.msg;
        if (m.role != "user" && m.role != "assistant") continue;
        const std::string text = m.role == "user" ? runtime::strip_run_time(m.content) : m.content;
        if (title.empty() && m.role == "user") title = utf8_truncate(trim(text.substr(0, text.find('\n'))), 80);
        messages.push_back({{"role", not_the_users.count({x.run_id, x.seq}) ? "assistant" : m.role}, {"text", text}, {"at", at}});
    }
    return json{{"title", title.empty() ? std::string("Thread") : title}, {"messages", messages}};
}

}  // namespace wb
