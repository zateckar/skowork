// Persistence of Threads, Runs and the append-only per-Run event log in app.db (client/agent-runtime Run Lifecycle
// States, Idempotent Resume, Thread Persistence; add-agent-runtime design D1 and D5). Every state change and every
// message is written here before the UI hears about it. All methods are safe to call from several threads.
#pragma once

#include "base/time.h"
#include "runtime/types.h"
#include "storage/database.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace wb::runtime {

// A message of a Thread with its position: the Run and the sequence number of its "message" event.
struct ContextMessage {
    model::ChatMessage msg;
    std::string run_id;
    long long seq = 0;
    bool carried = false;  // kept from before the compaction boundary (the latest user message)
};

// The model's view of a Thread (add-agent-runtime design D4): the latest compaction summary, the carried messages and
// every message from the compaction boundary on.
struct ThreadContext {
    std::string summary;
    std::string summary_nonce;  // the boundary token kept with the summary's record; empty for records before it existed
    std::vector<ContextMessage> messages;
    long long compaction_revision = 0;  // id of the latest checkpoint, even if its boundary is invalid
};

struct CompactionRecord {
    long long id = 0;
    std::string thread_id, at;
    std::string kind = "automatic";  // automatic | manual
    std::string run_id;              // the Run that compacted (automatic)
    std::string summary;
    std::string boundary_run;        // the first kept message
    long long boundary_seq = 0;
    json carried = json::array();    // message events, each with run_id and seq
    int messages_compacted = 0;
    long long tokens_before = 0, tokens_after = 0;
    std::string nonce;  // wraps the summary in every request until the next compaction (Stable Prompt Prefix)
};

struct AttachmentInfo {
    std::string id, thread_id, run_id, call_id, name;
    long long size = 0;
    json provenance;
    std::string created_at;
};

struct RecoveryReport {
    std::vector<std::string> failed_running;  // Runs that were running at shutdown, now failed
    int queued = 0;                           // Runs still queued, in their original order
    int interrupted = 0;                      // Runs still waiting for the user
    // Top-level failed Runs whose subtree holds a call with an unknown outcome (improve-proactive-durable-work D3).
    std::vector<std::string> unknown_roots;
};

// One dispatched Tool call in the operation ledger (improve-proactive-durable-work design D3).
struct OperationRecord {
    std::string id, run_id, thread_id, call_id, tool;
    json args = json::object();
    std::string recovery = "unknown";   // unknown | replay_safe | reconcilable
    std::string state;                   // dispatched | completed | unknown | abandoned
    bool ok = false;
    std::string content;                 // the captured result (completed)
    json provenance = json::object();
    std::string resolution;              // '' | continue | stop: the user's answer about an unknown outcome
    std::string action_id;               // the Question that asks about it
    std::string created_at, updated_at;
};

struct ThreadSummary {
    std::string id, title, created_at, updated_at;
    std::string last_run_state;  // of the latest Run that is not a subagent; empty when the Thread has none
    int open_actions = 0;
};

// The English reason of a continuation blocker code (RunStore::continuation_blocker_code), for errors and logs.
std::string continuation_blocker_text(const std::string& code);

// What stays of a mail Skowork wrote after its Thread is deleted (add-knowledge-trust D11): no text, only hashes.
struct SentMailMark {
    std::string id;                  // the operation, or a send from a form
    std::vector<std::string> marks;  // sent_mail_mark of the subject and each recipient
    std::string at;                  // ISO 8601 UTC
    std::string reply_to;            // the answered mail's id
    bool approved = false, draft = false;
};
std::string sent_mail_mark(const std::string& subject, const std::string& recipient);
// The subject and the recipients of a mail.send or mail.draft call; what the call left out comes from its result.
json sent_mail_args(json args, const std::string& content);
// Keeps the marks of a Thread's mail; called in the transaction that deletes the Thread.
Status keep_sent_mail_marks(Database& db, const std::string& thread_id);

