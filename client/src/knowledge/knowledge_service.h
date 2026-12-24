// client/knowledge-graph in the host (add-knowledge-graph): Source enablement and exclusions, the connectors (Threads,
// files, mail, calendar, meetings), the background indexer with its embedding, extraction and enrichment steps and their
// daily budgets, hybrid retrieval, the knowledge.* tools, status and control for the settings section, and the forget
// cascade. Everything stays in kg.db; text leaves the laptop only in model requests through client/model-access, and
// (add-knowledge-sharing) the text of the documents, folders and notes the user shares, which goes to
// control-plane/team-knowledge. The Knowledge view's documents, notes, curation, sharing and team search live here too.
#pragma once

#include "base/json.h"
#include "eval/decision_log.h"
#include "base/result.h"
#include "base/time.h"
#include "knowledge/kg_store.h"
#include "knowledge/standing.h"
#include "model/model_client.h"
#include "runtime/tools.h"

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace wb::knowledge {

using wb::PolicyLookup;  // base/json.h

// The knowledge policy (client/knowledge-graph; control-plane keys knowledge.*), read on every use.
struct KnowledgeConfig {
    std::map<std::string, bool> source_policy;  // kind -> policy allows (knowledge.sources.<kind>, default on)
    bool extraction = true;                     // knowledge.extraction
    bool categorization = true;                 // knowledge.categorization (model work also needs extraction)
    bool consistency = true;                    // knowledge.consistency (model work also needs extraction)
    bool directory_enrichment = true;           // knowledge.directory_enrichment
    long long max_file_mb = 25;                 // knowledge.max_file_mb
    long long embedding_daily_tokens = 10'000'000;
    long long extraction_daily_calls = 2000;
    double min_salience = 0.35;  // knowledge.min_salience (add-knowledge-salience design D2): 0.0 to 0.9
    int max_threads = 2;
    std::vector<std::string> exclusions;  // knowledge.exclusions (globs)
    bool save_as_note = true;             // knowledge.save_as_note (add-save-as-note design D5)
    std::vector<std::string> internal_domains;  // knowledge.internal_domains (add-knowledge-trust design D1)

    static KnowledgeConfig from(const PolicyLookup& policy);
};

struct KnowledgeEnv {
    const Clock* clock = nullptr;
    PolicyLookup policy;
    // The index worker (design D7): index.read and index.chunk. Tests answer in process with index_request().
    std::function<Result<json>(const std::string& method, const json& params)> index;
    // Document Text Extraction of client/core-tools (docx, xlsx, pptx, pdf) from the file's bytes.
    std::function<Result<std::string>(const std::string& kind, const std::string& bytes)> extract_document;
    // Model roles through client/model-access: embed, rerank and the small chat role.
    std::function<model::ModelResult<model::EmbedResult>(const std::vector<std::string>&, const model::RequestContext&)> embed;
    std::function<model::ModelResult<std::vector<double>>(const std::string&, const std::vector<std::string>&, const model::RequestContext&)> rerank;
    std::function<model::ModelResult<model::ChatResponse>(const model::ChatRequest&)> chat;
    // Microsoft Graph user directory through the mail-calendar connection: {displayName, department, jobTitle,
    // manager: {displayName, mail}}. Errors: not_found, offline, not_connected.
    std::function<Result<json>(const std::string& upn)> directory;
    // policy.filesystem read rules allow the path.
    std::function<bool(const std::string& path)> read_permitted;
    // The mail-calendar local copy: an item as the connector indexes it, or nullopt when it is gone or excluded
    // ({title, body, at, ref, withheld, people: [{name, address}]}), and the ids it holds. kind: mail | calendar.
    // An optional "origin" object says what only the Source knows (add-knowledge-trust design D1): {sent, junk,
    // written_by, organizer, speakers: [{name, address, mine}]}. It is not part of the item's version.
    std::function<std::optional<json>(const std::string& kind, const std::string& id)> mail_item;
    std::function<std::vector<std::string>(const std::string& kind)> mail_ids;
    // Save as note (add-save-as-note): a mail message with its header ({subject, from: {name, address}, to, cc, at,
    // body, withheld}), and a Chat from the messaging cache ({chat: {name, kind, members}, messages: [...]}, oldest
    // first). nullopt when it is gone.
    std::function<std::optional<json>(const std::string& id)> mail_message;
    std::function<std::optional<json>(const std::string& chat)> messaging_chat;
    // Thread data of client/agent-runtime: {title, messages: [{role, text, at}]}, and the Threads to backfill.
    std::function<std::optional<json>(const std::string& thread_id)> thread;
    std::function<std::vector<std::string>()> thread_ids;
    // The signed-in user (name, email): knowledge.remember stores facts about them, and their domain marks internal people.
    std::function<std::pair<std::string, std::string>()> user;
    // Other names of the signed-in user, such as the account principal (add-common-sense-knowledge-triage design D5).
    std::function<std::vector<std::string>()> user_names;
    // The ids and titles of the user's Local Apps (add-common-sense-knowledge-triage design D6).
    std::function<std::vector<std::string>()> local_apps;
    // Background work is deferred (pause, battery saver, presentation; client/desktop-host).
    std::function<bool()> deferred;
    std::function<void()> changed;  // status changed (settings section)
    // control-plane/team-knowledge through the control plane client (add-knowledge-sharing): (method, path, body) -> the
    // JSON answer. Error codes: offline when the control plane is not connected, else the server's code
    // (GROUP_NOT_PERMITTED, TOO_LARGE, QUOTA_EXCEEDED) or http_<status>. Unset: no sharing and no team search.
    std::function<Result<json>(const std::string& method, const std::string& path, const json& body)> team;
    // Category publications of control-plane/team-knowledge (task 10.2): the same connection, sending `body` exactly as
    // given (no re-serialization) with the publication schema version header the server advertises (1). Errors as for
    // team. Unset: publication is unavailable and ordinary item sharing is unaffected.
    std::function<Result<json>(const std::string& method, const std::string& path, const std::string& body)> publication;
    // Refuse to re-upload an item while an earlier withdrawal for this account is pending.
    std::function<Result<bool>(const std::string& remote_id)> pending_item_withdrawal;
    // Sends the item removals Delete all left pending for the signed-in account (client/local-storage Pending Shared
    // Data Removal), using `remove`, which succeeds only when the server confirms the removal or the item's absence.
    std::function<void(const std::function<Status(const std::string& remote_id)>& remove)> retry_withdrawals;
    bool background = true;         // tests drive step() themselves
    long long sweep_interval_ms = 60'000;  // files rescan and reconciliation
    // The user decision log (client/evaluation); null: fact decisions are not logged.
    eval::DecisionLog* decisions = nullptr;
    // A quality counter of knowledge went up (client/telemetry Quality Counters); empty: not counted.
    std::function<void(const std::string& counter, long long n)> quality;
};

// The category and history filter the knowledge tools and the Knowledge view share (client/knowledge-graph Retrieval
// Respects Knowledge State).
struct KnowledgeFilter {
    std::optional<long long> category;  // a category id; 0 is Uncategorized
    bool history = false;               // also return facts that are no longer current, labeled
};

struct SearchOptions {
    int limit = 8;
    std::vector<std::string> sources;  // empty: all
    std::string run_id, thread_id;
    std::shared_ptr<CancelToken> cancel;
    bool team = false;  // also search control-plane/team-knowledge (knowledge.search and the Knowledge view)
    // Only passages that support current facts of this category (0: a fact without a category, or no fact). Team
    // knowledge has no local categories and is not searched then.
    std::optional<long long> category;
};

struct Passage {
    long long chunk_id = 0, item_id = 0;
    std::string source, title, ref, heading, text;
    long long date = 0;  // unix ms
    double score = 0;
    // A team passage (source "team"): the owner, the Groups it is shared with, and its id in team knowledge.
    std::string owner, team_item;
    std::vector<std::string> groups;
    // The most important fact extracted from the passage, as one sentence (add-knowledge-salience); may be empty.
    std::string statement;
    // add-knowledge-trust design D7: origin, Standing with its reasons, the author as results name them, and the claims
    // of the passage that are set aside.
    Assessment trust = {};
    std::string author = {};
    std::vector<std::string> set_aside = {};
};

struct SearchResult {
    std::vector<Passage> passages;
    std::vector<FactRow> facts;
    bool semantic = false;  // the query embedding was available
    bool reranked = false;
    bool team_searched = false;
    std::string team_note;  // why team knowledge was not searched
    bool file_source_problem = false;  // selected file knowledge may not reflect the current files
};

// A Save as note draft within the note size limit (add-save-as-note design D2): cut at a character boundary, with a
// closing line saying it was shortened.
std::string fit_note_text(std::string text, size_t title_bytes, size_t limit);

class KnowledgeService {
public:
    KnowledgeService(KnowledgeEnv env, std::unique_ptr<KgStore> store);
    ~KnowledgeService();
    KnowledgeService(const KnowledgeService&) = delete;
    KnowledgeService& operator=(const KnowledgeService&) = delete;

    void start();
    void stop();
    void policy_changed();

    // ---- Connectors ----
    // A Run finished in the Thread (the threads Source).
    void thread_finished(const std::string& thread_id);
    Status thread_forgotten(const std::string& thread_id);
    // A mail-calendar event: mail.received, mail.updated, mail.deleted, event.created, event.updated, event.cancelled.
    void mail_event(const std::string& kind, const std::string& id);
    // A Teams conversation day changed or left the local Teams copy (Teams Chat Source; id "<conversation>|<YYYY-MM-DD>").
    void teams_item(const std::string& id, bool removed);
    // The meetings connector (client/meeting-capture): a finished transcript, indexed in the meetings Source.
    void meeting_transcript(const std::string& meeting_id, const std::string& title, long long start_ms,
                            const std::vector<Turn>& turns, const std::string& ref);
    void meeting_removed(const std::string& meeting_id);

    // One round of background work: queued items, the periodic sweep, then one embedding, extraction and enrichment
    // batch. Returns whether anything was done. The background thread calls it; tests call it directly.
    bool step();
    // The one-time cleanup when the triage rules change (add-common-sense-knowledge-triage design D3, D5): merges "Me"
    // and the user's names into the user's Person, then removes rejected facts. Returns the facts removed, -1 when the
    // stored rules are current. step() runs it once per process; tests call it directly.
    Result<int> apply_triage_cleanup();
    // The host's background gate changed (deferral lifted, pause ended): look for work now instead of at the next poll.
    void wake();
    // step() until nothing is left to do (tests), at most `max_rounds`.
    void run_until_idle(int max_rounds = 1000);
    void sweep_now();

    // ---- Retrieval ----
    SearchResult search(const std::string& query, const SearchOptions& opt);
    // Apply the same current Source and exclusion checks to graph and reader results.
    bool item_visible(const ItemRow& item);
    bool chunk_visible(long long chunk_id);
    bool relation_visible(const RelationRow& relation);
    bool fact_visible(const FactRow& fact);
    bool entity_visible(long long entity_id);
    // `cursor`, when given, is where to start and, on return, where to continue (nullopt: no more).
    std::vector<EntityRow> visible_entities(const std::string& query, int limit, std::optional<EntityCursor>* cursor = nullptr);
    std::vector<std::string> visible_entity_aliases(const EntityRow& entity);
    // ---- The knowledge state filter (Retrieval Respects Knowledge State) ----
    // {category, history} of a tool call or Knowledge view request; an unknown category is not_found.
    Result<KnowledgeFilter> knowledge_filter(const json& params);
    // The relation as current knowledge: its state (current | disputed), accepted categories, the excerpts of permitted
    // current revisions it cites and the other side of each unresolved review. Null when the relation is not permitted,
    // not current knowledge (rejected, superseded, unsupported) or outside the filter's category.
    json current_relation(const RelationRow& relation, const KnowledgeFilter& filter);
    // Facts about the entity that are no longer current knowledge, labeled with their state and cited with the
    // retained excerpts and revision numbers of permitted items (an explicit history request).
    json fact_history(long long entity_id, const KnowledgeFilter& filter, int limit);
    // ---- Standing Of Knowledge (add-knowledge-trust design D3) ----
    // The Standing of a claim from every relation that makes it and whose Source the user may read, and of its
    // unresolved disagreements. `author` is set to the author of the support the Standing rests on.
    Assessment relation_standing(const RelationRow& relation, std::string* author = nullptr, bool with_disputes = true);
    // A passage with its origin, author, Standing and set-aside claims, as search returns it.
    Passage passage_standing(const ChunkRow& chunk, const ItemRow& item);
    // The Standing of a fact the user stated: strong; "check" is set when it cannot be right.
    static json user_fact_standing(const FactRow& fact);
    // Origin, author, Standing and reasons as results show them: {origin, author, standing, standing_reasons}.
    static json standing_json(const Assessment& a, const std::string& author);
    // Whether an address is inside the organization, and the origin of an item's text by its Source metadata.
    bool internal(std::string_view address) const;
    // The correction of stored origins is complete (Standing Of Existing Knowledge).
    bool origins_current();
    // The categories a filter can name: [{id, name}], then Uncategorized.
    json categories();

    // ---- Categories (Inspectable Category Assignment) ----
    // Category records organize local knowledge only: none of these changes a publication or deletes knowledge.
    Result<long long> create_category(const std::string& name);
    Status rename_category(long long id, const std::string& name);
    Status delete_category(long long id);
    Status merge_categories(long long from, long long into);
    // A locked choice of the user for one fact: decision manual (assign) or rejected; automatic analysis never
    // overwrites it until reset_category removes it.
    Status decide_category(long long fact_id, long long category_id, const std::string& decision);
    Status reset_category(long long fact_id, long long category_id);
    // The fact's assignments: [{category_id, name, decision, reason, excerpt?}]; an automatic one says why with the
    // excerpt it cites while that passage is permitted. not_found when the fact is not current, permitted knowledge.
    Result<json> fact_categories(long long fact_id);
    // The fact reader: {fact_id, text, subject, predicate, object, dates, state, categories, citations, disputes}; the
    // citations include retained excerpts, so a fact that lost its support is still explained.
    Result<json> fact_detail(long long fact_id);

    // ---- Review (Possible Inconsistency Review, User Resolution Of Inconsistencies) ----
    // {generation, consistency {policy, active, pending}, items: [{review_id, kind, state, explanation, decision,
    // reason, left, right}]}: unresolved reviews first, then decided ones; each side is the fact with its dates, scope
    // and the reviewed excerpt while its Source is permitted. A review whose fact is no longer permitted knowledge,
    // or whose recheck found no disagreement, is left out.
    json reviews(int limit);
    // The same in pages (Review section): `next` {rank, id} when more may follow; at most 5,000 are scanned per page.
    json reviews_page(int limit, int after_rank, long long after_id);
    // One review as the list shows it, with the generation to decide it at; not found when it is not shown.
    Result<json> review(long long review_id);
    // Automatic category assignments to review (Review section): [{fact_id, fact, state, category_id, name, reason,
    // excerpt}], newest fact first, for facts the user may read; `next` {fact_id, category_id}.
    json category_suggestions(long long before_fact, long long after_category, int limit);
    // Suggested new category names (Review section): {categorization, items: [{id, name, reason, facts: [{fact_id,
    // fact, state, excerpt}]}], next?}, newest first, each with the facts the user may read now (none while
    // categorization is off); `next` is the id to continue before.
    json suggested_category_names(long long before, int limit);
    // Accept a suggested name, optionally renamed: {category_id, assigned, skipped}. Refused while categorization is off.
    Result<json> accept_category_name(long long id, const std::string& name);
    Status rename_category_name(long long id, const std::string& name);
    // Dismiss a suggested name: it is not suggested again for these facts.
    Status dismiss_category_name(long long id);
    // Current knowledge in pages (Knowledge section): all facts, a category's, or Uncategorized ones (category 0),
    // newest first, each with its state and categories; `next` is the id to continue before.
    // `low_importance`: only facts the user marked unimportant or that were rated below policy.knowledge.min_salience,
    // which current answers leave out (add-knowledge-salience Low importance filter, design D6, D7).
    json facts_page(std::optional<long long> category, long long before, int limit, bool low_importance = false);
    // The user's decision on a review: keep_both, prefer_left or prefer_right (with a reason) or defer. It is tied to
    // the two excerpts shown and refused (stale) when knowledge changed since `generation` or the review needs a recheck.
    Status decide_review(long long review_id, const std::string& decision, const std::string& reason, long long generation);
    Status reopen_review(long long review_id, long long generation);
    // Earlier decisions with the excerpts they were based on: [{decision, reason, decided_at, left, right}].
    Result<json> review_history(long long review_id);

    // ---- Impact previews (Knowledge Impact Preview, Revision-Safe Impact Confirmation; task 8.3) ----
    // A preview of an explicit operation, before anything changes: importing or updating a file as a document, adding
    // an exclusion, or forgetting an item. Returns {token, operation, target, generation, expires_at, complete: false,
    // pending: [...], passages {...}, facts {...}, categories, reviews, shares, items}; entries are read with
    // preview_page. The import's passages are kept (encrypted) under the token until it is confirmed or cancelled.
    Result<json> preview_import(const std::string& path);
    Result<json> preview_exclusion(const std::string& kind, const std::string& value);
    Result<json> preview_forget(long long item_id);
    // A page of a preview's affected facts or passages: {kind, offset, total, entries: [...]}.
    Result<json> preview_page(const std::string& token, const std::string& kind, int offset, int limit);
    // An import preview's analysis (task 8.8): {state, reason?, pending, counts {add, corroborate, dispute}, offset, total,
    // entries}; the entries are the facts the new passages would add or corroborate, then the facts they would dispute,
    // each with its evidence. State: analyzing, waiting (reason budget), failed (reason), off, too_large or done.
    Result<json> preview_analysis(const std::string& token, int offset, int limit);
    // Commits the reviewed operation, only as reviewed: the file must still have the reviewed content, the policy
    // must be unchanged, and when knowledge changed the effects must be unchanged; otherwise stale (preview again).
    // A preview is never complete (extraction, consistency and publication effects follow), so `accept_incomplete`
    // must be set. Returns {done: true}.
    Result<json> confirm_preview(const std::string& token, bool accept_incomplete);
    // Discards the preview and its kept passages.
    Status cancel_preview(const std::string& token);
    // Source change reports (task 8.4): newest first, of items the user may read now; efore_id pages, item_id 0 lists all.
    json change_reports(long long before_id, int limit, long long item_id = 0);
    // One report with its facts, those left without support first.
    Result<json> change_report(long long id, int offset, int limit);

    // ---- Tools ----
    std::vector<runtime::ToolDef> tools();

    // ---- Status and control (Knowledge sources settings section) ----
    json status();
    Status set_source_enabled(const std::string& kind, bool enabled);
    Status set_source_paused(const std::string& kind, bool paused);
    Status reindex(const std::string& kind);
    Status forget_source(const std::string& kind);
    Status forget_item(long long item_id);
    Status forget_entity(long long entity_id);
    Status merge_entities(long long from, long long into);
    Result<long long> split_entity(long long id, const std::string& alias);
    Status add_folder(const std::string& path);
    Status remove_folder(const std::string& path);
    Status add_exclusion(const std::string& kind, const std::string& value);
    Status remove_exclusion(const std::string& kind, const std::string& value);
    json entities(const std::string& query, int limit);
    // The same in pages: {entities, next} where next {score, name, id} continues the list.
    json entities_page(const std::string& query, int limit, const json& after);
    // Indexed items by title or reference, for forgetting one: [{id, source, title, ref}].
    json items(const std::string& query, int limit);
    json entity_profile(long long id, const KnowledgeFilter& filter = {});
    // Forget everything (client/local-storage: forget all).
    Status forget_all();
    // Stops new item uploads and withdraws existing shares before a whole-profile wipe.
    Status prepare_delete_all();
    Result<std::vector<std::string>> freeze_for_delete_all();
    // Whole-profile Delete all: freezes uploads, removes what the server confirms now, and returns the remote ids
    // whose removal is still pending (offline, or not proven absent) for the caller to stage in the outbox.
    Result<std::vector<std::string>> withdraw_for_delete_all();
    void cancel_delete_all();

    // ---- Knowledge view (add-knowledge-sharing) ----
    // Single documents of the files Source.
    Status add_document(const std::string& path);
    Status remove_document(const std::string& path);
    // Notes: saving queues the note for indexing; returns its id. A new note takes `origin` ({kind: mail | chat, ref,
    // title}, from a draft); an edited note keeps its own.
    Result<long long> save_note(long long id, const std::string& title, const std::string& text, const json& origin = nullptr);
    // Save as note (add-save-as-note design D1, D2): {title, text, origin} for the editor; nothing is stored. Refused
    // with not_permitted while knowledge.save_as_note is off. period: day | week | all.
    Result<json> draft_from_mail(long long item_id);
    Result<json> draft_from_chat(const std::string& chat, const std::string& period);
    Status delete_note(long long id);
    json notes();
    json note(long long id);
    // Items of a Source with title, date, size, indexing and sharing state: [{id, source, title, ref, date, size,
    // pending, shared}]. The notes Source lists every note, indexed or not (note_id).
    json browse(const std::string& source, const std::string& query, int limit);
    // The number of items of every Source for the Source tabs ({source: n}); notes count every note.
    json source_counts();
    // An item with its indexed text, entities, facts and sharing state.
    // Facts are filtered by the same state filter and the filter's category.
    json item_detail(long long id, const KnowledgeFilter& filter = {});
    // Curation (Knowledge Curation, design D5): kind relation (an extracted fact) or user (a user-stated fact).
    Status edit_fact(const std::string& kind, long long id, const std::string& text);
    Status delete_fact(const std::string& kind, long long id);
    // The user's importance of a stored relation (add-knowledge-salience design D6): level high, normal or low. It is
    // kept by the relation's names, survives re-extraction and does not delete the fact.
    Status set_fact_importance(long long relation_id, const std::string& level);
    Status rename_entity(long long id, const std::string& name);

    // ---- Sharing (Sharing Knowledge Items, design D1, D3) ----
    // {enabled, policy_groups, permitted_groups, connected, items: [...], rules: [...]}
    // ---- Category publications (Category Publication Eligibility and Preview; task 10.2) ----
    // Whether publishing is possible now and to whom: {available, reason (policy | unavailable | offline |
    // unsupported), groups, company, derived_sources, categories}. Asks the server for its capabilities and the
    // Groups it permits.
    Result<json> publication_options();
    // The exact payload publishing would upload for {categories, groups, title, exclude (fact ids)}: eligible entries,
    // exclusions with reasons, copied-origin notices and the serialized payload, saved as a short-lived preview whose
    // token confirm_publication takes; cancel_publication deletes it. With publication_id, the next version of that
    // publication (task 10.3): its categories, Groups and title unless given, entries still published kept with their
    // ids (change "kept") and new ones marked "new"; refused while earlier withdrawals from it are unacknowledged or
    // after an administrator removed it.
    Result<json> preview_publication(const json& request);
    // Uploads the previewed payload byte for byte, unless knowledge or the sharing policy changed since (stale).
    Result<json> confirm_publication(const std::string& token);
    Status cancel_publication(const std::string& token);
    // The owner's publications with their pending differences: {publications: [{publication_id, title, groups,
    // categories, revision, published_at, state, removal, error, entries, withdrawing: [{entry_id, reason, text}],
    // new}]}; new counts the eligible facts of its categories that are not published (they wait for review).
    json publications();
    // Withdraws a whole publication: queued at once, sent now when possible ({state, pending}).
    Result<json> withdraw_publication(const std::string& id);
    // Queues the withdrawal of every published entry that would not be published the same way now (forgotten,
    // excluded, no longer in its categories, disputed, unsupported, changed, Source kind no longer permitted). Reads
    // the store only: never waits for a model or the extraction budget. Whether anything was queued.
    bool review_publications(bool always = true);
    // Sends queued withdrawals (only those of `only` when given), whole publications first, each retried with its own
    // operation id; lists the server's publications when `list`. Whether none of them remains queued.
    bool sync_publications(bool list, const std::string& only = {});
    json sharing();
    Status share_item(long long item_id, const std::vector<std::string>& groups);
    Status unshare_item(long long item_id);
    Status share_folder(const std::string& folder, const std::vector<std::string>& groups);
    Status unshare_folder(const std::string& folder);
    // Keeps shared items current: lists them on the server when `list` (start and every policy refresh, design D2),
    // re-publishes changed items, unshares deleted or excluded ones and publishes the files of share rules.
    void sync_sharing(bool list);

    [[nodiscard]] KgStore& store() { return *store_; }
    [[nodiscard]] KnowledgeConfig config() const { return KnowledgeConfig::from(env_.policy); }
    // Whether the Source may ingest now: policy, the user's switch and pause.
    [[nodiscard]] bool source_active(const std::string& kind);
    [[nodiscard]] std::string today() const;
    // The Person entity of the signed-in user (knowledge.remember about the user).
    long long user_entity();

private:
    // client/evaluation User Decision Log: a decision on a fact, logged after kg.db stored it (design D8).
    void log_fact_decision(const std::string& kind, const std::string& fact_kind, long long id, const std::string& item_ref,
                           const json& before, const json& after);
    struct Task {
        std::string op;  // upsert | remove
        std::string source, id;
        int priority = 2;
        json data;  // meetings: the transcript
    };
    void enqueue(Task t);
    bool excluded_path(const std::string& path, const KnowledgeConfig& cfg);
    bool excluded_item(const std::string& source, const std::string& id);
    Status apply_exclusions();
    bool process_task(const Task& t);
    void index_thread(const std::string& id, int priority);
    void index_mail(const std::string& kind, const std::string& id, int priority);
    void index_file(const std::string& path, int priority);
    void file_error(const std::string& path, const std::string& error, long long updated = 0);
    void index_meeting(const Task& t);
    std::optional<long long> put_eligible(const ItemInput& in, const std::function<void(long long)>& written_hook = {});
    void index_note(const std::string& id, int priority);
    json origin_json(const NoteRow& n);
    void scan_files();
    void search_team(const std::string& query, const SearchOptions& opt, SearchResult& out);
    std::vector<std::string> sharing_policy();
    std::vector<std::string> permitted_groups();
    std::vector<std::string> derived_sources_policy();  // knowledge.sharing.derived_sources (default files, notes)
    struct Eligibility;
    // checked: a fact not yet compared for inconsistencies is ineligible (pending); a published one is reviewed without.
    const Eligibility& publication_eligibility(long long fact_id, const std::set<std::string>& permitted, std::map<long long, Eligibility>& memo,
                                               int depth, bool checked = true);
    void refresh_publications(const json& mine);  // the server's states and revisions of the owner's publications
    // Withdraws every publication before Delete all; an error when one could not be withdrawn.
    Status withdraw_publications_for_delete_all();
    std::mutex publication_mx_;  // one withdrawal pass at a time
    long long reviewed_generation_ = -1;  // the knowledge generation published entries were last reviewed at
    // The text published for a shareable item: a note's text, or a file's (extracted) text.
    Result<std::string> share_text(const std::string& source, const std::string& ext_id);
    Status publish(ShareRow row, const ItemRow& item);
    bool unpublish(const ShareRow& row);  // false: not reachable, retried later
    void reconcile();
    bool embed_step();
    bool extract_step();
    // Automatic categorization (design D7): one bounded batch of unchecked facts against the existing categories.
    // A file read for indexing or for a preview: the item to write, or why not (skip: not indexable, recorded as
    // skipped; error: cannot be read now), or unchanged when `skip_unchanged` and the stored revision has this content.
    struct FileRead {
        std::optional<ItemInput> input;
        std::string skip, error;
        bool unchanged = false;
    };
    FileRead read_file_item(const std::string& path, int priority, bool skip_unchanged);
    // Removes indexed knowledge of excluded items; the caller holds share_mx_.
    Status apply_exclusions_locked();
    // The policy a preview of the operation was made under; a confirmation needs the same.
    std::string preview_policy(const std::string& operation, const json& target);
    json exclusion_items(const std::string& kind, const std::string& value);
    bool files_importable(const std::string& path);
    json described_fact(long long fact_id);
    Result<json> confirm_preview_checked(const std::string& token, bool accept_incomplete);
    // Computes a preview of the operation now (task 8.3): {summary, entries, generation}.
    struct ComputedPreview {
        json summary;
        std::vector<PreviewEntry> entries;
        long long generation = 0;
    };
    Result<ComputedPreview> compute_preview(const std::string& operation, const json& target, const std::optional<ItemInput>& input);
    bool categorize_step();
    // Possible inconsistency review (design D7): unchecked facts against bounded related facts.
    bool consistency_step();
    // Analyzes the new passages of one import preview (task 8.8); its findings are recorded only when it is confirmed.
    bool preview_analysis_step();
    // At confirmation, inside the write that imported the item: the previewed findings and disputes are recorded for
    // the passages that are still the analyzed ones, instead of asking the model again.
    void apply_preview_analysis(const json& analysis, long long item_id, const ItemInput& in);
    bool enrich_step();
    // Returns the passages one of whose findings took its date from the item.
    std::vector<long long> store_extraction(const std::vector<ChunkRow>& batch, const Extraction& x);
    // The Source context of each passage of a batch (add-knowledge-salience design D1), from its item.
    std::vector<SourceContext> passage_contexts(const std::vector<ChunkRow>& batch);
    // The Source context of a mail, calendar or Teams item, and of a note (add-knowledge-trust design D1).
    SourceContext mail_context(const std::string& kind, const json& item, const std::string& previous = {});
    SourceContext note_context(const NoteRow& note);
    // Corrects stored contexts without a model call (design D13): one page of one Source; false when complete.
    bool refresh_contexts_step();
    std::string context_version();
    // Background rating of existing facts (design D7): one bounded batch, within the scoring share of the budget.
    bool score_step();
    // The signed-in user as knowledge names them (add-common-sense-knowledge-triage design D5): the Person name to store,
    // the address, and the normalised names that mean the user (display name, address, its local part, principal).
    struct UserIdentity {
        std::string name, email;
        std::set<std::string> keys;
    };
    UserIdentity user_identity() const;
    // Merges Person entities named "Me" or with one of the user's names into the user's Person (design D5).
    int merge_user_entities();
    // Duplicate entity resolution (design D7): one bounded, model-confirmed batch within the rating share.
    bool resolve_step();
    // Retrieval weights (design D5) applied to ranked passages; `candidates` keep their order when no weight applies.
    void apply_salience_weights(std::vector<Passage>& candidates);
    void notify();
    [[nodiscard]] bool deferred() const;
    void loop();
    long long now_ms() const { return env_.clock->unix_millis(); }

    KnowledgeEnv env_;
    std::unique_ptr<KgStore> store_;
    std::mutex mx_;
    std::deque<Task> tasks_;
    std::string file_recheck_scanned_;
    int file_scans_running_ = 0;
    long long last_sweep_ = 0;
    bool swept_once_ = false;
    bool list_shares_ = true;  // list the shared items at the next sweep (start, policy refresh)
    std::mutex share_mx_;      // one sharing pass at a time
    std::atomic<bool> deleting_all_{false};
    std::mutex file_status_mx_;
    std::string file_scan_error_;  // retained until the next complete file scan
    std::map<std::string, std::string> file_errors_;  // retained until this file succeeds or is no longer selected
    long long embed_retry_at_ = 0, extract_retry_at_ = 0, enrich_retry_at_ = 0;
    int extract_failures_ = 0;
    std::atomic<bool> extraction_delayed_{false};
    struct DeferredExtraction { long long item_id = 0, retry_at = 0; int failures = 0; std::string text; };
    std::mutex extraction_deferred_mx_;
    std::map<long long, DeferredExtraction> extraction_deferred_;
    bool isolate_extraction_ = false;
    bool triage_rules_applied_ = false;  // the one-time triage cleanup was checked in this process (worker thread only)
    int isolated_extract_failures_ = 0;
    std::string last_embed_error_, last_extract_error_, last_categorize_error_;
    long long categorize_retry_at_ = 0;
    int categorize_failures_ = 0;
    int categorize_single_left_ = 0;            // a batch was refused: analyze this many facts one at a time
    std::set<long long> category_skip_;         // facts without a permitted passage now; retried after a policy change
    std::atomic<bool> category_skip_reset_{false};
    long long category_skip_since_ = 0;
    std::string last_consistency_error_;
    long long consistency_retry_at_ = 0;
    int consistency_failures_ = 0;
    int consistency_single_left_ = 0;           // a batch was refused: check this many facts one at a time
    std::set<long long> consistency_skip_;      // facts without a permitted passage now; retried after a policy change
    std::atomic<bool> consistency_skip_reset_{false};
    long long consistency_skip_since_ = 0;

    std::thread thread_;
    std::map<std::string, long long> incomplete_checked_;  // by Source: when an incomplete correction was last looked at
    const std::chrono::steady_clock::time_point started_at_ = std::chrono::steady_clock::now();
    std::condition_variable wake_;
    bool wake_now_ = false;
    std::atomic<bool> stop_{false};
};

}  // namespace wb::knowledge
