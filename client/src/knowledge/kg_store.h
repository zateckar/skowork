// kg.db, the knowledge store in the data root (client/knowledge-graph Local-Only Knowledge Store; add-knowledge-graph
// design D1): Sources, items, chunks with an FTS5 index, binary and int8 vectors, the embedding and extraction queues,
// entities with aliases, relations, mentions and user-stated facts, and the daily budgets. One encrypted file with its
// own key; every derived row hangs off its item or entity, so deleting those cascades. add-knowledge-sharing adds single
// documents, notes, fact tombstones, and the shared items with their share rules.
#pragma once

#include "base/json.h"
#include "base/result.h"
#include "base/time.h"
#include "knowledge/analysis.h"
#include "knowledge/core.h"
#include "knowledge/reconcile.h"
#include "storage/database.h"

#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace wb::knowledge {

const std::vector<Migration>& kg_migrations();

// Register the connection-local capability before a knowledge migration runs. The guard SQL is installed only
// alongside the versioned evidence schema; until then it can be exercised on an isolated copied database.
Status register_kg_writer(Database& db);
std::string kg_writer_barrier_sql();
// Versioned evidence migration (design D6), the last of kg_migrations(). It also installs the writer barrier, so a
// client from before it can no longer write the database.
std::string kg_evidence_migration_sql();
// The schema version the evidence migration installs.
inline constexpr int kKgEvidenceSchemaVersion = 6;
// Durable automatic-categorization progress (task 8.1).
inline constexpr int kKgCategoryChecksSchemaVersion = 7;
// Durable consistency-analysis progress, inconsistency kinds and cleared rechecks (task 8.2).
inline constexpr int kKgConsistencySchemaVersion = 8;
// Revision-bound operation previews with paged entries (task 8.3).
inline constexpr int kKgPreviewSchemaVersion = 9;
// Durable Source change reports (task 8.4).
inline constexpr int kKgChangeReportSchemaVersion = 10;
// Suggested category names and their dismissals (task 8.6).
inline constexpr int kKgCategoryNamesSchemaVersion = 11;
// The analysis of an import preview (task 8.8).
inline constexpr int kKgPreviewAnalysisSchemaVersion = 12;
// Local records of category publications (task 10.2).
inline constexpr int kKgPublicationSchemaVersion = 13;
// Their withdrawal outbox (task 10.3).
inline constexpr int kKgPublicationWithdrawalSchemaVersion = 14;
// Salience, durability and statements of relations, the user's importance marks, and the Source
// context of items (add-knowledge-salience migration plan).
inline constexpr int kKgSalienceSchemaVersion = 15;
// The validity of relations (add-knowledge-trust design D2, D13).
inline constexpr int kKgValiditySchemaVersion = 16;
inline constexpr int kKgSchemaVersion = kKgValiditySchemaVersion;
// Open suggested category names, and facts in one, at most.
inline constexpr int kMaxCategoryNameSuggestions = 20;
inline constexpr int kMaxCategoryNameFacts = 50;
// The longest chain of facts a derivation may form through required facts; the evidence schema enforces it.
inline constexpr int kMaxDerivationDepth = 32;
// Superseded revisions of an item whose excerpts are kept as history beside the current one.
inline constexpr int kRetainedSupersededRevisions = 4;
// Hidden items: the new passages of a large change before it is switched to current, and passages a switch or
// forget replaced, until they are deleted in steps. Neither is a Source; readers exclude them.
inline constexpr const char* kStagedSource = "~staged";
inline constexpr const char* kRetiredSource = "~retired";
Result<std::unique_ptr<Database>> open_kg_database(const std::filesystem::path& file, const db_key& key, MigrationOutcome& outcome);

// The Source kinds (client/knowledge-graph Source Enablement).
const std::vector<std::string>& source_kinds();

struct SourceState {
    std::string kind;
    bool user_enabled = true;
    bool paused = false;
    long long last_update = 0;  // unix ms
    std::string last_error;
};

struct CategoryRow {
    long long id = 0;
    std::string name;
};

struct CategoryAssignment {
    long long fact_id = 0, category_id = 0, evidence_id = 0;
    std::string decision, reason;
    std::string category_name;  // the category's display name
    long long chunk_id = 0;     // the passage of an automatic assignment's excerpt (0 when it is gone)
    std::string excerpt;        // why an automatic assignment was made: the exact words the model cited
};

// A suggested new category name (task 8.6) and the facts it would hold, each with the excerpt it rests on.
struct CategoryNameFactRow {
    long long fact_id = 0, evidence_id = 0;
    long long chunk_id = 0;  // the excerpt's passage
    std::string excerpt;
};

struct CategoryNameSuggestion {
    long long id = 0;
    std::string name, reason;
    std::vector<CategoryNameFactRow> facts;
};

// What accepting a suggested name did: the category, and the facts assigned or left out (no longer current,
// permitted knowledge with that excerpt, or with a manual or rejected choice for the category).
struct AcceptedCategoryName {
    long long category_id = 0;
    int assigned = 0, skipped = 0;
};

struct ConflictRow {
    long long id = 0, left_fact = 0, right_fact = 0, left_evidence = 0, right_evidence = 0;
    std::string explanation, state, decision, decision_reason;
    std::string kind = "conflict";  // conflict | uncertain_entity
    // needs_recheck only: both facts were compared again and the disagreement was not found; it no longer disputes them.
    bool cleared = false;
};

struct ConflictDecision {
    long long left_evidence = 0, right_evidence = 0, decided_at = 0;
    std::string decision, reason;
};