class RunStore {
public:
    RunStore(Database& db, const Clock& clock) : db_(db), clock_(clock) {}

    // ---- Threads and Runs ----
    Result<std::string> create_thread(const std::string& title = {});
    // The most recently updated Threads (Local Run API; the inbox views of add-work-inbox replace this list).
    [[nodiscard]] std::vector<ThreadSummary> list_threads(int limit);
    [[nodiscard]] bool thread_exists(const std::string& id);
    Status set_thread_title(const std::string& id, const std::string& title);
    // The Thread's title; empty when it has none or does not exist.
    [[nodiscard]] std::string thread_title(const std::string& id);

    // Creates a Run in state queued (the "state" event is the first entry of its log).
    Result<RunRecord> create_run(const std::string& thread_id, const Origin& origin, bool unattended,
                                 const std::string& parent_run_id = {}, const std::string& role = "main");
    [[nodiscard]] std::optional<RunRecord> run(const std::string& id);
    [[nodiscard]] std::vector<RunRecord> runs_in_thread(const std::string& thread_id);
    [[nodiscard]] std::vector<RunRecord> runs_in_state(RunState state);  // by queue order
    // The newest top-level Run started with this origin (client/scheduler: idempotent Run creation per Occurrence).
    [[nodiscard]] std::optional<RunRecord> run_by_origin(const Origin& origin);
    // The Thread's top-level Run that is queued, running or interrupted, if any.
    [[nodiscard]] std::optional<RunRecord> active_run(const std::string& thread_id);

    // Moves a Run to `to` if the state machine allows it from its current state; otherwise fails with code
    // "illegal_transition" and changes nothing. Appends the "state" event and returns its sequence number.
    Result<long long> transition(const std::string& run_id, RunState to, const std::string& reason = {});
    // Run Retry: moves a failed Run back to queued (the only way out of failed). Each of `unfinished` (call id, Tool
    // id) gets a failure result first, so a call that may have partly run is not executed again.
    Result<long long> reopen_failed(const std::string& run_id, const std::vector<std::pair<std::string, std::string>>& unfinished);

    // Startup recovery: Runs left running become failed ("interrupted by shutdown"), and so do queued subagent Runs (their
    // parent was running); other queued Runs and interrupted Runs stay.
    Result<RecoveryReport> recover();