struct KnowledgeImpactPreview {
    long long generation = 0;
    bool complete = false;  // Extraction, conflict checks and publication differences are not included yet.
    std::vector<FactImpact> facts;
    // preview_passage_changes only: the excerpts withdrawn, and the automatic category assignments and undecided or
    // decided reviews that rest on them (they are removed or need a recheck).
    long long evidence = 0, automatic_categories = 0, reviews = 0;
};

// One passage of an item change: its position in the new content (-1 for a removed passage), the stored passage it
// keeps or removes (0 for a new one), and its effect: added, kept, redated (findings extracted again with the new
// date), rechecked (kept, findings extracted again) or removed.
struct PassageChange {
    int position = -1;
    long long chunk_id = 0;
    std::string effect, heading, text;
};

struct ItemChangePlan {
    std::string previous_hash;  // empty for a new item
    std::vector<PassageChange> passages;
    std::vector<long long> removed, redated, rechecked;
};

// A stored operation preview (task 8.3). `target`, `summary` and an import's `content` are JSON text.
struct OperationPreview {
    std::string token, operation, target, content, content_hash, policy, summary;
    std::string analysis;  // an import's analysis (task 8.8), JSON text; empty until it starts
    long long generation = 0, created_at = 0, expires_at = 0;
};

// One paged entry of a preview: a fact (ref: fact id, with its independent supports before and after) or a passage
// (ref: position in the new content, or the removed passage's id).
struct PreviewEntry {
    std::string kind, effect;
    long long ref = 0;
    int before = 0, after = 0;
    std::string text;
};

// A durable report of one revision of an indexed item (Incremental Source Reconciliation, task 8.4): how its passages
// changed and how many facts lost independent support when it was written. It holds ids and counts only.
struct ChangeReport {
    long long id = 0, item_id = 0, revision = 0, created_at = 0;
    long long added = 0, kept = 0, redated = 0, rechecked = 0, removed = 0;
    long long facts = 0, unsupported = 0;  // all facts that lost support; those left with none
    std::string source, ext_id, title;
};

// A fact a revision took support from: independent supports before and right after the write.
struct ChangeReportFact {
    long long fact_id = 0, before = 0, after = 0;
};

struct PreparedItemRemoval {
    std::string token;
    KnowledgeImpactPreview impact;
};

struct ItemInput {
    std::string source, ext_id, title, ref, hash;
    long long created_at = 0, updated_at = 0;  // unix ms
    int priority = 1;                          // 2 new or changed, 1 incremental, 0 backfill (embedding and extraction order)
    std::vector<Chunk> chunks;
    bool extract = true;  // queue the chunks for entity extraction
    std::string legacy_tombstone_hash = {};  // conservatively carry deleted-fact protections across fingerprint upgrade
    std::string context = {};  // the Source context of the item as JSON (SourceContext; add-knowledge-salience design D1)
};

struct ItemRow {
    long long id = 0;
    std::string source, ext_id, title, ref;
    long long created_at = 0, updated_at = 0, indexed_at = 0;
    std::string hash;  // the item version; older file items can still contain size and modification time
};

// An item of a Source as the Knowledge view lists it: indexed text size and whether embedding or extraction is pending.
struct BrowseRow {
    ItemRow item;
    long long size = 0, pending = 0;
};

struct ItemQueueCounts {
    std::string ext_id;
    long long chunks = 0, embed_pending = 0, extract_pending = 0;
};

// A note of the notes Source (add-knowledge-sharing Knowledge Notes).
struct NoteRow {
    long long id = 0;
    std::string title, text;
    long long created_at = 0, updated_at = 0;
    // Saved from mail or a Chat (add-save-as-note design D1): kind mail | chat, the mail item's or Chat's id, and its
    // subject or name when it was saved. Empty for a note written by hand.
    std::string origin_kind, origin_ref, origin_title;
};

// A shared item (add-knowledge-sharing design D3): the local item, its id in control-plane/team-knowledge, the Groups,
// the item version and content hash last published, and the share rule (a folder) it came from.
// One way a fact is supported now (task 10.2): a current or unverified support set whose excerpts all lie in current
// revisions, with the item each excerpt comes from, and the facts the support requires.
struct SupportEvidence {
    long long evidence_id = 0, item_id = 0;
    std::string source, ext_id, title, excerpt, precision;
};
struct SupportSetRow {
    long long id = 0;
    std::vector<SupportEvidence> evidence;
    std::vector<long long> required;
};

// A category publication as recorded locally once the server accepted it (task 10.2). It holds no published text:
// the id, title, audience and revision, a digest of the uploaded payload, and for each entry its fact (0 when the
// fact is gone), a digest of its text and evidence, and the local excerpts it quoted ({"id": remote id, "evidence_id"}).
// state: published, or withdrawing (queued for removal from the server, with the reason, the operation id that makes
// its retry idempotent and, once first sent, the revision it was sent against). The row is the outbox record and is
// deleted when the server acknowledges the removal.
struct PublicationEntryRow {
    std::string entry_id;
    long long fact_id = 0;
    std::string text_sha256;
    json evidence = json::array();
    std::string state = "published", reason, operation_id;
    std::optional<long long> expected_revision;
};
// state: published, withdrawing (the whole publication is queued for removal), withdrawn (acknowledged; no entries
// remain) or removed (by an administrator; removal is its reason). error: why the last withdrawal attempt failed.
struct PublicationRow {
    std::string id, title, payload_sha256;
    std::vector<std::string> groups;
    std::vector<long long> categories;
    long long revision = 0, published_at = 0;
    std::vector<PublicationEntryRow> entries;
    std::string state = "published", operation_id, error, removal;
    std::optional<long long> expected_revision;
};
// An entry to withdraw and why.
struct PublicationWithdrawal {
    std::string publication_id, entry_id, reason;
};

struct ShareRow {
    std::string source, ext_id, remote_id, title;
    std::vector<std::string> groups;
    std::string item_hash, content_hash;
    long long size = 0;
    std::string state;  // shared | error | unsharing | unverified | withdrawn | removed
    std::string error, rule;
    long long updated_at = 0;
};

struct ChunkRow {
    long long id = 0, item_id = 0;
    std::string heading, text;
    long long at = 0;
};

struct EntityRow {
    long long id = 0;
    std::string type, name, email, department, title, manager;
    long long enriched_at = 0;
    std::vector<std::string> aliases;
};

struct EntityCursor {
    long long score = 0;
    std::string name;
    long long id = 0;
};
struct EntitySearchRow {
    EntityRow entity;
    long long score = 0;
};

struct RelationRow {
    long long id = 0, subject = 0, object = 0, chunk_id = 0;
    std::string predicate, valid_from, valid_to;
    double confidence = 0;
    std::string subject_name, object_name;
    // add-knowledge-salience: importance (0..1), durability (lasting, temporary, trivial), the statement, and whether
    // the importance was rated (false: an older fact, treated as normal importance until the background pass rates it).
    double salience = kDefaultSalience;
    std::string durability = "lasting", statement;
    bool scored = false;
    std::string validity = "unchecked";  // decided, stated, tentative, implausible or unchecked (add-knowledge-trust D2)
};

// The importance rating of a relation as the model or the background pass gave it (add-knowledge-salience design D2).
struct RelationRating {
    double salience = kDefaultSalience;
    std::string durability = "lasting", statement;
    bool scored = true;
    std::string validity = "unchecked";
};

struct FactRow {
    long long id = 0, entity_id = 0;
    std::string text, thread_id;
    long long created_at = 0;
    std::string item_source, item_ext_id;  // a fact the user corrected keeps its item as provenance
};

struct SourceCounts {
    long long items = 0, chunks = 0, embed_pending = 0, extract_pending = 0, skipped = 0;
};

struct BoundAnalysisEvidence {
    long long evidence_id = 0, generation = 0;
};

// A canonical fact of the evidence schema with its entities' names.
struct KnowledgeFactRow {
    long long id = 0, subject = 0, object = 0;
    std::string subject_name, predicate, object_name, unit, scope, valid_from, valid_to;
};

// One excerpt a fact cites: the item, the number of the item's revision it was taken from, and whether that revision
// is the item's current one. `support` is the state of the support it belongs to; empty for a review's excerpt.
struct FactCitation {
    long long evidence_id = 0, item_id = 0, chunk_id = 0, revision = 0;
    bool current_revision = false;
    std::string excerpt, precision, support;
};

// An unresolved review of the fact: open, deferred or needs_recheck, with the excerpt reviewed on each side.
struct FactDispute {
    long long conflict_id = 0;
    std::string state, explanation;
    KnowledgeFactRow other;
    std::optional<FactCitation> own, other_citation;
    std::string kind = "conflict";
};

// The shared knowledge state filter (client/knowledge-graph Retrieval Respects Knowledge State). `state` is current or
// disputed for current knowledge; rejected (the other side of the review was preferred), superseded (supported only by
// replaced revisions) or unsupported are history. Categories are accepted assignments (automatic or manual).
struct FactState {
    KnowledgeFactRow fact;
    std::string state;
    std::vector<CategoryRow> categories;
    std::vector<FactCitation> citations;  // current supports in current revisions; with history every retained excerpt
    std::vector<FactDispute> disputes;
};

// The reserved name of the category filter for facts without an accepted category.
inline constexpr const char* kUncategorized = "Uncategorized";

// A fact automatic categorization has not checked since its evidence or the category list last changed, with the
// complete passages (ids and text of current revisions) its current passage-level supports cite.
struct CategoryCandidate {
    KnowledgeFactRow fact;
    std::vector<ChunkRow> passages;
};

// One bounded unit of automatic categorization read in a single graph snapshot.
struct CategoryWork {
    long long generation = 0;
    std::vector<CategoryRow> categories;
    std::vector<CategoryCandidate> facts;
};

// One bounded unit of consistency analysis read in a single graph snapshot: unchecked target facts, each with its
// bounded related facts, and every fact's complete passages (as for categorization). `rechecks` are reviews needing a
// recheck whose two facts are both included: if the analysis does not find them again they are cleared.
struct ConsistencyTarget {
    long long fact_id = 0;
    std::vector<long long> related;
};
struct ConsistencyRecheck {
    long long conflict_id = 0, left_fact = 0, right_fact = 0;
};
struct ConsistencyWork {
    long long generation = 0;
    std::vector<ConsistencyTarget> targets;
    std::map<long long, CategoryCandidate> facts;  // targets and related facts
    std::vector<ConsistencyRecheck> rechecks;
};

class KgStore {
public:
    explicit KgStore(std::unique_ptr<Database> db) : db_(std::move(db)) {}
    [[nodiscard]] Database& db() { return *db_; }
    // The clock for the times the store writes itself (suggestions, dismissals, analysis checks); the system clock
    // until set. The service sets its own.
    void set_clock(const Clock& clock) { clock_ = &clock; }