    // ---- Operation ledger (improve-proactive-durable-work design D3) ----
    // Records a call as dispatched; written before the Tool runs. A failure means the call must not run.
    Result<std::string> begin_operation(const std::string& run_id, const std::string& thread_id, const std::string& call_id,
                                        const std::string& tool, const json& args, const std::string& recovery);
    // The Tool returned: completed with its result, or unknown when it cannot tell whether it took effect.
    Status finish_operation(const std::string& id, bool ok, const std::string& content, const json& provenance, bool unknown);
    Status resolve_operation(const std::string& id, const std::string& resolution);
    Status set_operation_action(const std::string& id, const std::string& action_id);
    // A read-only reconciliation settled an unknown call: completed with what is known of the effect, or abandoned when
    // the effect provably did not happen. Fails with "not_unknown" when the call is no longer unknown or was answered.
    Status reconcile_operation(const std::string& id, bool succeeded, const std::string& content);
    [[nodiscard]] std::optional<OperationRecord> operation(const std::string& id);
    [[nodiscard]] std::optional<OperationRecord> operation_by_action(const std::string& action_id);
    [[nodiscard]] std::vector<OperationRecord> operations_of_run(const std::string& run_id);
    // The dispatched calls of one Tool that may have taken effect, created in [from, to] (ISO 8601 UTC), oldest first.
    [[nodiscard]] std::vector<OperationRecord> operations_of_tool(const std::string& tool, const std::string& from, const std::string& to);
    std::vector<ContextMessage> thread_messages(const std::string& thread_id, const std::string& except_run);
    // A mail Skowork wrote that has no operation: sent or drafted from the Agenda form, where the user presses the button.
    Status record_sent_mail(const std::string& id, const json& args, bool draft);
    [[nodiscard]] std::vector<SentMailMark> sent_mail_marks(const std::string& from, const std::string& to);
    // The Thread holds a call whose outcome is unknown: the Unknown Effect Guard applies to its Runs.
    [[nodiscard]] bool thread_has_unknown(const std::string& thread_id);
    [[nodiscard]] std::vector<OperationRecord> unknown_operations(const std::string& thread_id);
    // Every unknown call not yet answered, in all Threads (recovery at startup revisits them).
    [[nodiscard]] std::vector<OperationRecord> unanswered_unknown_operations();
    // The recovery choice of a failed Run ("stopped" after a Stop answer).
    Status set_run_recovery(const std::string& run_id, const std::string& recovery);
    // Claims the continuation of a shutdown-failed top-level Run in one transaction (Atomic Continuation Claim); fails
    // with "not_continuable" and the reason of continuation_blocker otherwise. The new queued Run keeps the origin,
    // Unattended flag and counters of the failed Run.
    Result<RunRecord> create_continuation(const std::string& failed_run_id, const std::string& role);
    [[nodiscard]] std::optional<RunRecord> continuation_of(const std::string& run_id);
    // Why a failed Run cannot be continued now (empty when it can): it did not fail with "interrupted by shutdown", is not
    // the latest top-level Run, its Thread has an active Run, it was stopped or continued, or an unknown call of its
    // subtree is not answered Continue (then pending is set).
    [[nodiscard]] std::string continuation_blocker(const std::string& failed_run_id, bool* pending = nullptr);
    // The same as a code: missing | subagent | not_interrupted | stopped | already_continued | newer_run | active_run |
    // unknown_outcome; empty when the Run can continue (Continuation Blocker Codes).
    [[nodiscard]] std::string continuation_blocker_code(const std::string& failed_run_id, bool* pending = nullptr);

    // ---- Event log ----
    Result<long long> append_event(const std::string& run_id, const std::string& kind, const json& payload);
    [[nodiscard]] std::vector<StoredEvent> events(const std::string& run_id, long long after_seq = 0);
    [[nodiscard]] std::optional<StoredEvent> latest_event(const std::string& run_id, const std::string& kind);
    // The content of the Run's tool results from one tool, oldest first (ToolContext::stored_results).
    [[nodiscard]] std::vector<std::string> tool_result_contents(const std::string& run_id, const std::string& tool);

    // ---- Counters ----
    Status set_active_ms(const std::string& run_id, long long ms);
    Status add_usage(const std::string& run_id, const model::Usage& usage);  // also counts usage.requests as model calls
    Status set_tool_calls(const std::string& run_id, int tool_calls);

    // ---- Action items (Approvals and Questions) ----
    Result<ActionItem> create_action(const std::string& run_id, const std::string& kind, const std::string& call_id,
                                     const json& payload);
    // A Question raised by a client capability without a Run (add-work-inbox Standalone Action Items, design D9).
    Result<ActionItem> create_standalone_action(const std::string& thread_id, const std::string& raised_by, const json& payload);
    [[nodiscard]] std::optional<ActionItem> action(const std::string& id);
    [[nodiscard]] std::vector<ActionItem> actions_of_run(const std::string& run_id);
    [[nodiscard]] std::vector<ActionItem> open_actions(const std::string& thread_id = {});
    // Stores the resolution of an open item; fails with "already_resolved" for a resolved one (the first answer wins).
    Status resolve_action(const std::string& id, const json& resolution);