    // Category records organize local facts; they do not change existing publications. Available after evidence migration.
    Result<long long> create_category(const std::string& name);
    Status rename_category(long long category_id, const std::string& name);
    Status delete_category(long long category_id);
    Status merge_categories(long long source_id, long long destination_id);
    Status set_category_assignment(long long fact_id, long long category_id, const std::string& decision,
                                   const std::string& reason, long long evidence_id = 0,
                                   std::optional<long long> expected_generation = std::nullopt);
    Status reset_category_assignment(long long fact_id, long long category_id);
    std::vector<CategoryRow> categories();
    std::vector<CategoryAssignment> category_assignments(long long fact_id);
    std::vector<long long> uncategorized_facts(int limit);
    // Current knowledge in pages, newest fact first (Knowledge section): facts with a current or unverified support,
    // all of them (category unset), those assigned to a category (automatic or manual), or with none (category 0).
    // Ids below `before` when it is set.
    std::vector<long long> fact_page(std::optional<long long> category, long long before, int limit);
    // Automatic category assignments to review, newest fact first, after the cursor (fact_id, category_id).
    std::vector<CategoryAssignment> category_suggestions(long long before_fact, long long after_category, int limit);
    // Suggested category names (task 8.6), newest first, with ids below `before` when it is set. They are not
    // knowledge: none changes the generation or places a fact.
    std::vector<CategoryNameSuggestion> category_name_suggestions(long long before, int limit);
    std::optional<CategoryNameSuggestion> category_name_suggestion(long long id);
    // Rename before accepting: refused when the name repeats a category or another suggestion.
    Status rename_category_name(long long id, const std::string& name);
    // Removes the suggestion and remembers its names (as proposed and as renamed) as dismissed for its facts.
    Status dismiss_category_name(long long id);
    // Creates the category (or uses the category with exactly that name) and assigns it automatically, with the
    // suggestion's reason and each fact's excerpt, to every fact `permitted(fact, chunk)` still allows whose excerpt is
    // still current; then removes the suggestion. All in one transaction.
    Result<AcceptedCategoryName> accept_category_name(long long id, const std::string& name,
                                                      const std::function<bool(long long, long long)>& permitted);
    std::optional<long long> knowledge_generation();
    // Bind a validated analysis span to an existing support in the same graph snapshot.
    Result<BoundAnalysisEvidence> bind_analysis_evidence(long long fact_id, const AnalysisSpan& span,
                                                         long long expected_generation);
    Result<long long> record_conflict(long long left_fact, long long right_fact, long long left_evidence,
                                      long long right_evidence, const std::string& explanation, long long expected_generation);
    // Saves one analysis's validated proposals in a single transaction, or none of them: the graph generation must
    // still be the one the analysis read, `still_permitted` (the caller's current policy for the analyzed Sources and
    // the analysis kind) is asked under the store lock, and every excerpt is bound to a current support in the current
    // revision. Automatic categories never replace manual or rejected decisions. Suggested names are stored after the
    // same checks, leaving out names like an existing category or Uncategorized and facts with a dismissed name like
    // it; a name like an open suggestion adds its facts there, within the bounds above.
    // `categorized` facts are recorded as checked by automatic categorization in the same transaction, so they are
    // analyzed again only after their evidence or the category list changes.
    // `consistency_checked` facts are recorded as checked by consistency analysis, and `cleared` reviews still needing
    // a recheck (not proposed again by this analysis) are marked as compared again without the disagreement.
    Status apply_analysis(const AnalysisProposals& proposals, long long expected_generation,
                          const std::function<bool()>& still_permitted = {},
                          const std::vector<long long>& categorized = {},
                          const std::vector<long long>& consistency_checked = {},
                          const std::vector<long long>& cleared = {});
    // Up to `limit` current, not rejected facts that consistency analysis has not checked, skipping `skip`, each with
    // at most `related` current, not rejected facts that share its subject or object (same subject and predicate
    // first, then the same predicate and object, then any shared entity), plus the other side of each of its reviews
    // needing a recheck. Passages per fact are bounded by `passages`.
    // With `similar` > 0, up to that many of the `related` places go to facts that share no entity or predicate but
    // whose passages are semantically close to the fact's own (stored passage vectors of the active embedding, cosine
    // at least `min_similarity`), so a fact about an unmerged alias or in other words is compared too. The vector scan
    // runs without holding the store lock; the generation read first fences what is saved.
    ConsistencyWork consistency_work(int limit, int related, int passages, const std::set<long long>& skip, int similar = 0,
                                     double min_similarity = 1.0);
    // For each of `chunks` that has a stored vector of the active embedding: up to `limit` other passages at cosine
    // `min_similarity` or more, nearest first, from one binary scan keeping `coarse` candidates per passage.
    std::map<long long, std::vector<std::pair<long long, double>>> similar_passages(const std::vector<long long>& chunks, int limit,
                                                                                   int coarse, double min_similarity);
    // Facts awaiting consistency analysis (status).
    long long consistency_pending();
    // Up to `limit` current, not rejected facts that automatic categorization has not checked, skipping `skip`, read
    // with the categories and generation of one snapshot. Empty facts when there are no categories.
    CategoryWork category_work(int limit, const std::set<long long>& skip);
    // Facts awaiting automatic categorization (status).
    long long category_pending();
    Status decide_conflict(long long conflict_id, const std::string& decision, const std::string& reason,
                           long long now, long long expected_generation);
    Status reopen_conflict(long long conflict_id, long long expected_generation);
    std::vector<ConflictRow> conflicts(int limit);
    // Reviews in pages, in the order of conflicts(): by state rank (open, needs_recheck, deferred, resolved), then
    // newest first; after (rank, id) when rank >= 0.
    std::vector<ConflictRow> conflicts_page(int after_rank, long long after_id, int limit);
    static int conflict_rank(const std::string& state);
    std::optional<ConflictRow> conflict(long long conflict_id);
    std::vector<ConflictDecision> conflict_history(long long conflict_id);

    // ---- Knowledge state (Retrieval Respects Knowledge State) ----
    // The canonical fact an extracted relation supports; nullopt for a directory relation or before the evidence schema.
    std::optional<long long> fact_of_relation(const RelationRow& relation);
    // The extracted relation a canonical fact stands for (the same match as fact_of_relation), most recent first.
    std::optional<RelationRow> relation_of_fact(long long fact_id);
    // The fact's state, accepted categories, citations and unresolved reviews; nullopt when there is no such fact.
    // Without `history` only excerpts of current supports in current revisions are cited.
    std::optional<FactState> fact_state(long long fact_id, bool history);
    // One stored excerpt as a citation (a review's reviewed excerpt); nullopt when it was forgotten.
    std::optional<FactCitation> evidence_citation(long long evidence_id);
    // Facts about the entity, newest first, for a history request; the caller keeps those that are not current.
    std::vector<long long> facts_about(long long entity_id, int limit);
    // A category by name (case and accents ignored); 0 for kUncategorized, nullopt when there is none.
    std::optional<long long> find_category(const std::string& name);
    // The passages among `chunk_ids` that belong to the category: current excerpts of a current, not rejected fact
    // with an accepted assignment to it. For category 0 (Uncategorized), passages that support such a fact without an
    // accepted category, or no current fact at all.
    std::unordered_set<long long> chunks_in_category(const std::vector<long long>& chunk_ids, long long category);
    Result<KnowledgeImpactPreview> preview_evidence_removal(const std::unordered_set<long long>& evidence_ids);
    Result<KnowledgeImpactPreview> preview_item_removal(long long item_id);
    Result<PreparedItemRemoval> prepare_item_removal(long long item_id, long long now);
    Status cancel_item_removal(const std::string& token);
    Status confirm_item_removal(const std::string& token, bool accept_incomplete, long long now);

    // ---- Operation previews (Knowledge Impact Preview, Revision-Safe Impact Confirmation; task 8.3) ----
    // What writing `in` would do to the item's passages now, without writing anything.
    ItemChangePlan plan_item_change(const ItemInput& in);
    // The facts committing a change would leave with fewer independent supports, read in one snapshot: committing
    // withdraws the findings of `removed`, `redated` and `rechecked` passages and of every passage that shared an
    // extraction request with a removed or re-dated one, and removing `items` withdraws every excerpt of theirs and of
    // their passages' request partners. Only affected facts are returned.
    Result<KnowledgeImpactPreview> preview_passage_changes(const std::vector<long long>& removed, const std::vector<long long>& redated,
                                                           const std::vector<long long>& rechecked, const std::vector<long long>& items);
    // Saves a preview with its entries under a new token (expired previews are purged first; at most 32 are active).
    Result<std::string> save_operation_preview(OperationPreview preview, const std::vector<PreviewEntry>& entries);
    std::optional<OperationPreview> operation_preview(const std::string& token);
    std::vector<PreviewEntry> preview_entries(const std::string& token, const std::string& kind, int offset, int limit);
    long long preview_entry_count(const std::string& token, const std::string& kind);
    Status delete_operation_preview(const std::string& token);
    // Previews whose target is the item (an import or update preview holds its passages), when it is forgotten.
    Status delete_item_previews(const std::string& source, const std::string& ext_id);
    Status purge_expired_previews(long long now);

    // ---- Category publications (task 10.2) ----
    // The usable supports of a fact, as SupportSetRow describes; empty before the evidence schema.
    std::vector<SupportSetRow> support_sets(long long fact_id);
    // Consistency analysis has checked the fact since its evidence last changed (true before that schema).
    bool consistency_checked(long long fact_id);
    // Records (or replaces) a publication the server accepted, with its entries, in one transaction.
    Status record_publication(const PublicationRow& p);
    std::vector<PublicationRow> publications();
    std::optional<PublicationRow> publication(const std::string& id);
    // Queues entry withdrawals (published entries only), each with a new operation id, in one transaction.
    Status queue_entry_withdrawals(const std::vector<PublicationWithdrawal>& w);
    // Queues the withdrawal of a whole publication (not one withdrawn or removed); its entry withdrawals wait behind it.
    Status queue_publication_withdrawal(const std::string& id);
    // Fixes the revision a queued withdrawal is sent against, once, before it is first sent (entry_id empty: whole).
    Result<long long> withdrawal_revision(const std::string& id, const std::string& entry_id);
    // The server acknowledged a withdrawal; revision is its current revision. An entry's row is deleted (the
    // publication is withdrawn when none is left); a whole withdrawal deletes every entry.
    Status acknowledge_withdrawal(const std::string& id, const std::string& entry_id, long long revision);
    // After a revision conflict: a new operation, sent against the publication's revision when it is next sent.
    Status restart_withdrawal(const std::string& id, const std::string& entry_id);
    // The server's state of a publication: its revision and published, withdrawn (no content: entries deleted) or
    // removed (by an administrator, with the reason). Queued withdrawals stay queued.
    Status set_publication_server_state(const std::string& id, long long revision, const std::string& state, const std::string& removal);
    Status set_publication_error(const std::string& id, const std::string& error);
    // An open publication preview (content: the exact payload; content_hash: its SHA-256), for 30 minutes; at most 8.
    Result<std::string> save_publication_preview(OperationPreview p);
    std::optional<OperationPreview> publication_preview(const std::string& token);
    Status delete_publication_preview(const std::string& token);
    // Import and update previews whose analysis has not started or waits (for budget), oldest first, not expired.
    std::vector<std::string> previews_awaiting_analysis(long long now);
    // Stores a preview's analysis; nothing when the preview is gone (confirmed, cancelled or expired).
    Status set_preview_analysis(const std::string& token, const std::string& analysis);
    // The fact an extracted relation would support (no unit or scope, as extraction writes them), if it exists.
    std::optional<long long> find_fact(long long subject, const std::string& predicate, long long object, const std::string& valid_from,
                                       const std::string& valid_to);
    // Up to `related` current, not rejected facts that a fact of these entities and predicate would be compared with
    // (same subject and predicate, same predicate and object, any shared entity; 0 is an entity that does not exist
    // yet), each with at most `passages` whole cited passages; facts without one are left out.
    std::map<long long, CategoryCandidate> facts_related_to(long long subject, const std::string& predicate, long long object,
                                                             int related, int passages);