    // ---- Queued messages ----
    Result<long long> queue_message(const std::string& thread_id, const std::string& text, MessageMode mode);
    [[nodiscard]] std::vector<QueuedMessage> pending_messages(const std::string& thread_id);
    // Threads with undelivered messages, the one with the oldest such message first.
    [[nodiscard]] std::vector<std::string> threads_with_pending_messages();
    Status edit_message(long long id, const std::string& text);    // only while undelivered
    Status remove_message(long long id);                           // only while undelivered
    [[nodiscard]] std::string message_thread(long long id);        // the Thread of a queued message ("" unknown)
    Status mark_delivered(long long id);

    // The Thread's conversation: the "message" events of its Runs in order, as chat messages. Tool calls that never got
    // a result (the Run failed or was cancelled in the middle of a batch) get a synthetic result, so the history stays valid
    // for the model. `except_run` is left as it is (the running Run keeps its own open batch).
    [[nodiscard]] std::vector<model::ChatMessage> conversation(const std::string& thread_id, const std::string& except_run = {});
    // The compacted view of the same conversation (see ThreadContext).
    [[nodiscard]] ThreadContext context(const std::string& thread_id, const std::string& except_run = {});

    // ---- Compaction records ----
    // Rechecks the exact source view and checkpoint revision under the same write transaction as insertion.
    Result<long long> add_compaction(const CompactionRecord& record, const ThreadContext& expected, const std::string& except_run,
                                     const std::function<bool()>& cancelled = {});
    [[nodiscard]] std::vector<CompactionRecord> compactions(const std::string& thread_id);
    // BeforeCompaction calls that completed, by idempotency key (design D4): a restart does not repeat one.
    [[nodiscard]] bool compaction_hook_done(const std::string& key);
    Status mark_compaction_hook(const std::string& key);
    // Gives a record written before boundary tokens were kept its token, once. Returns the token now stored.
    std::string ensure_compaction_nonce(long long id, const std::string& candidate);

    // Child Run compaction: the checkpoint is an event of the child Run's own log ("compaction"), so neither the Thread's
    // records nor the parent's events change. run_context reads that Run's messages through its latest checkpoint;
    // add_run_compaction rechecks the same view and revision inside its write transaction, like add_compaction.
    [[nodiscard]] ThreadContext run_context(const std::string& run_id);
    Result<long long> add_run_compaction(const std::string& run_id, const json& checkpoint, const ThreadContext& expected,
                                         const std::function<bool()>& cancelled = {});

    // ---- Thread attachments (Large Tool Results) ----
    Result<std::string> add_attachment(const std::string& thread_id, const std::string& run_id, const std::string& call_id,
                                       const std::string& name, std::string_view content, const json& provenance);
    [[nodiscard]] std::optional<AttachmentInfo> attachment(const std::string& id);
    // Bytes [offset, offset + length) of the attachment.
    Result<std::string> read_attachment(const std::string& id, long long offset, long long length);

    // ---- Seen file states (client/core-tools Seen File Content) ----
    struct SeenFileRow {
        long long size = 0, modified = 0;
        std::string sha256;
    };
    [[nodiscard]] std::optional<SeenFileRow> seen_file(const std::string& thread_id, const std::string& path);
    Status set_seen_file(const std::string& thread_id, const std::string& path, const SeenFileRow& row);

    [[nodiscard]] Database& db() { return db_; }

private:
    std::vector<RunRecord> subtree_locked(const std::string& run_id);
    Status classify_unfinished(const RunRecord& run);
    std::optional<OperationRecord> read_operation(Statement& st);
    std::optional<RunRecord> read_run(Statement& st);
    Result<long long> append_event_locked(const std::string& run_id, const std::string& kind, const json& payload);
    std::string now() const { return iso8601_utc(clock_.now()); }

    Database& db_;
    const Clock& clock_;
};

// What the model is told about a call that was made but has no recorded result (improve-proactive-durable-work D3).
extern const char* const kUnknownOutcomeText;

// ChatMessage <-> the payload of a "message" event.
json message_to_event(const model::ChatMessage& m, const json& extra = nullptr);
model::ChatMessage message_from_event(const json& payload);

}  // namespace wb::runtime