    // ---- Source change reports (Incremental Source Reconciliation; task 8.4) ----
    // Written by put_item in the transaction of an item's new revision; deleted with the item. Newest first; efore_id
    // 0 starts at the newest, item_id 0 lists every item.
    std::vector<ChangeReport> change_reports(long long before_id, int limit, long long item_id = 0);
    std::optional<ChangeReport> change_report(long long id);
    // The report's facts, those left without support first.
    std::vector<ChangeReportFact> change_report_facts(long long report_id, int offset, int limit);

    // ---- Sources, folders, exclusions ----
    SourceState source(const std::string& kind);
    void set_source(const SourceState& s);
    Status set_file_source_with_recheck(const SourceState& s, bool changed);
    Status clear_file_recheck(const std::string& token);
    void touch_source(const std::string& kind, long long at, const std::string& error);
    std::vector<std::string> folders();
    Status add_folder(const std::string& path);
    Status remove_folder(const std::string& path);
    // kind: path (a glob), type (a file extension) or item (source:ext_id).
    std::vector<std::pair<std::string, std::string>> user_exclusions();
    Status add_user_exclusion(const std::string& kind, const std::string& value);
    Status remove_user_exclusion(const std::string& kind, const std::string& value);
    void set_skipped(const std::string& source, const std::string& ext_id, const std::string& reason);
    void clear_skipped(const std::string& source, const std::string& ext_id);
    std::vector<std::pair<std::string, std::string>> skipped(const std::string& source, int limit);
    long long skipped_count(const std::string& source);
    // Single documents of the files Source (File Ingestion Scope), by path.
    std::vector<std::string> documents();
    Status add_document(const std::string& path);
    Status remove_document(const std::string& path);

    // ---- Notes ----
    // Inserts (id 0) or updates a note; returns its id, 0 when there is no such note.
    // A new note (id 0) takes the origin of `origin`; saving an existing note keeps the one it has.
    long long save_note(long long id, const std::string& title, const std::string& text, long long now, const NoteRow& origin = {});
    Status delete_note(long long id);
    std::optional<NoteRow> note(long long id);
    std::vector<NoteRow> notes();
    std::vector<long long> note_ids();
    std::vector<NoteRow> notes_page(int limit, std::optional<std::pair<long long, long long>> before = std::nullopt);

    // ---- Items and chunks ----
    // The stored content hash of an item, or nullopt when it is not indexed.
    std::optional<std::string> item_hash(const std::string& source, const std::string& ext_id);
    // Inserts or replaces the item and its chunks; new chunks are queued for embedding (and for extraction).
    Result<long long> put_item(const ItemInput& in, long long now);
    // put_item without its prepare_item_change, for a caller that called that itself before taking the lock.
    Result<long long> put_prepared_item(const ItemInput& in, long long now);
    // With the evidence schema, a large change first withdraws the findings it will invalidate and stages the new
    // passages in a hidden item, both in short transactions; put_item then only switches the staged passages over.
    // put_item does this itself, but a caller holding the database lock around put_item should call it before taking
    // the lock so that other writers can run between the steps, and call finish_item_changes() after releasing it.
    Status prepare_item_change(const ItemInput& in);
    // Deletes, in short transactions, passages that a switch, discard or forget retired.
    Status finish_item_changes();
    // Discards the staged passages of an item whose change will not be written (not eligible, cancelled).
    Status discard_item_change(const std::string& source, const std::string& ext_id);
    // A migration backup can contain forgotten knowledge. Failure must prevent acknowledging the forget operation.
    Status purge_recovery_copy();
    Status forget_thread(const std::string& thread_id);
    bool remove_item(const std::string& source, const std::string& ext_id, bool forget = false);
    bool remove_item(long long id, bool forget = false);
    std::vector<std::string> item_ids(const std::string& source);  // external ids
    int remove_source(const std::string& kind, bool forget = false);  // every item; explicit forget also disables the Source
    std::optional<ItemRow> item(long long id);
    std::optional<ItemRow> item(const std::string& source, const std::string& ext_id);
    // Items whose title or reference contains `query` (case-insensitive for ASCII), newest first.
    std::vector<ItemRow> find_items(const std::string& query, int limit,
                                    std::optional<std::pair<long long, long long>> before = std::nullopt);
    std::vector<ChunkRow> chunks(const std::vector<long long>& ids);
    std::vector<ChunkRow> chunks_of_item(long long item_id);
    SourceCounts counts(const std::string& source);
    std::vector<ItemQueueCounts> item_queue_counts(const std::string& source);
    // Items of a Source whose title or reference contains `query` (all when empty), newest first. Pending counts
    // chunks waiting for embedding, and for extraction when `extraction` is on.
    std::vector<BrowseRow> browse(const std::string& source, const std::string& query, int limit, bool extraction,
                                  std::optional<std::pair<long long, long long>> before = std::nullopt);  // updated_at, id
    long long item_pending(long long item_id, bool extraction);
    long long item_extraction_pending(long long item_id);

    // ---- Full text ----
    // BM25 order; the query is reduced to its words (any word matches).
    std::vector<long long> fts(const std::string& query, int limit);

    // ---- Embeddings ----
    // The next chunks waiting for embedding: highest priority first, then newest.
    std::vector<ChunkRow> embed_batch(int n);
    long long embed_pending();
    void store_vectors(const std::vector<std::pair<long long, std::vector<float>>>& vectors, const std::string& model, int dim);
    // Chunks are dequeued without a vector (the text is empty or the gateway refused it as invalid).
    void drop_from_embed_queue(const std::vector<long long>& ids);
    // The model and dimension semantic search uses (the latest completed embedding run); empty when none.
    std::pair<std::string, int> active_embedding();
    void set_active_embedding(const std::string& model, int dim);
    // Re-embedding after a model or dimension change: every chunk without a vector of (model, dim) is queued at backfill
    // priority. Returns how many were queued.
    long long queue_reembed(const std::string& model, int dim);
    // Deletes vectors of any other model or dimension (the re-index completed).
    void drop_other_vectors(const std::string& model, int dim);
    long long vectors_of(const std::string& model, int dim);
    // Binary Hamming scan over the vectors of (model, dim), then int8 rescoring of the best `coarse`.
    std::vector<std::pair<long long, double>> vector_search(const std::vector<float>& query, const std::string& model, int dim,
                                                            int limit, int coarse = 200);

    // ---- Extraction ----
    std::vector<ChunkRow> extract_batch(int n, const std::vector<long long>& deferred = {});
    long long extract_pending();
    void mark_extracted(const std::vector<long long>& chunk_ids);
    // The passages one extraction request saw, and those whose findings took their date from the item. With the
    // evidence schema a later revision rechecks only findings whose inputs changed; without a record it rechecks all.
    Status record_extraction(const std::vector<long long>& chunk_ids, const std::vector<long long>& item_dated);
    void clear_extract_queue();

    // ---- Entities ----
    // Finds or creates the entity: a Person by lower-cased email when there is one, anything else by type and normalised
    // name. A Person without an address is linked to an existing Person only when the name matches one unambiguously.
    // With create_new false it only looks up: 0 when the entity does not exist yet, and nothing is written.
    // vouched false: the name comes from outside the organization. An address then gets its own Person, and no known
    // Person gains an address or a name from it (add-knowledge-trust design D6).
    long long resolve_entity(const std::string& type, const std::string& name, const std::string& email, long long now,
                             bool create_new = true, bool vouched = true);
    std::optional<EntityRow> entity(long long id);
    std::vector<EntityRow> find_entities(const std::string& query, int limit);
    std::vector<EntitySearchRow> find_entities_page(const std::string& query, int limit,
                                                    const std::optional<EntityCursor>& after = std::nullopt);
    bool entity_has_directory_relation(long long entity_id);
    // A relation or a user fact names the entity (add-common-sense-knowledge-triage design D8).
    bool entity_has_facts(long long entity_id);
    // A relation connects the two entities, in either direction (duplicate resolution veto, design D7).
    bool entities_related(long long a, long long b);
    std::vector<ItemRow> entity_evidence_items(long long entity_id, long long after_item_id, int limit);
    std::vector<ItemRow> entity_alias_items(long long entity_id, const std::string& normalized_alias, long long after_item_id, int limit);
    std::vector<EntityRow> entities_in_chunks(const std::vector<long long>& chunk_ids);
    // Entities one of whose names (three letters or more) occurs in the text as whole words: the query's entities.
    std::vector<long long> entities_named_in(const std::string& text, int limit);
    void add_mention(long long chunk_id, long long entity_id, const std::string& alias);
    long long add_relation(long long subject, const std::string& predicate, long long object, double confidence,
                           const std::string& valid_from, const std::string& valid_to, long long chunk_id,
                           const RelationRating& rating = {});
    // Importance (add-knowledge-salience design D2, D6, D7). A user mark is kept by the names of the relation's entities,
    // so it survives re-extraction; set_importance also rates the stored relations with the same names.
    // mark: 1 important, -1 unimportant, 0 none. The mark of a relation's names, if any.
    std::optional<int> importance_mark(const std::string& subject_name, const std::string& predicate, const std::string& object_name);
    Status set_importance(long long relation_id, int mark);
    void set_relation_rating(long long relation_id, const RelationRating& rating);
    // One-time cleanup when the common-sense triage rules change (add-common-sense-knowledge-triage design D3): relations
    // from passages that the gates reject and that carry no user mark are deleted, the others without a mark are left
    // unrated so the background rating rates them again, and meta triage.rules becomes `version`. Returns the number
    // removed, or -1 when the stored rules are already at `version` (or the schema predates salience).
    Result<int> apply_triage_rules(int version, const std::vector<std::string>& local_apps = {});
    // Ids and names of the entities of a type (duplicate resolution and the user's Person, design D5, D7).
    std::vector<std::pair<long long, std::string>> entity_names(const std::string& type);
    // Entities with an id above `after`, with their type, name, email, key and relation count, at most `limit`.
    struct EntityBrief {
        long long id = 0;
        std::string type, name, email, key;
        long long relations = 0;
    };
    std::vector<EntityBrief> entities_after(long long after, int limit);
    // Every entity in brief, at most `limit`, most related first (candidates for duplicate resolution).
    std::vector<EntityBrief> entity_briefs(int limit);
    // Up to `limit` relations not rated yet, from the newest Sources first, with their chunk id (background rating, D7).
    std::vector<RelationRow> unscored_relations(int limit);
    // The highest salience of the relations extracted from each chunk (only chunks with relations appear).
    std::map<long long, double> chunk_salience(const std::vector<long long>& chunk_ids);
    // The statement of the most important relation extracted from each chunk that has one.
    std::map<long long, std::string> chunk_statements(const std::vector<long long>& chunk_ids);
    // The relations extracted from the chunks, and every relation that makes the same claim (newest first).
    std::vector<RelationRow> relations_of_chunks(const std::vector<long long>& chunk_ids);
    std::vector<RelationRow> relations_claiming(long long subject, const std::string& predicate, long long object, int limit);
    // The Source context of an item as stored JSON; empty for items indexed before the context existed.
    std::string item_context(long long item_id);
    // The correction of stored contexts (add-knowledge-trust design D13): a page of a Source's items by id, and one
    // write of their contexts with the progress of the pass.
    bool contexts_writable();
    std::set<std::string> items_without_heading(const std::string& source);  // with a passage that has none
    std::vector<ItemRow> items_of_source(const std::string& source, long long after_id, int limit);
    Status set_item_contexts(const std::vector<std::pair<long long, std::string>>& contexts, const std::string& meta_key,
                             const std::string& meta_value);
    // Candidates dropped as trivial or below the threshold on a day, by Source (counts only, no content).
    std::map<std::string, long long> dropped_candidates(const std::string& day);
    void add_dropped_candidates(const std::string& day, const std::string& source, long long n);
    std::vector<RelationRow> relations_of(long long entity_id, int limit);
    std::optional<RelationRow> relation(long long id);
    bool delete_relation(long long id);
    // Relations extracted from the item's chunks, and the entities its chunks mention.
    std::vector<RelationRow> relations_of_item(long long item_id);
    std::vector<EntityRow> entities_of_item(long long item_id);
    // Renames an entity; its old name stays as an alias. Fails with "conflict" when another entity has the new key.
    Status rename_entity(long long id, const std::string& name);
    // Fact tombstones (design D5): a fact the user deleted or corrected is not extracted again from the same item version.
    void add_tombstone(const std::string& source, const std::string& ext_id, const std::string& item_hash, const std::string& fact_key);
    bool tombstoned(const std::string& source, const std::string& ext_id, const std::string& item_hash, const std::string& fact_key);
    // Chunks that mention any of the entities, newest first.
    std::vector<long long> chunks_mentioning(const std::vector<long long>& entity_ids, int limit);
    // Entities one relation away.
    std::vector<long long> neighbours(const std::vector<long long>& entity_ids, int limit);
    void set_enrichment(long long id, const std::string& name, const std::string& department, const std::string& title,
                        const std::string& manager, long long at);
    std::vector<EntityRow> people_to_enrich(long long older_than, int limit);
    // Moves aliases, mentions, relations and facts of `from` to `into`, then deletes `from`.
    Status merge_entities(long long from, long long into);
    // Moves one alias with its mentions (and the relations from those chunks) to a new entity of the same type.
    Result<long long> split_entity(long long id, const std::string& alias, long long now);
    Status forget_entity(long long id);

    // ---- User-stated facts ----
    long long add_fact(long long entity_id, const std::string& text, const std::string& thread_id, long long now,
                       const std::string& item_source = {}, const std::string& item_ext_id = {});
    std::vector<FactRow> facts_of(long long entity_id);
    std::optional<FactRow> fact(long long id);
    bool update_fact(long long id, const std::string& text);
    bool delete_fact(long long id);
    // User-stated facts with the item as provenance.
    std::vector<FactRow> facts_of_item(const std::string& source, const std::string& ext_id);

    // ---- Sharing (add-knowledge-sharing design D3) ----
    std::vector<ShareRow> shares();
    std::optional<ShareRow> share(const std::string& source, const std::string& ext_id);
    Status put_share(const ShareRow& s);
    Status repair_ambiguous_shares();
    Status mark_shares_unsharing();
    Status mark_share_removed(const std::string& source, const std::string& ext_id);
    Status remove_share(const std::string& source, const std::string& ext_id);
    // Share rules: a folder whose supported files are each shared with the Groups.
    std::vector<std::pair<std::string, std::vector<std::string>>> share_rules();
    Status put_share_rule(const std::string& folder, const std::vector<std::string>& groups);
    Status remove_share_rule(const std::string& folder);
    // Facts whose text matches the query words, for knowledge.search.
    std::vector<FactRow> find_facts(const std::string& query, int limit);

    // ---- Budgets (per local day) ----
    long long used(const std::string& day, const std::string& kind);
    void add_used(const std::string& day, const std::string& kind, long long n);

    // ---- Meta ----
    std::string meta(const std::string& key);
    void set_meta(const std::string& key, const std::string& value);

    // Removes everything (forget the whole knowledge store); Sources, folders, documents, notes, exclusions and sharing
    // stay unless `all`.
    Status clear(bool all = false);

private:
    Status withdraw_findings(const std::vector<long long>& chunk_ids);
    Status stage_passages(const ItemInput& in);
    Status prepare_item_removal_steps(const std::string& source, const std::string& ext_id);
    Result<KnowledgeImpactPreview> preview_evidence_snapshot(std::unordered_set<long long> removed,
                                                            std::optional<long long> item_id);
    // Facts that the item's revision may take support from, with their independent supports now.
    // indings_only: only facts with findings on the item's own passages (after a stepped withdrawal).
    std::map<long long, long long> support_counts_at_risk(long long item_id, bool findings_only);
    std::unique_ptr<Database> db_;
    const Clock* clock_ = &system_clock();
    // Support counts taken before a large change withdrew findings in steps, by hidden_key(source, ext_id) and content
    // hash, so that its change report still starts from them. Guarded by the database mutex.
    std::map<std::string, std::pair<std::string, std::map<long long, long long>>> report_before_;
};

// "zprava o rozpoctu" -> "\"zprava\" OR \"o\" OR \"rozpoctu\"" (FTS5 query of the words, quoted).
std::string fts_query(const std::string& text);

}  // namespace wb::knowledge
