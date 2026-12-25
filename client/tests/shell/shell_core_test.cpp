// The window's view models (add-native-ui group 3), ported with the web UI's tests (feed.test.ts,
// inbox-model.test.ts) so the native screens keep the behaviour client/work-inbox specifies.
#include "base/source_ref.h"
#include <gtest/gtest.h>

#include <chrono>

#include "base/time.h"

#include "shell/calendar_layout.h"
#include "shell/derive.h"
#include "shell/feed.h"
#include "shell/format.h"
#include "shell/palette.h"
#include "shell/inbox_model.h"
#include "shell/routes.h"
#include "shell/shortcuts.h"
#include "ui/bundles.h"
#include "ui/generated_surface.h"

using namespace wb;
using namespace wb::shell;

namespace {

const std::string T = "thr_1";

RunInfo run(const std::string& id, const std::string& state = "queued") {
    RunInfo r;
    r.id = id;
    r.state = state;
    r.role = "main";
    r.created_at = "2026-10-23T10:00:00Z";
    return r;
}

FeedSnapshot snapshot(std::vector<RunInfo> runs) {
    FeedSnapshot s;
    s.entry.id = T;
    s.runs = std::move(runs);
    return s;
}

// A live event as the host forwards it; persisted kinds get the next sequence number of their Run.
struct Recorder {
    std::string run_id;
    long long seq = 0;
    LiveRunEvent operator()(const std::string& kind, json data = json::object(), bool persisted = true) {
        LiveRunEvent e;
        e.kind = kind;
        e.run_id = run_id;
        e.thread_id = T;
        e.seq = persisted ? ++seq : 0;
        char at[32];
        std::snprintf(at, sizeof at, "2026-10-23T10:00:%02lldZ", seq);
        e.at = at;
        e.data = std::move(data);
        return e;
    }
};

std::vector<Apply> replay(FeedSnapshot& snap, LiveText& live, const std::vector<LiveRunEvent>& events) {
    std::vector<Apply> out;
    for (const auto& e : events) out.push_back(apply_live_event(snap, live, e));
    return out;
}

std::vector<std::string> summary(const std::vector<FeedItem>& items) {
    std::vector<std::string> out;
    for (const FeedItem& i : items) switch (i.type) {
            case ItemType::user: out.push_back("user:" + i.text); break;
            case ItemType::assistant: out.push_back(std::string("assistant") + (i.streaming ? "*" : "") + ":" + i.text); break;
            case ItemType::tool:
                out.push_back("tool:" + i.tool + ":" + (i.result ? (i.result->unknown ? "unknown" : i.result->ok ? "ok" : "err") : "pending") +
                              (i.edited ? ":edited" : ""));
                break;
            case ItemType::reasoning: out.push_back(std::string("reasoning") + (i.streaming ? "*" : "") + ":" + i.text); break;
            case ItemType::action: out.push_back("action:" + i.action.kind + ":" + (i.action.open() ? "open" : "resolved")); break;
            case ItemType::error: out.push_back("error:" + i.error.code); break;
            case ItemType::stopped: out.push_back(std::string("stopped:") + (i.by_user ? "true" : "false")); break;
            case ItemType::activity: out.push_back("activity"); break;
            case ItemType::working: out.push_back("working"); break;
            case ItemType::speed: break;  // timing dependent; covered by the RunSpeed tests
            default: break;
        }
    return out;
}

using V = std::vector<std::string>;

std::vector<LiveRunEvent> recorded_stream() {
    // Recorded from the runtime's event order: state, user message, streamed text, tool call and result, answer.
    Recorder ev{"run_1"};
    return {
        ev("run.state", {{"state", "queued"}, {"reason", ""}}),
        ev("message", {{"role", "user"}, {"content", "Read budget.xlsx"}}),
        ev("run.state", {{"state", "running"}, {"reason", ""}}),
        ev("reasoning.delta", {{"text", "Need the "}}, false),
        ev("reasoning.delta", {{"text", "file."}}, false),
        ev("text.delta", {{"text", "Let me "}}, false),
        ev("text.delta", {{"text", "look."}}, false),
        ev("reasoning", {{"text", "Need the file."}}),
        ev("message", {{"role", "assistant"}, {"content", "Let me look."},
                       {"tool_calls", json::array({{{"id", "c1"}, {"tool", "files.read"}, {"arguments", "{}"}}})}}),
        ev("tool_call", {{"call_id", "c1"}, {"tool", "files.read"}, {"args", {{"path", "budget.xlsx"}}}, {"rationale", ""},
                         {"risk", "read"}, {"decision", "allow"}, {"reason", ""}}),
        ev("tool_result", {{"call_id", "c1"}, {"tool", "files.read"}, {"ok", true}, {"content", "Travel: 48 000 CZK"}}),
        ev("message", {{"role", "tool"}, {"content", "Travel: 48 000 CZK"}, {"tool_call_id", "c1"}}),
        ev("text.delta", {{"text", "The travel budget is 48 000 CZK."}}, false),
        ev("message", {{"role", "assistant"}, {"content", "The travel budget is 48 000 CZK."}}),
        ev("usage", {{"prompt", 10}, {"completion", 5}}, false),
        ev("run.state", {{"state", "succeeded"}, {"reason", ""}}),
    };
}

}  // namespace

TEST(ShellFeed, SurfaceEligibilityRequiresCompletedStoredAssistantMessage) {
    const std::string fenced = "```skowork-ui\n" + std::string(wb::ui::generated_surface_example()) + "\n```\n";
    auto r = run("run_surface", "running");
    r.events = {{1, "", "message", {{"role", "user"}, {"content", "user"}, {"surface_complete", true}}},
                {2, "", "message", {{"role", "assistant"}, {"content", "old"}}},
                {3, "", "message", {{"role", "assistant"}, {"content", "partial"}, {"surface_complete", false}}},
                {4, "", "message", {{"role", "assistant"}, {"content", "complete"}, {"surface_complete", true}}},
                {5, "", "message", {{"role", "tool"}, {"content", "tool"}, {"surface_complete", true}}}};
    LiveText live;
    live.text[r.id] = "streaming";
    live.text_after[r.id] = 5;
    const auto items = build_feed(snapshot({r}), live);
    std::map<std::string, bool> eligible;
    for (const auto& item : items) if (!item.text.empty()) eligible[item.text] = item.surface_eligible;
    EXPECT_FALSE(eligible["user"]);
    EXPECT_FALSE(eligible["old"]);
    EXPECT_FALSE(eligible["partial"]);
    EXPECT_TRUE(eligible["complete"]);
    EXPECT_FALSE(eligible["streaming"]);
    EXPECT_FALSE(eligible.contains("tool"));
    FeedItem item;
    item.text = fenced;
    item.type = ItemType::assistant;
    item.surface_eligible = true;
    EXPECT_EQ(eligible_generated_surfaces(item).size(), 1u);
    item.streaming = true;
    EXPECT_TRUE(eligible_generated_surfaces(item).empty());
    item.streaming = false;
    item.surface_eligible = false;
    EXPECT_TRUE(eligible_generated_surfaces(item).empty());
    item.surface_eligible = true;
    item.type = ItemType::user;
    EXPECT_TRUE(eligible_generated_surfaces(item).empty());
    item.type = ItemType::tool;
    EXPECT_TRUE(eligible_generated_surfaces(item).empty());
}

// Run Limit Note (summarize-at-run-limit): the note follows the answer and names the limit and its value.
TEST(ShellFeed, AnAnswerAtARunLimitIsFollowedByTheLimitNote) {
    auto r = run("run_limit", "succeeded");
    r.events = {{1, "", "message", {{"role", "user"}, {"content", "review every file"}}},
                {2, "", "message", {{"role", "assistant"}, {"content", "I reviewed 12 of 30 files."}}},
                {3, "", "run_limit", {{"limit", "tool call limit reached"}, {"limits", {{"model_calls", 60}, {"tool_calls", 200}, {"wall_minutes", 60}}}}}};
    const auto items = build_feed(snapshot({r}));
    std::vector<const FeedItem*> notes;
    for (const auto& i : items)
        if (i.type == ItemType::limit) notes.push_back(&i);
    ASSERT_EQ(notes.size(), 1u);
    EXPECT_EQ(notes[0]->reason, "tool call limit reached");
    EXPECT_EQ(notes[0]->text, "200");
    // It comes after the answer.
    size_t answer = items.size(), note = items.size();
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].type == ItemType::assistant) answer = i;
        if (items[i].type == ItemType::limit) note = i;
    }
    EXPECT_LT(answer, note);
    // A Run that ended without a limit has no note.
    auto plain = run("run_plain", "succeeded");
    plain.events = {{1, "", "message", {{"role", "assistant"}, {"content", "done"}}}};
    for (const auto& i : build_feed(snapshot({plain}))) EXPECT_NE(i.type, ItemType::limit);
}

TEST(ShellFeed, IncompleteStoredResponseRemainsReadableAndNeverActivates) {
    const std::string fenced = "```skowork-ui\n" + std::string(wb::ui::generated_surface_example()) + "\n```\n";
    auto r = run("run_incomplete", "cancelled");
    r.events = {{1, "", "incomplete_message", {{"content", fenced}}}};
    int durable_copies = 0;
    for (const auto& item : build_feed(snapshot({r}))) if (item.text == fenced) ++durable_copies;
    EXPECT_EQ(durable_copies, 1);
    LiveText live;
    live.text[r.id] = fenced;
    live.text_after[r.id] = 0;
    const auto items = build_feed(snapshot({r}), live);
    int copies = 0;
    for (const auto& item : items) {
        if (item.text != fenced) continue;
        ++copies;
        EXPECT_FALSE(item.surface_eligible);
        EXPECT_TRUE(eligible_generated_surfaces(item).empty());
    }
    EXPECT_EQ(copies, 1);
    r.events[0].payload["truncated"] = true;
    const auto capped = build_feed(snapshot({r}));
    bool marked = false;
    for (const auto& item : capped) if (item.text == fenced + "\n\n[...]") marked = true;
    EXPECT_TRUE(marked);
}

TEST(ShellFeed, StreamsTextThenTheStoredMessageInItsPlace) {
    const auto stream = recorded_stream();
    FeedSnapshot snap = snapshot({run("run_1")});
    LiveText live;
    for (size_t i = 0; i < 7; ++i) apply_live_event(snap, live, stream[i]);
    EXPECT_EQ(summary(build_feed(snap, live)), (V{"user:Read budget.xlsx", "reasoning*:Need the file.", "assistant*:Let me look."}));
    for (size_t i = 7; i < 9; ++i) apply_live_event(snap, live, stream[i]);
    EXPECT_EQ(summary(build_feed(snap, live)),
              (V{"user:Read budget.xlsx", "reasoning:Need the file.", "assistant:Let me look.", "working"}));
}

TEST(ShellFeed, EndsWithToolCardsAndTheAnswerLikeTheStoredLog) {
    FeedSnapshot snap = snapshot({run("run_1")});
    LiveText live;
    for (Apply a : replay(snap, live, recorded_stream())) EXPECT_EQ(a, Apply::ok);
    const auto items = build_feed(snap, live);
    EXPECT_EQ(summary(items), (V{"user:Read budget.xlsx", "reasoning:Need the file.", "assistant:Let me look.",
                                 "tool:files.read:ok", "assistant:The travel budget is 48 000 CZK."}));
    const FeedItem& tool = items[3];
    EXPECT_EQ(tool.risk, "read");
    EXPECT_EQ(tool.args, json({{"path", "budget.xlsx"}}));
    EXPECT_EQ(tool.result->content, "Travel: 48 000 CZK");
    // Opening the Thread later folds the stored log into the same feed (design D13).
    RunInfo stored_run = run("run_1", "succeeded");
    stored_run.events = snap.runs[0].events;
    EXPECT_EQ(summary(build_feed(snapshot({stored_run}))), summary(items));
}

TEST(ShellFeed, IgnoresEventsAlreadyInTheSnapshotAndOfOtherThreads) {
    const auto stream = recorded_stream();
    FeedSnapshot snap = snapshot({run("run_1")});
    LiveText live;
    replay(snap, live, stream);
    const size_t before = snap.runs[0].events.size();
    LiveText again;
    replay(snap, again, stream);
    EXPECT_EQ(snap.runs[0].events.size(), before);
    LiveRunEvent other = stream[1];
    other.thread_id = "other";
    other.seq = 99;
    EXPECT_EQ(apply_live_event(snap, again, other), Apply::ok);
    EXPECT_EQ(snap.runs[0].events.size(), before);
}

TEST(ShellFeed, MissedEventsAskForANewSnapshot) {
    const auto stream = recorded_stream();
    FeedSnapshot snap = snapshot({run("run_1")});
    LiveText live;
    EXPECT_EQ(apply_live_event(snap, live, stream[0]), Apply::ok);
    // The user message (seq 2) went by while a snapshot was loading: the answer's events have a gap.
    EXPECT_EQ(apply_live_event(snap, live, stream[2]), Apply::refetch);
    // Streaming text of a Run the snapshot does not have yet is kept for it.
    LiveRunEvent other = stream[5];
    other.run_id = "run_new";
    FeedSnapshot without = snapshot({});
    EXPECT_EQ(apply_live_event(without, live, other), Apply::refetch);
    without.runs.push_back(run("run_new", "running"));
    EXPECT_EQ(summary(build_feed(without, live)), (V{"assistant*:Let me "}));
}

TEST(ShellFeed, ApprovalCardAndEditedArguments) {
    Recorder ev{"run_2"};
    FeedSnapshot snap = snapshot({run("run_2", "running")});
    LiveText live;
    const json approval = {{"tool", "mail.send"}, {"args", {{"to", "a@b.cz"}}}, {"risk", "external"}, {"rationale", "asked"}};
    replay(snap, live,
           {ev("message", {{"role", "user"}, {"content", "Send it"}}),
            ev("tool_call", {{"call_id", "m1"}, {"tool", "mail.send"}, {"args", {{"to", "a@b.cz"}}}, {"rationale", "asked"},
                             {"risk", "external"}, {"decision", "approval"}, {"reason", "needs approval"}}),
            ev("action.created", {{"id", "act_1"}, {"kind", "approval"}, {"call_id", "m1"}, {"payload", approval}}),
            ev("run.state", {{"state", "interrupted"}, {"reason", ""}})});
    EXPECT_EQ(summary(build_feed(snap)), (V{"user:Send it", "tool:mail.send:pending", "action:approval:open"}));
    V kinds;
    for (const auto& e : snap.runs[0].events) kinds.push_back(e.kind);
    EXPECT_EQ(kinds, (V{"message", "tool_call", "interrupt", "state"}));  // as the stored log has them

    replay(snap, live,
           {ev("action.resolved", {{"id", "act_1"}, {"resolution", {{"kind", "approve_edited"}, {"args", {{"to", "c@d.cz"}}}}}}),
            ev("activity", {{"text", "The user edited the arguments of mail.send before approving it."},
                            {"before", {{"to", "a@b.cz"}}},
                            {"after", {{"to", "c@d.cz"}}}}),
            ev("run.state", {{"state", "running"}, {"reason", ""}}),
            ev("tool_result", {{"call_id", "m1"}, {"tool", "mail.send"}, {"ok", true}, {"content", "sent"}})});
    const auto items = build_feed(snap);
    EXPECT_EQ(summary(items), (V{"user:Send it", "tool:mail.send:ok:edited", "action:approval:resolved", "activity", "working"}));
    EXPECT_EQ(items[1].args, json({{"to", "c@d.cz"}}));
}

// fix-tool-waits 2.1: the Approval of an interrupted subagent is a card right after the call that started it.
TEST(ShellFeed, ChildRunApprovalIsACardUnderTheCallThatStartedTheSubagent) {
    FeedSnapshot snap = snapshot({run("run_p", "interrupted")});
    snap.runs[0].events = {
        {1, "", "message", {{"role", "user"}, {"content", "Send it"}}},
        {2, "", "tool_call", {{"call_id", "c1"}, {"tool", "delegate"}, {"args", json::object()}, {"decision", "allow"}}},
        {3, "", "subagent", {{"call_id", "c1"}, {"child_run_id", "run_c"}, {"task", "send the note"}}},
        {4, "", "tool_call", {{"call_id", "c2"}, {"tool", "find_tools"}, {"args", json::object()}, {"decision", "allow"}}},
    };
    RunInfo child = run("run_c", "interrupted");
    child.parent_run_id = "run_p";
    snap.subagents = {child};
    ActionItem a;
    a.id = "act_c";
    a.thread_id = T;
    a.run_id = "run_c";
    a.kind = "approval";
    a.call_id = "m1";
    a.payload = {{"tool", "mail.send"}, {"args", {{"to", "a@b.cz"}}}, {"risk", "external"}, {"rationale", "asked"}};
    a.created_at = "2026-10-23T10:00:05Z";
    snap.actions = {a};
    const auto items = build_feed(snap);
    EXPECT_EQ(summary(items), (V{"user:Send it", "tool:delegate:pending", "action:approval:open", "tool:find_tools:pending"}));
    EXPECT_EQ(items[2].run_id, "run_c");
    EXPECT_EQ(items[2].action.id, "act_c");

    // Answered: the card leaves the feed, and the Run waits for a slot to continue (Runs Waiting For A Slot).
    snap.actions[0].resolved_at = "2026-10-23T10:01:00Z";
    EXPECT_EQ(summary(build_feed(snap)), (V{"user:Send it", "tool:delegate:pending", "tool:find_tools:pending", "working"}));

    // A subagent whose call is not in the feed: the card is still drawn, at the end.
    snap.actions[0].resolved_at.clear();
    snap.runs[0].events.erase(snap.runs[0].events.begin() + 2);
    EXPECT_EQ(summary(build_feed(snap)), (V{"user:Send it", "tool:delegate:pending", "tool:find_tools:pending", "action:approval:open"}));
}

TEST(ShellFeed, StandaloneActionItemsFollowTheConversation) {
    FeedSnapshot snap = snapshot({});
    ActionItem a;
    a.id = "act_s";
    a.thread_id = T;
    a.kind = "question";
    a.payload = {{"prompt", "Connect your mailbox"}, {"choices", {"Connect", "Not now"}}, {"free_text", false}};
    a.raised_by = "dev.test";
    snap.actions.push_back(a);
    EXPECT_EQ(summary(build_feed(snap)), (V{"action:question:open"}));
    LiveText live;
    LiveRunEvent created{"action.created", "", T, 0, "", {{"id", "act_t"}}};
    EXPECT_EQ(apply_live_event(snap, live, created), Apply::refetch);
    LiveRunEvent resolved{"action.resolved", "", T, 0, "x", {{"id", "act_s"}, {"resolution", {{"kind", "answer"}, {"answer", "Connect"}}}}};
    EXPECT_EQ(apply_live_event(snap, live, resolved), Apply::ok);
    EXPECT_EQ(summary(build_feed(snap)), (V{"action:question:resolved"}));
}

TEST(ShellFeed, ModelAccessErrorIsTheLatestError) {
    Recorder ev{"run_3"};
    FeedSnapshot snap = snapshot({run("run_3", "running")});
    LiveText live;
    replay(snap, live,
           {ev("message", {{"role", "user"}, {"content", "go"}}),
            ev("error", {{"code", "QUOTA_EXCEEDED"}, {"message", "quota"}, {"reason", "quota"}, {"reset_at", "2026-11-01T00:00:00Z"}}),
            ev("run.state", {{"state", "failed"}, {"reason", "quota"}})});
    EXPECT_EQ(summary(build_feed(snap)), (V{"user:go", "error:QUOTA_EXCEEDED"}));
    const auto err = latest_error(snap);
    ASSERT_TRUE(err);
    EXPECT_EQ(err->run_id, "run_3");
    EXPECT_EQ(err->error, (RunError{"QUOTA_EXCEEDED", "quota", "quota", std::nullopt, "2026-11-01T00:00:00Z"}));
}

TEST(ShellFeed, StoppedByTheUserAndUnknownRuns) {
    FeedSnapshot snap = snapshot({run("run_4", "running")});
    LiveText live;
    apply_live_event(snap, live, {"text.delta", "run_4", T, 0, "", {{"text", "half"}}});
    apply_live_event(snap, live, {"run.state", "run_4", T, 7, "", {{"state", "cancelled"}, {"reason", "cancelled by user"}}});
    EXPECT_EQ(summary(build_feed(snap, live)), (V{"stopped:true"}));
    EXPECT_FALSE(latest_error(snap));
    FeedSnapshot empty = snapshot({});
    EXPECT_EQ(apply_live_event(empty, live, {"run.state", "run_new", T, 1, "", {{"state", "queued"}}}), Apply::refetch);
}

TEST(ShellFeed, ActivityRailGroupsParallelSubagents) {
    RunInfo parent = run("run_p", "running");
    auto msg = [](long long seq, std::vector<std::string> ids) {
        json calls = json::array();
        for (auto& id : ids) calls.push_back({{"id", id}});
        return StoredEvent{seq, "", "message", {{"role", "assistant"}, {"content", ""}, {"tool_calls", calls}}};
    };
    auto sub = [](long long seq, const char* call, const char* child, const char* task) {
        return StoredEvent{seq, "", "subagent", {{"call_id", call}, {"child_run_id", child}, {"task", task}}};
    };
    parent.events = {msg(1, {"s1", "s2", "s3"}), sub(2, "s1", "c1", "A"), sub(3, "s2", "c2", "B"), sub(4, "s3", "c3", "C"),
                     msg(5, {"s4"}), sub(6, "s4", "c4", "D")};
    auto child = [](const char* id, const char* state, long long active_ms) {
        RunInfo r = run(id, state);
        r.parent_run_id = "run_p";
        r.active_ms = active_ms;
        r.started_at = "2026-10-23T10:00:00Z";
        return r;
    };
    FeedSnapshot snap = snapshot({parent});
    snap.subagents = {child("c1", "succeeded", 4000), child("c2", "running", 0), child("c3", "failed", 1500),
                      child("c4", "queued", 0)};
    const auto groups = build_rail(snap, *iso_millis("2026-10-23T10:00:10Z"));
    std::vector<V> got;
    for (const auto& g : groups) {
        V v;
        for (const auto& e : g.entries) v.push_back(e.task + ":" + e.state);
        got.push_back(v);
    }
    EXPECT_EQ(got, (std::vector<V>{{"A:succeeded", "B:running", "C:failed"}, {"D:queued"}}));
    EXPECT_EQ(groups[0].entries[0].duration_ms, 4000);
    EXPECT_EQ(groups[0].entries[1].duration_ms, 10000);

    FeedSnapshot s2 = snapshot({run("run_p")});
    RunInfo c1 = run("c1", "running");
    c1.parent_run_id = "run_p";
    s2.subagents = {c1};
    LiveText live;
    EXPECT_EQ(apply_live_event(s2, live, {"run.state", "c1", T, 3, "", {{"state", "succeeded"}, {"reason", ""}}}), Apply::ok);
    EXPECT_EQ(s2.subagents[0].state, "succeeded");
}

TEST(ShellFeed, ChildProgressIsKeptInTheLiveSnapshot) {
    FeedSnapshot snap = snapshot({run("parent", "running")});
    RunInfo child = run("child", "running");
    child.parent_run_id = "parent";
    child.events.push_back({1, "", "state", {{"state", "running"}}});
    snap.subagents.push_back(child);
    LiveText live;
    const LiveRunEvent event{"progress", "child", T, 2, "", {{"active_tools", 2}}};
    EXPECT_EQ(apply_live_event(snap, live, event), Apply::ok);
    ASSERT_EQ(snap.subagents[0].events.size(), 2u);
    EXPECT_EQ(snap.subagents[0].events.back().kind, "progress");
    EXPECT_EQ(jint(snap.subagents[0].events.back().payload, "active_tools"), 2);
}

TEST(ShellFeed, ChildProgressCoalescesGapsAndIgnoresOlderEvents) {
    FeedSnapshot snap = snapshot({run("parent", "running")});
    RunInfo child = run("child", "running");
    child.parent_run_id = "parent";
    child.events.push_back({1, "", "state", {{"state", "running"}}});
    snap.subagents.push_back(child);
    LiveText live;
    EXPECT_EQ(apply_live_event(snap, live, {"progress", "child", T, 3, "", {{"active_tools", 1}}}), Apply::ok);
    EXPECT_EQ(apply_live_event(snap, live, {"progress", "child", T, 2, "", {{"active_tools", 9}}}), Apply::ok);
    ASSERT_EQ(snap.subagents[0].events.size(), 2u);
    EXPECT_EQ(jint(snap.subagents[0].events.back().payload, "active_tools"), 1);
}

TEST(ShellFeed, WorkingIndicatorUsesTheLatestBoundedToolProgress) {
    RunInfo running = run("parent", "running");
    running.events = {{1, "", "progress", {{"active_tools", 2}}}};
    FeedSnapshot snap = snapshot({running});
    auto items = build_feed(snap);
    ASSERT_FALSE(items.empty());
    ASSERT_EQ(items.back().type, ItemType::working);
    EXPECT_EQ(items.back().text, "feed.working_tools|2");
    LiveText live;
    EXPECT_EQ(apply_live_event(snap, live, {"progress", "parent", T, 2, "", {{"active_tools", 0}}}), Apply::ok);
    items = build_feed(snap);
    ASSERT_FALSE(items.empty());
    ASSERT_EQ(items.back().type, ItemType::working);
    EXPECT_TRUE(items.back().text.empty());
}

// fix-mail-search-and-run-order D3: a Run without a slot is queued in the feed, also once its question is answered.
TEST(ShellFeed, ARunWithoutASlotIsShownAsQueued) {
    auto items = build_feed(snapshot({run("r", "queued")}));
    ASSERT_FALSE(items.empty());
    EXPECT_EQ(items.back().type, ItemType::working);
    EXPECT_EQ(items.back().text, "feed.queued");

    FeedSnapshot snap = snapshot({run("r", "interrupted")});
    ActionItem a;
    a.id = "act_1";
    a.run_id = "r";
    a.kind = "question";
    snap.actions = {a};
    for (const auto& i : build_feed(snap)) EXPECT_NE(i.type, ItemType::working);
    snap.actions[0].resolved_at = T;
    items = build_feed(snap);
    ASSERT_FALSE(items.empty());
    EXPECT_EQ(items.back().type, ItemType::working);
    EXPECT_EQ(items.back().text, "feed.queued");
}

TEST(ShellFeed, WorkingIndicatorShowsOnlyRecognizedModelProgress) {
    RunInfo running = run("parent", "running");
    running.events = {{1, "", "progress", {{"active_tools", 0}, {"phase", "model"}}}};
    FeedSnapshot snap = snapshot({running});
    auto items = build_feed(snap);
    ASSERT_FALSE(items.empty());
    ASSERT_EQ(items.back().type, ItemType::working);
    EXPECT_EQ(items.back().text, "feed.working_model");
    LiveText live;
    EXPECT_EQ(apply_live_event(snap, live, {"progress", "parent", T, 2, "", {{"active_tools", 0}, {"phase", "secret"}}}), Apply::ok);
    items = build_feed(snap);
    ASSERT_FALSE(items.empty());
    EXPECT_TRUE(items.back().text.empty());
}

TEST(ShellFeed, RailShowsEachActiveChildsToolProgress) {
    RunInfo parent = run("parent", "running");
    parent.events = {{1, "", "subagent", {{"call_id", "a"}, {"child_run_id", "child"}, {"task", "Check"}}}};
    RunInfo child = run("child", "running");
    child.parent_run_id = "parent";
    child.events = {{1, "", "progress", {{"active_tools", 2}}}};
    FeedSnapshot snap = snapshot({parent});
    snap.subagents = {child};
    auto groups = build_rail(snap, 0);
    ASSERT_EQ(groups.size(), 1u);
    ASSERT_EQ(groups[0].entries.size(), 1u);
    EXPECT_EQ(groups[0].entries[0].active_tools, 2);
    snap.subagents[0].events.push_back({2, "", "progress", {{"active_tools", 0}, {"phase", "model"}}});
    groups = build_rail(snap, 0);
    EXPECT_TRUE(groups[0].entries[0].model_active);
    snap.subagents[0].state = "failed";
    groups = build_rail(snap, 0);
    EXPECT_EQ(groups[0].entries[0].active_tools, 0);
    EXPECT_FALSE(groups[0].entries[0].model_active);
}

TEST(ShellFeed, SnapshotFromJson) {
    const json j = {{"entry", {{"id", T}, {"title", "Budget"}, {"pinned", true}, {"origin", {{"kind", "trigger"}}}}},
                    {"runs", {{{"id", "r1"}, {"state", "running"}, {"events", {{{"seq", 1}, {"kind", "message"},
                                                                                {"payload", {{"role", "user"}, {"content", "hi"}}}}}}}}},
                    {"actions", {{{"id", "a1"}, {"kind", "approval"}, {"run_id", "r1"}}}},
                    {"queued", {{{"id", 3}, {"text", "next"}, {"mode", "queue"}}}}};
    const FeedSnapshot s = snapshot_from(j);
    EXPECT_EQ(s.entry.title, "Budget");
    EXPECT_TRUE(s.entry.pinned);
    EXPECT_EQ(s.entry.origin_kind, "trigger");
    ASSERT_EQ(s.runs.size(), 1u);
    EXPECT_EQ(s.runs[0].events[0].payload["content"], "hi");
    EXPECT_EQ(s.actions[0].kind, "approval");
    EXPECT_EQ(s.queued[0].text, "next");
    EXPECT_TRUE(active_run(s));
    EXPECT_EQ(snapshot_from(json::array()).runs.size(), 0u);  // malformed: empty
}

TEST(ShellModel, IsoTimestamps) {
    EXPECT_EQ(iso_millis("1970-01-01T00:00:00Z"), 0);
    EXPECT_EQ(iso_millis("1970-01-01T00:00:01.5Z"), 1500);
    EXPECT_EQ(iso_millis("2026-10-23T12:00:00+02:00"), iso_millis("2026-10-23T10:00:00Z"));
    EXPECT_EQ(iso8601_utc_ms(*iso_millis("2026-02-28T23:59:59.123Z")), "2026-02-28T23:59:59.123Z");
    EXPECT_EQ(iso8601_utc_ms(*iso_millis("2024-02-29T00:00:00Z")), "2024-02-29T00:00:00.000Z");
    EXPECT_FALSE(iso_millis(""));
    EXPECT_FALSE(iso_millis("2026-13-01T00:00:00Z"));
    EXPECT_FALSE(iso_millis("2026-10-23T10:00:00Zjunk"));
    EXPECT_FALSE(iso_millis("2026-10-23"));        // a plain date is a day, not a moment
    EXPECT_FALSE(iso_millis("2026-10-23T10:00Z"));  // nor is a time without seconds
}

// ---- Thread list (inbox-model.test.ts) ----

namespace {

ThreadEntry entry(const std::string& id, const std::string& last_activity = "2026-10-23T10:00:00.000Z") {
    ThreadEntry e;
    e.id = id;
    e.title = id;
    e.last_activity = last_activity;
    e.created_at = "2026-10-01T10:00:00.000Z";
    return e;
}

V ids(const std::vector<ThreadEntry>& list) {
    V v;
    for (const auto& e : list) v.push_back(e.id);
    return v;
}

}  // namespace

TEST(ShellInbox, FiledThreadsStayInSmartViews) {
    ThreadEntry filed = entry("a");
    filed.folder_id = "f1";
    filed.unread = filed.has_action = filed.running = true;
    for (const char* v : {"unread", "action", "running", "all", "folder:f1"}) EXPECT_TRUE(belongs_to(filed, v)) << v;
    EXPECT_FALSE(belongs_to(filed, "inbox"));
    EXPECT_FALSE(belongs_to(filed, "folder:f2"));
}

TEST(ShellInbox, ArchiveLeavesActionView) {
    ThreadEntry a = entry("a");
    a.archived = a.unread = a.has_action = true;
    a.folder_id = "f1";
    EXPECT_TRUE(belongs_to(a, "archive"));
    for (const char* v : {"all", "unread", "inbox", "folder:f1"}) EXPECT_FALSE(belongs_to(a, v)) << v;
    EXPECT_TRUE(belongs_to(a, "action"));
}

// add-chats-in-inbox D2: a Chat entry is in Unread, All, the Inbox, folders and the Archive, never in Action or Running.
TEST(ShellInbox, ChatEntriesInViews) {
    ThreadEntry c = entry("chat:c1");
    c.kind = "chat";
    c.unread = true;
    c.has_action = c.running = true;  // never set by the host for a Chat; still kept out of these views
    EXPECT_EQ(c.chat_id(), "c1");
    for (const char* v : {"unread", "all", "inbox"}) EXPECT_TRUE(belongs_to(c, v)) << v;
    for (const char* v : {"action", "running", "archive"}) EXPECT_FALSE(belongs_to(c, v)) << v;
    c.folder_id = "f1";
    EXPECT_TRUE(belongs_to(c, "folder:f1"));
    EXPECT_FALSE(belongs_to(c, "inbox"));
    c.archived = true;
    EXPECT_TRUE(belongs_to(c, "archive"));
    EXPECT_EQ(entry("t").chat_id(), "");
}

TEST(ShellInbox, OrderingAndLiveUpdates) {
    std::vector<ThreadEntry> list = {entry("old", "2026-10-20T00:00:00Z"), entry("new", "2026-10-23T00:00:00Z"),
                                     entry("pin", "2026-01-01T00:00:00Z")};
    list[2].pinned = true;
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) { return compare_entries(a, b) < 0; });
    EXPECT_EQ(ids(list), (V{"pin", "new", "old"}));

    std::vector<ThreadEntry> l = {entry("b", "2026-10-22T00:00:00Z"), entry("c", "2026-10-21T00:00:00Z")};
    apply_entry(l, entry("a", "2026-10-23T00:00:00Z"), "all");
    EXPECT_EQ(ids(l), (V{"a", "b", "c"}));
    apply_entry(l, entry("c", "2026-10-24T00:00:00Z"), "all");
    EXPECT_EQ(ids(l), (V{"c", "a", "b"}));
    ThreadEntry archived = entry("a");
    archived.archived = true;
    apply_entry(l, archived, "all");
    EXPECT_EQ(ids(l), (V{"c", "b"}));

    std::vector<ThreadEntry> page = {entry("a", "2026-10-23T00:00:00Z")};
    apply_entry(page, entry("z", "2020-01-01T00:00:00Z"), "all", true);  // older than the loaded page, more to come
    EXPECT_EQ(ids(page), (V{"a"}));
    apply_entry(page, entry("z", "2020-01-01T00:00:00Z"), "all");  // the whole view is loaded
    EXPECT_EQ(ids(page), (V{"a", "z"}));
}

TEST(ShellInbox, DateGroupsInLocalTime) {
    // Thursday 23 October 2026, 15:00 local time.
    const long long now = local_millis(2026, 10, 23, 15);
    auto at = [](int m, int d, int h, int mi) { return iso8601_utc_ms(local_millis(2026, m, d, h, mi)); };
    EXPECT_EQ(date_group(false, at(10, 23, 0, 5), now), Group::today);
    EXPECT_EQ(date_group(false, at(10, 22, 23, 59), now), Group::yesterday);
    EXPECT_EQ(date_group(false, at(10, 20, 9, 0), now), Group::this_week);   // Tuesday
    EXPECT_EQ(date_group(false, at(10, 19, 0, 1), now), Group::this_week);   // Monday
    EXPECT_EQ(date_group(false, at(10, 18, 23, 0), now), Group::last_week);  // Sunday
    EXPECT_EQ(date_group(false, at(10, 12, 8, 0), now), Group::last_week);
    EXPECT_EQ(date_group(false, at(10, 3, 8, 0), now), Group::this_month);
    EXPECT_EQ(date_group(false, at(9, 30, 8, 0), now), Group::older);
    EXPECT_EQ(date_group(true, "2020-01-01T00:00:00Z", now), Group::pinned);
    EXPECT_EQ(date_group(false, "garbage", now), Group::older);
}

TEST(ShellInbox, ListRowsWithPinnedAndCollapsedGroups) {
    const long long now = local_millis(2026, 10, 23, 15);
    std::vector<ThreadEntry> entries = {entry("p", "2020-01-01T00:00:00Z"), entry("t", iso8601_utc_ms(local_millis(2026, 10, 23, 9)))};
    entries[0].pinned = true;
    V got;
    for (const auto& r : list_rows(entries, now, {}))
        got.push_back(r.kind == ListRow::header ? std::string("[") + group_key(r.group) + "]" : r.item->id);
    EXPECT_EQ(got, (V{"[pinned]", "p", "[today]", "t"}));

    EXPECT_EQ(collapsed_by_default(), (std::set<Group>{Group::last_week, Group::this_month, Group::older}));
    const auto rows = list_rows({entry("o", "2020-01-01T00:00:00Z")}, now, collapsed_by_default());
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].kind, ListRow::header);
    EXPECT_EQ(rows[0].group, Group::older);
    EXPECT_EQ(rows[0].count, 1u);
    EXPECT_TRUE(rows[0].collapsed);
}

TEST(ShellInbox, TenThousandThreadsGroupQuickly) {
    const long long now = local_millis(2026, 10, 23, 15);
    std::vector<ThreadEntry> entries;
    for (int i = 0; i < 10000; ++i) entries.push_back(entry("t" + std::to_string(i), iso8601_utc_ms(now - i * 1000LL)));
    const auto started = std::chrono::steady_clock::now();
    const auto rows = list_rows(entries, now, {});
    EXPECT_LT(std::chrono::steady_clock::now() - started, std::chrono::milliseconds(500));
    EXPECT_EQ(rows.size(), 10001u);  // all today
}

// ---- routes, shortcuts, status, formatting ----

TEST(ShellRoutes, ParsesAndCanonicalises) {
    EXPECT_EQ(parse_route("#/inbox")->view, "inbox");
    EXPECT_EQ(parse_route("inbox/unread/")->hash, "#/inbox/unread");
    EXPECT_EQ(parse_route("/inbox/folder/f_1")->view, "folder:f_1");
    EXPECT_FALSE(parse_route("#/inbox/bogus"));
    EXPECT_FALSE(parse_route("#/inbox/folder/bad id"));
    EXPECT_EQ(parse_route("#/threads/new")->name, RouteName::new_thread);
    const auto t = parse_route("#/threads/thr_9?msg=run_2:14");
    ASSERT_TRUE(t);
    EXPECT_EQ(t->name, RouteName::thread);
    EXPECT_EQ(t->thread_id, "thr_9");
    EXPECT_EQ(t->msg, (MessageRef{"run_2", 14}));
    EXPECT_EQ(t->hash, "#/threads/thr_9?msg=run_2:14");
    EXPECT_FALSE(parse_route("#/threads/thr_9?msg=bad")->msg);
    EXPECT_EQ(parse_route(" about ")->name, RouteName::about);
    EXPECT_EQ(parse_route("#/settings")->name, RouteName::settings);
    EXPECT_EQ(parse_route("#/settings/telemetry")->name, RouteName::telemetry);
    EXPECT_EQ(parse_route("/settings/telemetry/")->hash, "#/settings/telemetry");
    // Settings Navigation: one route per section; anything else is not a route.
    EXPECT_EQ(parse_route("#/settings/meetings")->name, RouteName::settings);
    EXPECT_EQ(parse_route("#/settings/meetings")->section, "meetings");
    EXPECT_EQ(parse_route("/settings/daily_report/")->hash, "#/settings/daily_report");
    EXPECT_TRUE(parse_route("#/settings")->section.empty());
    EXPECT_FALSE(parse_route("#/settings/Other-1"));
    EXPECT_FALSE(parse_route("#/settings/a/b"));
    EXPECT_EQ(parse_route("#/status")->hash, "#/status");
    EXPECT_FALSE(parse_route(""));
    EXPECT_FALSE(parse_route("#/nowhere"));
    EXPECT_FALSE(parse_route("#/threads/a/b"));
    // No Chats-only view (fold-chats-into-inbox D1): an old #/chats link opens the Inbox; a Chat opens in the reading
    // pane (add-chats-in-inbox D3).
    const auto chats = parse_route("#/chats");
    ASSERT_TRUE(chats);
    EXPECT_EQ(chats->name, RouteName::inbox);
    EXPECT_EQ(chats->view, "inbox");
    EXPECT_EQ(chats->hash, "#/inbox");
    const auto chat = parse_route("/chats/c5471342-f776-4692-b670-3f020d811eb1/");
    ASSERT_TRUE(chat);
    EXPECT_EQ(chat->name, RouteName::chat);
    EXPECT_EQ(chat->thread_id, "c5471342-f776-4692-b670-3f020d811eb1");
    EXPECT_EQ(chat->hash, "#/chats/c5471342-f776-4692-b670-3f020d811eb1");
    EXPECT_FALSE(parse_route("#/chats/bad id"));
    EXPECT_FALSE(parse_route("#/chats/a/b"));
}

TEST(ShellShortcuts, Catalogue) {
    using ui::KeyEvent;
    const KeyContext none, typing{true, false, false}, list{false, true, false}, open{false, false, true};
    EXPECT_EQ(command_for(KeyEvent{ui::kKeyN, false, true, false}, typing), Command::new_thread);
    EXPECT_EQ(command_for(KeyEvent{ui::kKeyComma, false, true, false}, none), Command::settings);
    EXPECT_EQ(command_for(KeyEvent{ui::kKeySlash, false, true, false}, none), Command::help);
    EXPECT_FALSE(command_for(KeyEvent{ui::kKeyN, false, true, true}, none));  // AltGr
    EXPECT_FALSE(command_for(KeyEvent{ui::kKeyE, false, false, false}, typing));
    EXPECT_FALSE(command_for(KeyEvent{ui::kKeyE, false, false, false}, none));
    EXPECT_EQ(command_for(KeyEvent{ui::kKeyE, false, false, false}, list), Command::archive);
    EXPECT_FALSE(command_for(KeyEvent{ui::kKeyE, true, false, false}, list));
    EXPECT_EQ(command_for(KeyEvent{ui::kKeyU, false, false, false}, open), Command::mark_unread);
    EXPECT_EQ(command_for(KeyEvent{ui::kKeyDelete, false, false, false}, open), Command::remove);
    EXPECT_EQ(command_for(KeyEvent{ui::kKeyDown, false, false, false}, list), Command::next);
    EXPECT_FALSE(command_for(KeyEvent{ui::kKeyDown, false, false, false}, open));
    EXPECT_EQ(command_for(KeyEvent{ui::kKeyEnter, false, false, false}, list), Command::open);
    EXPECT_EQ(command_for(KeyEvent{ui::kKeyEscape, false, false, false}, open), Command::back);
    EXPECT_FALSE(command_for(KeyEvent{ui::kKeyEscape, false, false, false}, typing));
    const ui::Strings en = ui::load_bundle("en");
    for (const auto& c : catalogue()) EXPECT_TRUE(en.has(c.label_key)) << c.label_key;
}

TEST(ShellDerive, StatusDerivations) {
    json s = {{"version", json::object()},
              {"auth", {{"state", "signed_in"}}},
              {"control_plane", {{"configured", true}, {"connected", true}}},
              {"background", {{"battery_saver", true}}},
              {"storage", {{"read_only", true}, {"degraded", true}}},
              {"mcp",
               {{{"name", "A"}, {"state", "connected"}, {"usable_tools", 3}},
                {{"name", "B"}, {"state", "failed"}, {"usable_tools", 2}},
                {{"name", "C"}, {"state", "idle"}, {"usable_tools", 1}, {"warning", "no usable tools: x"}}}}};
    EXPECT_TRUE(is_app_status(s));
    EXPECT_EQ(connection_kind(s), "connected");
    EXPECT_EQ(banners(s), (std::vector<BannerSpec>{{"storage_degraded", "warning"}}));
    EXPECT_EQ(deferral_reasons(s), (V{"battery_saver"}));
    const McpHealth h = mcp_health(s);
    EXPECT_EQ(h.total, 3u);
    EXPECT_EQ(h.healthy, 1u);
    EXPECT_EQ(h.usable_tools, 4);
    EXPECT_EQ(h.tone, "bad");
    s["control_plane"]["locked"] = true;
    s["auth"]["state"] = "sign_in_required";
    EXPECT_EQ(connection_kind(s), "locked");
    EXPECT_EQ(banners(s)[0], (BannerSpec{"locked", "error"}));
    EXPECT_EQ(banners(s)[1], (BannerSpec{"sign_in_required", "warning"}));
    s["control_plane"]["configured"] = false;
    EXPECT_EQ(connection_kind(s), "not_configured");
    EXPECT_FALSE(is_app_status(json::object()));
    EXPECT_EQ(mcp_health(json::object()).tone, "");
}

TEST(ShellDerive, PendingRemoteRemovalIsVisibleOnFirstRun) {
    json status = {{"storage", {{"pending_remote_removals", 2}}},
                   {"control_plane", {{"configured", true}}}, {"auth", {{"state", "sign_in_required"}}}};
    const auto notices = banners(status);
    EXPECT_NE(std::find(notices.begin(), notices.end(), BannerSpec{"remote_removal_pending", "warning"}), notices.end());
    status["storage"]["pending_remote_removals"] = 0;
    const auto cleared = banners(status);
    EXPECT_EQ(std::find(cleared.begin(), cleared.end(), BannerSpec{"remote_removal_pending", "warning"}), cleared.end());
}

TEST(ShellFormat, PercentSnippetsAndAboutText) {
    EXPECT_EQ(format_percent(0.42), "42%");
    EXPECT_EQ(format_percent(0.045, ','), "4,5%");
    EXPECT_EQ(format_percent(0), "0%");
    EXPECT_EQ(format_percent(1.5), "150%");
    using P = std::vector<SnippetPart>;
    EXPECT_EQ(snippet_parts("the [[budget]] for [[Q3]]"), (P{{"the ", false}, {"budget", true}, {" for ", false}, {"Q3", true}}));
    EXPECT_EQ(snippet_parts("[[x]]"), (P{{"x", true}}));
    EXPECT_EQ(snippet_parts("no marks [[open"), (P{{"no marks [[open", false}}));
    EXPECT_TRUE(snippet_parts("").empty());
    EXPECT_EQ(about_text({{"version", "1.2.3"}, {"channel", "stable"}, {"commit", "abc"}, {"pid", 42}}),
              "Skowork 1.2.3\nChannel: stable\nCommit: abc\nProcess ID: 42");
}

TEST(ShellFormat, SizesDurationsAndRelativeTimes) {
    {
        const ui::Strings en = ui::load_bundle("en"), cs = ui::load_bundle("cs"), de = ui::load_bundle("de");
        EXPECT_EQ(format_bytes(1536, en), u"1.5 KB");
        EXPECT_EQ(format_bytes(1536, de, ','), u"1,5 KB");
        EXPECT_EQ(format_bytes(1536, cs, ','), u"1,5 kB");  // the Czech unit symbol
        EXPECT_EQ(format_bytes(512, en), u"512 B");
        EXPECT_EQ(format_bytes(200.0 * 1024 * 1024, en), u"200 MB");
        EXPECT_EQ(format_bytes(3.0 * 1024 * 1024 * 1024, cs, ','), u"3,0 GB");
        EXPECT_EQ(format_duration(45, en), u"45 s");
        EXPECT_EQ(format_duration(61, en), u"2 min");
        EXPECT_EQ(format_duration(3900, en), u"1 h 5 min");
        EXPECT_EQ(format_elapsed(185000, en), u"3 min 5 s");
        EXPECT_EQ(format_elapsed(3720000, en), u"1 h 2 min");
        EXPECT_EQ(format_call_time(1440, en), u"1.4 s");
        EXPECT_EQ(format_call_time(1440, en, ','), u"1,4 s");
        EXPECT_EQ(format_call_time(30, en), u"0.0 s");
        EXPECT_EQ(format_call_time(9940, en), u"9.9 s");
        EXPECT_EQ(format_call_time(12000, en), u"12 s");
        EXPECT_EQ(format_minutes(15, en), u"15 min");
        // The short units read the same in every language.
        for (const ui::Strings* s : {&cs, &de}) {
            EXPECT_EQ(format_duration(3900, *s), u"1 h 5 min");
            EXPECT_EQ(format_elapsed(185000, *s), u"3 min 5 s");
            EXPECT_EQ(format_call_time(1440, *s, ','), u"1,4 s");
        }
    }
    // Context shares add up to 100 with the free rest (Status Bar context breakdown).
    EXPECT_EQ(whole_shares({40, 120, 460}, 1000), (std::vector<int>{4, 12, 46, 38}));
    EXPECT_EQ(whole_shares({1, 1, 1}, 3), (std::vector<int>{34, 33, 33, 0}));
    EXPECT_EQ(whole_shares({500, 600, 0}, 1000), (std::vector<int>{45, 55, 0, 0}));  // over the capacity: no free share
    EXPECT_TRUE(whole_shares({1}, 0).empty());
    EXPECT_EQ(short_commit("0123456789abcdef"), "01234567");
    EXPECT_EQ(display_user({{"name", "Jana"}, {"email", "jana@x.cz"}}), "Jana (jana@x.cz)");
    EXPECT_EQ(display_user(" bob "), "bob");
    const auto segs = usage_segments({{"a", 10}, {"b", 30}, {"c", 0}}, 100, 6);
    ASSERT_EQ(segs.size(), 2u);
    EXPECT_EQ(segs[0].name, "b");
    EXPECT_DOUBLE_EQ(segs[0].fraction, 0.3);

    const ui::Strings en = ui::load_bundle("en"), cs = ui::load_bundle("cs");
    const long long now = *iso_millis("2026-10-23T15:00:00Z");
    auto date = [](long long) { return std::u16string(u"DATE"); };
    EXPECT_EQ(format_relative("2026-10-23T14:59:30Z", now, en, date), u"now");
    EXPECT_EQ(format_relative("2026-10-23T14:55:00Z", now, en, date), u"5 min ago");
    EXPECT_EQ(format_relative("2026-10-22T15:00:00Z", now, en, date), u"yesterday");
    EXPECT_EQ(format_relative("2026-10-20T15:00:00Z", now, cs, date), u"před 3 dny");
    EXPECT_EQ(format_relative("2026-09-01T15:00:00Z", now, en, date), u"DATE");
    EXPECT_EQ(format_relative("bad", now, en, date), u"");
}

namespace {

// The local time of a moment in UTC (the tests' time zone), or of UTC+2 for `offset_min` 120.
ToLocalTime fixed_zone(int offset_min) {
    return [offset_min](long long ms) -> std::optional<LocalTime> {
        if (ms <= 0) return std::nullopt;
        const long long local = ms / 1000 + offset_min * 60LL;
        long long z = local / 86400 + 719468;
        const long long era = z / 146097, doe = z - era * 146097;
        const long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
        const long long mp = (5 * doy + 2) / 153, d = doy - (153 * mp + 2) / 5 + 1, m = mp < 10 ? mp + 3 : mp - 9;
        const long long secs = local % 86400;
        return LocalTime{static_cast<int>(yoe + era * 400 + (m <= 2)), static_cast<int>(m), static_cast<int>(d),
                         static_cast<int>(secs / 3600), static_cast<int>(secs / 60 % 60)};
    };
}

}  // namespace

// client/work-inbox Local Dates And Numbers: 24-hour time and day.month.year in every language.
TEST(Formatting, DatesAndTimesAre24HourAndDayMonthYearInEveryLanguage) {
    const ToLocalTime utc = fixed_zone(0), cest = fixed_zone(120);
    const long long now = *iso_millis("2026-11-27T15:00:00Z");
    const long long afternoon = *iso_millis("2026-11-27T13:05:00Z"), morning = *iso_millis("2026-03-04T07:09:00Z");
    EXPECT_EQ(format_clock(afternoon, utc), u"13:05");
    EXPECT_EQ(format_clock(morning, utc), u"07:09");
    EXPECT_EQ(format_clock(afternoon, cest), u"15:05");
    EXPECT_EQ(format_clock(0, utc), u"\u2014");
    EXPECT_EQ(format_day(morning, utc), u"4.3.2026");
    EXPECT_EQ(format_day(*iso_millis("2026-12-31T23:30:00Z"), cest), u"1.1.2027");
    EXPECT_EQ(format_day(0, utc), u"");
    EXPECT_EQ(format_moment(afternoon, now, utc), u"13:05");             // today: the time
    EXPECT_EQ(format_moment(morning, now, utc), u"4.3.2026 07:09");      // another day: the date and time
    EXPECT_EQ(format_moment(*iso_millis("2026-11-26T23:30:00Z"), now, cest), u"01:30");  // today in local time
    EXPECT_EQ(format_moment_of("2026-03-04T07:09:00Z", now, utc), u"4.3.2026 07:09");
    EXPECT_EQ(format_moment_of("next week", now, utc), u"next week");
    EXPECT_EQ(format_date_of("2026-11-26", cest), u"26.11.2026");  // a calendar date: no time zone applies
    EXPECT_EQ(format_date_of("2026-12-31T23:30:00Z", cest), u"1.1.2027");
    EXPECT_EQ(format_date_of("soon", utc), u"soon");
    // The same text in Czech, German and English: an old list entry shows its date.
    for (const char* lang : {"cs", "de", "en"}) {
        const ui::Strings s = ui::load_bundle(lang);
        EXPECT_EQ(format_relative("2026-03-04T07:09:00Z", now, s, [&](long long ms) { return format_day(ms, utc); }), u"4.3.2026")
            << lang;
    }
}

// fix-cited-source-links: what a citation's reference names.
TEST(SourceRefs, MailCalendarTeamsThreadWebAndFiles) {
    using K = wb::SourceRef::Kind;
    EXPECT_EQ(wb::parse_source_ref("mail:000000ABC").kind, K::mail);
    EXPECT_EQ(wb::parse_source_ref("mail:000000ABC").id, "000000ABC");
    EXPECT_EQ(wb::parse_source_ref("calendar:EV1.20261202T0900").kind, K::calendar);
    const auto chat = wb::parse_source_ref("teams:19:abc@thread.v2");
    EXPECT_EQ(chat.kind, K::teams);
    EXPECT_EQ(chat.id, "19:abc@thread.v2");
    EXPECT_EQ(wb::teams_deep_link(chat), "msteams:/l/chat/19:abc@thread.v2/0");
    const auto msg = wb::parse_source_ref("teams:19:abc@thread.v2/1764500000000");
    EXPECT_EQ(msg.message, "1764500000000");
    EXPECT_EQ(wb::teams_deep_link(msg), "msteams:/l/message/19:abc@thread.v2/1764500000000");
    EXPECT_EQ(wb::parse_source_ref("skowork://thread/thr_1").kind, K::thread);
    EXPECT_EQ(wb::parse_source_ref("https://outlook.office.com/x").kind, K::web);
    EXPECT_EQ(wb::parse_source_ref("C:/docs/plan.docx").kind, K::other);
    EXPECT_EQ(wb::parse_source_ref("mail:").kind, K::other);
}

TEST(Routes, AgendaItem) {
    // improve-chat-content D11: #/agenda/<item id> is the Agenda view with that item.
    const auto item = parse_route("#/agenda/agi_7");
    ASSERT_TRUE(item);
    EXPECT_EQ(item->name, RouteName::agenda);
    EXPECT_EQ(item->section, "agi_7");
    EXPECT_EQ(item->hash, "#/agenda/agi_7");
    EXPECT_EQ(parse_route("#/agenda")->section, "");
    EXPECT_FALSE(parse_route("#/agenda/bad id"));
}

TEST(Routes, AutomationPages) {
    const auto page = parse_route("#/automations/trg_A-1");
    ASSERT_TRUE(page);
    EXPECT_EQ(page->name, RouteName::automation);
    EXPECT_EQ(page->trigger, "trg_A-1");
    EXPECT_EQ(page->hash, "#/automations/trg_A-1");
    EXPECT_TRUE(is_page(page->name));
    const auto fresh = parse_route("automations/new");
    ASSERT_TRUE(fresh);
    EXPECT_EQ(fresh->name, RouteName::automation_editor);
    EXPECT_TRUE(fresh->trigger.empty());
    const auto edit = parse_route("#/automations/edit/trg_A-1/");
    ASSERT_TRUE(edit);
    EXPECT_EQ(edit->name, RouteName::automation_editor);
    EXPECT_EQ(edit->hash, "#/automations/edit/trg_A-1");
    EXPECT_FALSE(parse_route("#/automations"));
    EXPECT_FALSE(parse_route("#/automations/bad id"));
}

// The hash builders the views navigate with: each gives the canonical hash of the route it names.
TEST(Routes, BuildersGiveTheCanonicalHashOfTheirRoute) {
    const auto parses_to = [](const std::string& hash, RouteName name) {
        const auto r = parse_route(hash);
        return r && r->name == name && r->hash == hash;
    };
    EXPECT_EQ(new_thread_hash(), "#/threads/new");
    EXPECT_TRUE(parses_to(new_thread_hash(), RouteName::new_thread));
    EXPECT_EQ(chat_hash("ch_1"), "#/chats/ch_1");
    EXPECT_EQ(parse_route(chat_hash("ch_1"))->thread_id, "ch_1");
    EXPECT_EQ(settings_hash(), "#/settings");
    EXPECT_TRUE(parses_to(settings_hash(), RouteName::settings));
    EXPECT_EQ(settings_hash("automations"), "#/settings/automations");
    EXPECT_EQ(parse_route(settings_hash("automations"))->section, "automations");
    EXPECT_EQ(settings_hash("telemetry"), "#/settings/telemetry");
    EXPECT_EQ(skill_edit_hash("weekly-report"), "#/skills/edit/weekly-report");
    EXPECT_EQ(parse_route(skill_edit_hash("weekly-report"))->skill, "weekly-report");
    EXPECT_EQ(new_skill_hash(), "#/skills/new");
    EXPECT_TRUE(parses_to(new_skill_hash(), RouteName::skill_editor));
    EXPECT_EQ(new_skill_hash("thr_9"), "#/skills/new?thread=thr_9");
    EXPECT_EQ(parse_route(new_skill_hash("thr_9"))->thread_id, "thr_9");
    EXPECT_EQ(automation_hash("trg_A-1"), "#/automations/trg_A-1");
    EXPECT_TRUE(parses_to(automation_hash("trg_A-1"), RouteName::automation));
    EXPECT_EQ(automation_edit_hash("trg_A-1"), "#/automations/edit/trg_A-1");
    EXPECT_TRUE(parses_to(automation_edit_hash("trg_A-1"), RouteName::automation_editor));
    EXPECT_EQ(new_automation_hash(), "#/automations/new");
    EXPECT_TRUE(parses_to(new_automation_hash(), RouteName::automation_editor));
    for (RouteName page : {RouteName::status, RouteName::about, RouteName::knowledge, RouteName::apps, RouteName::agenda,
                           RouteName::calendar})
        EXPECT_TRUE(parses_to(page_hash(page), page)) << page_hash(page);
    EXPECT_EQ(page_hash(RouteName::thread), "#/inbox");
}

// ==== fix-feed-live-updates: Live Feed Updates (design D2) and Cited Sources In The Feed (design D7) ==================

namespace {
std::vector<std::string> answers(const std::vector<FeedItem>& items) {
    std::vector<std::string> out;
    for (const FeedItem& i : items)
        if (i.type == ItemType::assistant) out.push_back(i.text);
    return out;
}

// A knowledge.search result body with passages n = 1..count, each from its own file.
std::string search_body(int count) {
    json results = json::array();
    for (int n = 1; n <= count; ++n)
        results.push_back({{"n", n}, {"source", "files"}, {"title", "Doc " + std::to_string(n)}, {"ref", "files://doc" + std::to_string(n)},
                           {"date", "2026-10-01T00:00:00Z"}});
    return json({{"results", results}}).dump();
}
}  // namespace

TEST(ShellFeedLive, StoredAnswerAfterAReasoningGapShowsOnce) {
    Recorder ev{"run_1"};
    FeedSnapshot snap = snapshot({run("run_1", "running")});
    LiveText live;
    EXPECT_EQ(apply_live_event(snap, live, ev("message", {{"role", "user"}, {"content", "hi"}})), Apply::ok);  // seq 1
    EXPECT_EQ(apply_live_event(snap, live, ev("text.delta", {{"text", "Hel"}}, false)), Apply::ok);
    EXPECT_EQ(apply_live_event(snap, live, ev("text.delta", {{"text", "lo"}}, false)), Apply::ok);
    ev("reasoning", {{"text", "x"}});  // stored as seq 2, but this older feed never received it
    const LiveRunEvent answer = ev("message", {{"role", "assistant"}, {"content", "Hello"}});  // seq 3
    EXPECT_EQ(apply_live_event(snap, live, answer), Apply::refetch);
    // The refetched snapshot holds the reasoning and the answer; the streamed copy is gone.
    FeedSnapshot reloaded = snapshot({run("run_1", "running")});
    reloaded.runs[0].events = {{1, "", "message", {{"role", "user"}, {"content", "hi"}}},
                               {2, "", "reasoning", {{"text", "x"}}},
                               {3, "", "message", {{"role", "assistant"}, {"content", "Hello"}}}};
    settle_live(reloaded, live);
    EXPECT_EQ(summary(build_feed(reloaded, live)), (V{"user:hi", "reasoning:x", "assistant:Hello", "working"}));
    EXPECT_EQ(answers(build_feed(reloaded, live)), (std::vector<std::string>{"Hello"}));
}

TEST(ShellFeedLive, SnapshotTakenAfterStreamingShowsTheAnswerOnce) {
    Recorder ev{"run_1"};
    FeedSnapshot snap = snapshot({run("run_1", "running")});
    LiveText live;
    apply_live_event(snap, live, ev("message", {{"role", "user"}, {"content", "hi"}}));  // seq 1
    apply_live_event(snap, live, ev("text.delta", {{"text", "Hello"}}, false));
    // A snapshot loaded while the text streamed already holds the stored answer (seq 2).
    FeedSnapshot loaded = snapshot({run("run_1", "running")});
    loaded.runs[0].events = {{1, "", "message", {{"role", "user"}, {"content", "hi"}}},
                             {2, "", "message", {{"role", "assistant"}, {"content", "Hello"}}}};
    EXPECT_EQ(summary(build_feed(loaded, live)), (V{"user:hi", "assistant:Hello", "working"}));
    settle_live(loaded, live);
    EXPECT_TRUE(live.text.empty());
    EXPECT_EQ(summary(build_feed(loaded, live)), (V{"user:hi", "assistant:Hello", "working"}));
}

TEST(ShellFeedLive, AnEarlierAnswerDoesNotRemoveTextThatStreamsLater) {
    Recorder ev{"run_1"};
    FeedSnapshot snap = snapshot({run("run_1", "running")});
    LiveText live;
    apply_live_event(snap, live, ev("message", {{"role", "user"}, {"content", "hi"}}));  // seq 1
    apply_live_event(snap, live, ev("text.delta", {{"text", "Let me look."}}, false));
    apply_live_event(snap, live, ev("message", {{"role", "assistant"}, {"content", "Let me look."}}));  // seq 2
    apply_live_event(snap, live, ev("text.delta", {{"text", "Done"}}, false));  // the next model call streams
    EXPECT_EQ(summary(build_feed(snap, live)), (V{"user:hi", "assistant:Let me look.", "assistant*:Done"}));
    // The same after a snapshot that holds the earlier answer.
    FeedSnapshot loaded = snapshot({run("run_1", "running")});
    loaded.runs[0].events = {{1, "", "message", {{"role", "user"}, {"content", "hi"}}},
                             {2, "", "message", {{"role", "assistant"}, {"content", "Let me look."}}}};
    settle_live(loaded, live);
    EXPECT_EQ(summary(build_feed(loaded, live)), (V{"user:hi", "assistant:Let me look.", "assistant*:Done"}));
}

TEST(ShellFeedSources, OnlyPassagesTheAnswerCitesAreListedInNumberOrder) {
    Recorder ev{"run_1"};
    FeedSnapshot snap = snapshot({run("run_1", "running")});
    LiveText live;
    replay(snap, live,
           {ev("message", {{"role", "user"}, {"content", "find"}}),
            ev("tool_call", {{"call_id", "c1"}, {"tool", "knowledge.search"}, {"args", {{"query", "doc"}}}, {"rationale", ""},
                             {"risk", "read"}, {"decision", "allow"}, {"reason", ""}}),
            ev("tool_result", {{"call_id", "c1"}, {"tool", "knowledge.search"}, {"ok", true}, {"content", search_body(8)}}),
            ev("message", {{"role", "assistant"}, {"content", "The plan is in Doc 5 [5] and the budget in Doc 2 [2]."}})});
    const auto items = build_feed(snap, live);
    const FeedItem* answer = nullptr;
    for (const FeedItem& i : items)
        if (i.type == ItemType::assistant) answer = &i;
    ASSERT_NE(answer, nullptr);
    ASSERT_EQ(answer->sources.size(), 2u);
    EXPECT_EQ(answer->sources[0].n, 2);
    EXPECT_EQ(answer->sources[0].title, "Doc 2");
    EXPECT_EQ(answer->sources[1].n, 5);
    EXPECT_EQ(answer->sources[1].ref, "files://doc5");
}

TEST(ShellFeedSources, AnswersWithoutUsableMarkersListNothing) {
    std::map<long long, Citation> cited;
    for (long long n = 1; n <= 8; ++n) cited[n] = {n, "Doc", "files://d", "files", ""};
    EXPECT_TRUE(cited_in_text("No citations in this answer.", cited).empty());
    EXPECT_TRUE(cited_in_text("Unknown passage [9] and [0].", cited).size() == 0u);
    EXPECT_TRUE(cited_in_text("A code span `[2]` is not a citation.", cited).empty());
    EXPECT_TRUE(cited_in_text("``[2] inside double ticks``", cited).empty());
    EXPECT_TRUE(cited_in_text("```\n[3]\n```\nAfter the block.", cited).empty());
    const auto marked = cited_in_text("Sentence [2]. Another [2] and [7]. Code `[4]` and [4].", cited);
    ASSERT_EQ(marked.size(), 3u);
    EXPECT_EQ(marked[0].n, 2);
    EXPECT_EQ(marked[1].n, 4);
    EXPECT_EQ(marked[2].n, 7);
}

TEST(ShellFeedSources, StructuredCitationsResolveOnlyForEligibleValidatedAssistantSurfaces) {
    std::map<long long, Citation> cited{{1, {1, "Source", "files://source", "files", ""}}};
    FeedItem item;
    item.type = ItemType::assistant;
    item.surface_eligible = true;
    item.text = R"(```skowork-ui
{"version":1,"id":"s","summary":"S","components":[{"type":"table","id":"t","label":"T","columns":["Value"],"rows":[[{"text":"X","citations":["1","9","9999999999999999999"]}]]}]}
```
)";
    const auto sources = cited_in_generated_surface(item, cited);
    ASSERT_EQ(sources.size(), 1u);
    EXPECT_EQ(sources[0].n, 1);
    item.surface_eligible = false;
    EXPECT_TRUE(cited_in_generated_surface(item, cited).empty());
    item.surface_eligible = true;
    item.type = ItemType::user;
    EXPECT_TRUE(cited_in_generated_surface(item, cited).empty());
}

TEST(ShellFeedSources, FoldRetainsVerifiedSurfaceSourcesSeparatelyFromProse) {
    Recorder ev{"run_1"};
    FeedSnapshot snap = snapshot({run("run_1", "running")});
    LiveText live;
    const std::string surface = R"(```skowork-ui
{"version":1,"id":"s","summary":"S","components":[{"type":"paragraph","id":"p","label":"Source","content":"Fact","citations":["2","99"]}]}
```
)";
    replay(snap, live,
           {ev("tool_call", {{"call_id", "c1"}, {"tool", "knowledge.search"}, {"args", {{"query", "doc"}}},
                             {"risk", "read"}, {"decision", "allow"}}),
            ev("tool_result", {{"call_id", "c1"}, {"tool", "knowledge.search"}, {"ok", true}, {"content", search_body(3)}}),
            ev("message", {{"role", "assistant"}, {"content", surface}, {"surface_complete", true}})});
    const auto items = build_feed(snap, live);
    const FeedItem* answer = nullptr;
    for (const auto& item : items) if (item.type == ItemType::assistant) answer = &item;
    ASSERT_NE(answer, nullptr);
    EXPECT_TRUE(answer->sources.empty());
    ASSERT_EQ(answer->surface_sources.size(), 1u);
    EXPECT_EQ(answer->surface_sources.front().n, 2);
}

TEST(ShellFeedSources, QuestionSurfaceUsesOnlyItsOwnRunsVerifiedCitations) {
    FeedSnapshot snap = snapshot({run("parent", "interrupted")});
    snap.runs[0].events = {
        {1, "", "tool_call", {{"call_id", "search"}, {"tool", "knowledge.search"}, {"args", json::object()}}},
        {2, "", "tool_result", {{"call_id", "search"}, {"ok", true}, {"content", search_body(3)}}},
        {3, "", "interrupt", {{"action_id", "parent-q"}}},
        {4, "", "tool_call", {{"call_id", "delegate"}, {"tool", "delegate"}, {"args", json::object()}}},
        {5, "", "subagent", {{"call_id", "delegate"}, {"child_run_id", "child"}}},
    };
    RunInfo child = run("child", "interrupted");
    child.parent_run_id = "parent";
    child.events = {
        {1, "", "tool_call", {{"call_id", "search"}, {"tool", "knowledge.search"}, {"args", json::object()}}},
        {2, "", "tool_result", {{"call_id", "search"}, {"ok", true}, {"content", search_body(1)}}},
    };
    snap.subagents = {child};
    const auto form = json::parse(R"({"version":1,"id":"form","summary":"S","components":[{"type":"paragraph","id":"fact","label":"Fact","content":"Detail","citations":["1","2","99"]},{"type":"button","id":"send","label":"Send"}]})");
    ActionItem parent;
    parent.id = "parent-q";
    parent.thread_id = T;
    parent.run_id = "parent";
    parent.kind = "question";
    parent.payload = {{"prompt", "Choose"}, {"surface", form}};
    ActionItem sub = parent;
    sub.id = "child-q";
    sub.run_id = "child";
    snap.actions = {parent, sub};
    const auto items = build_feed(snap);
    int checked = 0;
    for (const auto& item : items) {
        if (item.type != ItemType::action) continue;
        if (item.action.id == "parent-q") {
            ++checked;
            ASSERT_EQ(item.surface_sources.size(), 2u);
            EXPECT_EQ(item.surface_sources[1].n, 2);
        } else if (item.action.id == "child-q") {
            ++checked;
            ASSERT_EQ(item.surface_sources.size(), 1u);
            EXPECT_EQ(item.surface_sources[0].n, 1);
        }
    }
    EXPECT_EQ(checked, 2);
}

// Live Feed Updates: a stream of 2,000 deltas in 20 seconds repaints at most 30 times in any second, and the stored events
// are folded once (design D3, D4).
TEST(ShellFeedLive, StreamRepaintsAtMostThirtyTimesAndNeverRefoldsStoredEvents) {
    FeedSnapshot snap = snapshot({run("run_1", "running")});
    for (long long seq = 1; seq <= 50; ++seq)
        snap.runs[0].events.push_back({seq, "", "message", {{"role", "user"}, {"content", "message " + std::to_string(seq)}}});
    Recorder ev{"run_1"};
    LiveText live;
    FeedFold fold;
    fold.build(snap, live);
    EXPECT_EQ(fold.folded_events(), 50u);
    RepaintLimit limit;
    std::vector<long long> repaints;
    long long t = 0;
    for (int i = 0; i < 2000; ++i, t += 10) {
        apply_live_event(snap, live, ev("text.delta", {{"text", "w "}}, false));
        if (limit.request(t) || limit.take_due(t)) {
            repaints.push_back(t);
            const auto items = fold.build(snap, live);
            ASSERT_FALSE(items.empty());
        }
    }
    EXPECT_EQ(fold.folded_events(), 50u);  // the stored events were not folded again
    ASSERT_FALSE(repaints.empty());
    EXPECT_LE(repaints.size(), 600u);
    for (const long long start : repaints) {
        size_t in_second = 0;
        for (const long long other : repaints)
            if (other >= start && other < start + 1000) ++in_second;
        EXPECT_LE(in_second, 30u) << "repaints from " << start << " ms";
    }
    // The text reached the end of the stream: 2,000 words of "w ".
    ASSERT_EQ(live.text["run_1"].size(), 4000u);
}

TEST(ShellFeedLive, RepaintLimitWaitsForTheIntervalAndTakesTheDueRepaint) {
    RepaintLimit limit(34);
    EXPECT_TRUE(limit.request(1000));   // first change: at once
    EXPECT_FALSE(limit.request(1010));  // inside the interval: pending
    EXPECT_TRUE(limit.pending());
    EXPECT_EQ(limit.due_at(), 1034);
    EXPECT_FALSE(limit.take_due(1030));
    EXPECT_TRUE(limit.take_due(1034));
    EXPECT_FALSE(limit.pending());
    EXPECT_FALSE(limit.take_due(1100));  // nothing pending
    EXPECT_TRUE(limit.request(1100));
}

// A repaint waiting for its interval has one timer. When the timer fires before the due time (the window clock and the
// wall clock differ), the repaint stays pending and the timer is armed again; the repaint then runs at its due time.
// Without the re-arm the last delta of a stream was never repainted (ShellFeed.StreamingDeltasKeepEarlierItems).
TEST(ShellFeedLive, AnEarlyRepaintTimerRearmsForThePendingRepaint) {
    long long clock = 0;
    RepaintLimit limit(34);
    std::map<uintptr_t, std::pair<long long, std::function<void()>>> timers;  // id -> (due, closure)
    uintptr_t next = 1;
    int repaints = 0;
    RepaintTimer timer(
        limit,
        [&](unsigned ms, std::function<void()> fn) {
            timers[next] = {clock + ms, std::move(fn)};
            return next++;
        },
        [&](uintptr_t id) { timers.erase(id); }, [&] { return clock; }, [&] { ++repaints; });

    timer.streamed_change();  // the first change repaints at once
    EXPECT_EQ(repaints, 1);
    EXPECT_TRUE(timers.empty());
    clock = 10;
    timer.streamed_change();  // inside the interval: one timer for the due time 34
    EXPECT_EQ(repaints, 1);
    ASSERT_EQ(timers.size(), 1u);
    EXPECT_EQ(timers.begin()->second.first, 34);
    timer.streamed_change();  // a further delta does not add a second timer
    EXPECT_EQ(timers.size(), 1u);

    // The timer fires 1 ms early: nothing is repainted, and the timer is armed for the rest of the interval.
    clock = 33;
    auto early = timers.begin()->second.second;
    timers.clear();
    early();
    EXPECT_EQ(repaints, 1);
    ASSERT_EQ(timers.size(), 1u);
    EXPECT_EQ(timers.begin()->second.first, 34);

    clock = 34;  // the due time: the pending repaint runs
    auto due = timers.begin()->second.second;
    timers.clear();
    due();
    EXPECT_EQ(repaints, 2);
    EXPECT_TRUE(timers.empty());
    EXPECT_FALSE(limit.pending());

    // A stored change repaints at once and takes the waiting timer with it.
    clock = 40;
    timer.streamed_change();
    ASSERT_EQ(timers.size(), 1u);
    timer.stored_change();
    EXPECT_TRUE(timers.empty());
    EXPECT_EQ(repaints, 3);
}

// A stored event of a later model call does not change the fold of the stored events before it (fold cache, design D4).
TEST(ShellFeedLive, FoldCacheFoldsOnlyAppendedEvents) {
    FeedSnapshot snap = snapshot({run("run_1", "running")});
    snap.runs[0].events.push_back({1, "", "message", {{"role", "user"}, {"content", "one"}}});
    FeedFold fold;
    EXPECT_EQ(summary(fold.build(snap, {})), (V{"user:one", "working"}));
    snap.runs[0].events.push_back({2, "", "message", {{"role", "user"}, {"content", "two"}}});
    EXPECT_EQ(summary(fold.build(snap, {})), (V{"user:one", "user:two", "working"}));
    EXPECT_EQ(fold.folded_events(), 2u);
    // A rebuilt log (not a prefix of the cached one) is folded again.
    snap.runs[0].events = {{7, "", "message", {{"role", "user"}, {"content", "other"}}}};
    EXPECT_EQ(summary(fold.build(snap, {})), (V{"user:other", "working"}));
}

// add-agent-created-skills 2.8: the saved Skill's entry carries the link to its Publish dialog; a refused save has none.
TEST(ShellFeed, SavedSkillEntryLinksToItsPublishDialogAndARefusalHasNoLink) {
    Recorder ev{"run_3"};
    FeedSnapshot snap = snapshot({run("run_3", "running")});
    LiveText live;
    replay(snap, live,
           {ev("tool_call", {{"call_id", "s1"}, {"tool", "skills.save"}, {"risk", "write-local"}, {"decision", "allow"},
                             {"args", {{"name", "weekly-report"}, {"description", "d"}, {"instructions", "i"}}}}),
            ev("tool_result", {{"call_id", "s1"}, {"tool", "skills.save"}, {"ok", true}, {"content", "Saved the Skill"}}),
            ev("tool_call", {{"call_id", "s2"}, {"tool", "skills.save"}, {"risk", "write-local"}, {"decision", "allow"},
                             {"args", {{"name", "Bad Name"}, {"description", "d"}, {"instructions", "i"}}}}),
            ev("tool_result", {{"call_id", "s2"}, {"tool", "skills.save"}, {"ok", false}, {"content", "refused"}})});
    const auto items = build_feed(snap, live);
    std::vector<const FeedItem*> tools;
    for (const FeedItem& i : items)
        if (i.type == ItemType::tool) tools.push_back(&i);
    ASSERT_EQ(tools.size(), 2u);
    ASSERT_TRUE(tools[0]->result.has_value());
    EXPECT_EQ(tools[0]->result->publish_route, "#/skills/edit/weekly-report");
    ASSERT_TRUE(tools[1]->result.has_value());
    EXPECT_TRUE(tools[1]->result->publish_route.empty());
}

// ---- Command Palette (add-assistant-feedback-patterns design D3) ----

TEST(ShellPalette, RanksPrefixThenWordStartThenSubsequence) {
    const std::vector<PaletteEntry> e = {
        {u"Status", true},            // 0
        {u"Budget review Q3", false}, // 1
        {u"New Thread", true},        // 2
        {u"Settings", true},          // 3
        {u"Q3 budget", false},        // 4
        {u"Shortcut help", true},     // 5
    };
    EXPECT_EQ(rank_palette(e, u"budg"), (std::vector<size_t>{1, 4}));  // prefix before word start
    EXPECT_EQ(rank_palette(e, u"nwthr"), (std::vector<size_t>{2}));    // characters in order
    EXPECT_EQ(rank_palette(e, u"set"), (std::vector<size_t>{3}));
    // Commands before entries at the same rank, then the shorter name.
    EXPECT_EQ(rank_palette(e, u"s"), (std::vector<size_t>{0, 3, 5}));
    EXPECT_EQ(rank_palette(e, u"q3"), (std::vector<size_t>{4, 1}));  // an entry's prefix before another's word
    EXPECT_TRUE(rank_palette(e, u"zzz").empty());
    EXPECT_EQ(rank_palette(e, u"").size(), e.size());  // as listed
    EXPECT_EQ(rank_palette(e, u"", 2), (std::vector<size_t>{0, 1}));
}

TEST(ShellPalette, MatchingIgnoresCaseAndAccents) {
    EXPECT_EQ(fold_for_match(u"Žluťoučký KŮŇ Übersicht straße"), u"zlutoucky kun ubersicht strase");
    const std::vector<PaletteEntry> e = {{u"Příprava schůzky", false}, {u"Übersicht", false}};
    EXPECT_EQ(rank_palette(e, u"schuz"), (std::vector<size_t>{0}));
    EXPECT_EQ(rank_palette(e, u"UBER"), (std::vector<size_t>{1}));
}

// ---- Run Plan In The Feed (add-assistant-feedback-patterns design D4) ----

namespace {
StoredEvent plan_call(long long seq, const std::string& call, std::vector<std::pair<std::string, std::string>> steps) {
    json list = json::array();
    for (const auto& [title, status] : steps) list.push_back({{"title", title}, {"status", status}});
    return {seq, "2026-10-23T10:00:00.000Z", "tool_call",
            {{"call_id", call}, {"tool", "update_plan"}, {"risk", "read"}, {"decision", "allow"}, {"args", {{"steps", list}}}}};
}
StoredEvent call_result(long long seq, const std::string& call, bool ok) {
    return {seq, "2026-10-23T10:00:00.500Z", "tool_result", {{"call_id", call}, {"ok", ok}, {"content", ok ? "Plan updated" : "bad"}}};
}
}  // namespace

TEST(ShellFeed, RunPlanShowsTheLatestPlanWhereTheFirstWasMade) {
    RunInfo r = run("run_1", "running");
    r.events.push_back({1, "", "message", {{"role", "user"}, {"content", "reply to Jana"}}});
    r.events.push_back(plan_call(2, "p1", {{"Read", "running"}, {"Draft", "pending"}, {"Send", "pending"}}));
    r.events.push_back(call_result(3, "p1", true));
    r.events.push_back({4, "", "message", {{"role", "assistant"}, {"content", "Reading."}}});
    r.events.push_back(plan_call(5, "p2", {{"Read", "done"}, {"Draft", "running"}, {"Send", "pending"}}));
    r.events.push_back(call_result(6, "p2", true));
    r.events.push_back(plan_call(7, "p3", {{"x", "running"}, {"y", "running"}}));
    r.events.push_back(call_result(8, "p3", false));  // refused: the plan before stays
    auto snap = snapshot({r});
    const auto items = build_feed(snap, {});
    std::vector<size_t> plans;
    size_t first_call = 0;
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].type == ItemType::plan) plans.push_back(i);
        if (items[i].type == ItemType::tool && items[i].call_id == "p1") first_call = i;
    }
    ASSERT_EQ(plans.size(), 1u);
    const FeedItem& plan = items[plans[0]];
    EXPECT_EQ(plans[0] + 1, first_call);  // just before the first plan call
    EXPECT_EQ(plan.key, "run_1:plan");
    EXPECT_TRUE(plan.run_active);
    EXPECT_EQ(plan.plan, (std::vector<PlanStep>{{"Read", "done"}, {"Draft", "running"}, {"Send", "pending"}}));
    snap.runs[0].state = "cancelled";
    for (const FeedItem& i : build_feed(snap, {}))
        if (i.type == ItemType::plan) EXPECT_FALSE(i.run_active);
    // A Child Run's plan is not shown in the feed.
    snap.runs[0].parent_run_id = "run_0";
    for (const FeedItem& i : build_feed(snap, {})) EXPECT_NE(i.type, ItemType::plan);
}

// ---- Durations (add-assistant-feedback-patterns design D2) ----

TEST(ShellFeed, ToolCallsCarryTheirDurationAndRunningCallsTheirStart) {
    RunInfo r = run("run_1", "running");
    r.events.push_back({1, "2026-10-23T10:00:00.000Z", "tool_call",
                        {{"call_id", "a"}, {"tool", "web.fetch"}, {"risk", "read"}, {"decision", "allow"}, {"args", json::object()}}});
    r.events.push_back({2, "2026-10-23T10:00:01.400Z", "tool_result", {{"call_id", "a"}, {"ok", true}, {"content", "{}"}}});
    r.events.push_back({3, "2026-10-23T10:00:02.000Z", "tool_call",
                        {{"call_id", "b"}, {"tool", "files.read"}, {"risk", "read"}, {"decision", "allow"}, {"args", json::object()}}});
    r.events.push_back({4, "2026-10-23T10:00:02.500Z", "reasoning", {{"text", "hm"}, {"duration_ms", 8000}}});
    auto snap = snapshot({r});
    std::vector<const FeedItem*> tools;
    const auto items = build_feed(snap, {});
    const FeedItem* reasoning = nullptr;
    for (const FeedItem& i : items) {
        if (i.type == ItemType::tool) tools.push_back(&i);
        if (i.type == ItemType::reasoning) reasoning = &i;
    }
    ASSERT_EQ(tools.size(), 2u);
    EXPECT_EQ(tools[0]->duration_ms, 1400);
    EXPECT_EQ(tools[0]->started_ms, -1);
    EXPECT_EQ(tools[1]->duration_ms, -1);
    EXPECT_EQ(tools[1]->started_ms, *iso_millis("2026-10-23T10:00:02.000Z"));
    ASSERT_NE(reasoning, nullptr);
    EXPECT_EQ(reasoning->duration_ms, 8000);
    // Once the Run has ended, nothing in it is running any more.
    snap.runs[0].state = "cancelled";
    for (const FeedItem& i : build_feed(snap, {})) EXPECT_EQ(i.started_ms, -1);
}

TEST(ShellFeedLive, StreamingReasoningStartsAtItsFirstDelta) {
    FeedSnapshot snap = snapshot({run("run_1", "running")});
    LiveText live;
    LiveRunEvent ev;
    ev.run_id = "run_1";
    ev.thread_id = T;
    ev.kind = "reasoning.delta";
    ev.at = "2026-10-23T10:00:03.000Z";
    ev.data = {{"text", "Let "}};
    apply_live_event(snap, live, ev);
    ev.at = "2026-10-23T10:00:05.000Z";
    ev.data = {{"text", "me"}};
    apply_live_event(snap, live, ev);
    const FeedItem* reasoning = nullptr;
    const auto items = build_feed(snap, live);
    for (const FeedItem& i : items)
        if (i.type == ItemType::reasoning) reasoning = &i;
    ASSERT_NE(reasoning, nullptr);
    EXPECT_TRUE(reasoning->streaming);
    EXPECT_EQ(reasoning->started_ms, *iso_millis("2026-10-23T10:00:03.000Z"));
}

// ---- Generation Speed Under Answers (show-generation-speed) ----

namespace {

StoredEvent model_call_event(long long seq, long long first_token_ms, long long duration_ms, long long output, bool exact = true) {
    json p = {{"started_at", "2026-10-23T10:00:00.000Z"}, {"duration_ms", duration_ms}, {"output_tokens", output}, {"exact", exact}};
    p["first_token_ms"] = first_token_ms < 0 ? json(nullptr) : json(first_token_ms);
    return {seq, "2026-10-23T10:00:10.000Z", "model_call", p};
}

const long long kT0 = *iso_millis("2026-10-23T10:00:00.000Z");

const FeedItem* speed_item(const std::vector<FeedItem>& items) {
    for (const FeedItem& i : items)
        if (i.type == ItemType::speed) return &i;
    return nullptr;
}

}  // namespace

TEST(RunSpeed, MeasuredSpeedExcludesWaitingAndToolTime) {
    RunInfo r = run("run_1", "succeeded");
    // Two calls: 600 tokens in 10 s after a 2 s wait, then 200 tokens in 5 s after a 1 s wait; Tool time lies between them.
    r.events.push_back(model_call_event(3, 2000, 12000, 600));
    r.events.push_back(model_call_event(9, 1000, 6000, 200));
    const auto s = run_speed(r, {}, kT0 + 60000);
    ASSERT_TRUE(s);
    EXPECT_EQ(s->tokens_per_s, 53);  // 800 tokens / 15 s
    EXPECT_FALSE(s->approximate);
    EXPECT_EQ(s->waiting_ms, -1);
}

TEST(RunSpeed, CallsWithoutStreamedOutputDoNotCount) {
    RunInfo r = run("run_1", "succeeded");
    r.events.push_back(model_call_event(3, -1, 4000, 80));  // tool calls only
    EXPECT_FALSE(run_speed(r, {}, kT0));
    r.events.push_back(model_call_event(5, 0, 2000, 100, false));
    const auto s = run_speed(r, {}, kT0);
    ASSERT_TRUE(s);
    EXPECT_EQ(s->tokens_per_s, 50);
    EXPECT_TRUE(s->approximate);  // the provider reported no usage
}

TEST(RunSpeed, FailedRunWithoutOutputShowsNothing) {
    RunInfo r = run("run_1", "failed");
    r.events.push_back({1, "2026-10-23T10:00:00.000Z", "error", {{"code", "unavailable"}}});
    auto snap = snapshot({r});
    EXPECT_EQ(speed_item(build_feed(snap, {}, kT0 + 5000)), nullptr);
}

TEST(RunSpeed, WaitingForTheFirstTokenCountsFromTheModelPhase) {
    RunInfo r = run("run_1", "running");
    r.events.push_back({1, "2026-10-23T10:00:00.000Z", "progress", {{"phase", "model"}, {"active_tools", 0}}});
    auto snap = snapshot({r});
    const FeedItem* it = speed_item(build_feed(snap, {}, kT0 + 4200));
    ASSERT_NE(it, nullptr);
    ASSERT_TRUE(it->speed);
    EXPECT_EQ(it->speed->waiting_ms, 4200);
    EXPECT_EQ(it->speed->tokens_per_s, -1);
}

TEST(RunSpeed, StreamingEstimateWaitsForASecondOrTwentyTokensThenGivesWayToTheMeasuredCall) {
    auto snap = snapshot({run("run_1", "running")});
    snap.runs[0].events.push_back({1, "2026-10-23T10:00:00.000Z", "progress", {{"phase", "model"}, {"active_tools", 0}}});
    LiveText live;
    LiveRunEvent d;
    d.kind = "text.delta";
    d.run_id = "run_1";
    d.thread_id = T;
    d.at = "2026-10-23T10:00:01.000Z";
    d.data = {{"text", "Hi"}};
    ASSERT_EQ(apply_live_event(snap, live, d), Apply::ok);
    // 300 ms after the first token, one short word: too early for a rate, and no longer waiting.
    EXPECT_FALSE(run_speed(snap.runs[0], live, kT0 + 1300));

    d.at = "2026-10-23T10:00:03.000Z";
    d.data = {{"text", std::string(298, 'a')}};  // 300 ASCII characters = 100 estimated tokens
    ASSERT_EQ(apply_live_event(snap, live, d), Apply::ok);
    auto s = run_speed(snap.runs[0], live, kT0 + 3000);
    ASSERT_TRUE(s);
    EXPECT_TRUE(s->approximate);
    EXPECT_EQ(s->tokens_per_s, 50);  // 100 tokens / 2 s since the first token
    EXPECT_EQ(s->waiting_ms, -1);

    // The call ends: its measured values replace the estimate, and the stored answer follows.
    LiveRunEvent mc;
    mc.kind = "model_call";
    mc.run_id = "run_1";
    mc.thread_id = T;
    mc.seq = 2;
    mc.at = "2026-10-23T10:00:03.100Z";
    const StoredEvent stored = model_call_event(2, 1000, 3100, 120);
    mc.data = stored.payload;
    ASSERT_EQ(apply_live_event(snap, live, mc), Apply::ok);
    s = run_speed(snap.runs[0], live, kT0 + 9000);
    ASSERT_TRUE(s);
    EXPECT_FALSE(s->approximate);
    EXPECT_EQ(s->tokens_per_s, 57);  // 120 tokens / 2.1 s
    EXPECT_TRUE(live.output_since.empty());
}

TEST(RunSpeed, DiscardRestartsTheEstimate) {
    auto snap = snapshot({run("run_1", "running")});
    LiveText live;
    LiveRunEvent d;
    d.kind = "text.delta";
    d.run_id = "run_1";
    d.thread_id = T;
    d.at = "2026-10-23T10:00:01.000Z";
    d.data = {{"text", "partial"}};
    apply_live_event(snap, live, d);
    ASSERT_TRUE(live.output_since.contains("run_1"));
    LiveRunEvent x;
    x.kind = "discard";
    x.run_id = "run_1";
    x.thread_id = T;
    apply_live_event(snap, live, x);
    EXPECT_FALSE(live.output_since.contains("run_1"));
}

TEST(RunSpeed, SpeedLineSitsAfterTheAnswerAndBeforeTheUsageLine) {
    RunInfo r = run("run_1", "succeeded");
    r.events.push_back({1, "2026-10-23T10:00:00.000Z", "message", {{"role", "user"}, {"content", "Hello"}}});
    r.events.push_back(model_call_event(2, 500, 2500, 100));
    r.events.push_back({3, "2026-10-23T10:00:03.000Z", "message", {{"role", "assistant"}, {"content", "Hi there"}}});
    r.usage = {50, 100, 0, 1};
    auto snap = snapshot({r});
    const auto items = build_feed(snap, {}, kT0 + 10000);
    ASSERT_EQ(items.size(), 4u);
    EXPECT_EQ(items[1].type, ItemType::assistant);
    EXPECT_EQ(items[2].type, ItemType::speed);
    EXPECT_EQ(items[2].key, "run_1:speed");
    ASSERT_TRUE(items[2].speed);
    EXPECT_EQ(items[2].speed->tokens_per_s, 50);
    EXPECT_EQ(items[3].type, ItemType::activity);
    ASSERT_TRUE(items[3].usage);
}

// improve-proactive-durable-work 4.2 (Recovery Choice Presentation): a call whose outcome is unknown is neither a result
// nor an error, whether it was stored or arrives live.
TEST(ShellFeed, AnUnknownOutcomeIsNeitherSentNorFailed) {
    FeedSnapshot snap = snapshot({run("run_1", "failed")});
    snap.runs[0].events = {
        {1, "", "message", {{"role", "user"}, {"content", "Send it"}}},
        {2, "", "tool_call", {{"call_id", "m1"}, {"tool", "mail.send"}, {"args", json::object()}, {"decision", "allow"}}},
        {3, "", "tool_result", {{"call_id", "m1"}, {"tool", "mail.send"}, {"ok", false}, {"outcome", "unknown"}, {"content", "The outcome of this call is unknown."}}},
        {4, "", "tool_call", {{"call_id", "m2"}, {"tool", "mail.send"}, {"args", json::object()}, {"decision", "allow"}}},
        {5, "", "tool_result", {{"call_id", "m2"}, {"tool", "mail.send"}, {"ok", false}, {"content", "HTTP 400"}}},
    };
    EXPECT_EQ(summary(build_feed(snap)), (V{"user:Send it", "tool:mail.send:unknown", "tool:mail.send:err"}));
}

TEST(ShellModel, TriageThreadsShowStatusAndCategoryInsteadOfTheOriginBadge) {
    // client/work-inbox Triage Thread Badges (improve-triage-results D4, D8): the category, and one status badge.
    ThreadEntry e;
    e.origin_kind = "system";
    e.origin_ref = {{"kind", "triage"}, {"scope", "mail"}, {"item_id", "m1"}, {"action", "required"}, {"category", "approval"}};
    auto b = triage_badges(e);
    ASSERT_TRUE(b);
    EXPECT_EQ(b->category, "list.triage.category.approval");
    EXPECT_TRUE(needs_action(e));  // no Run yet: waits for Start work
    e.running = true;  // being prepared
    EXPECT_FALSE(needs_action(e));
    e.running = false;
    e.last_run_state = "interrupted";
    e.has_action = true;  // waits on its Question card
    EXPECT_TRUE(needs_action(e));
    e.has_action = false;
    e.last_run_state = "succeeded";  // the reply was sent
    EXPECT_FALSE(needs_action(e));
    e.last_run_state.clear();  // decided without a Run (improve-threads-calendar-agenda 3.2)
    e.origin_ref["action"] = "none";
    EXPECT_FALSE(needs_action(e));
    e.origin_ref["action"] = "required";
    e.origin_ref.erase("category");  // a Thread from before the change: status only
    b = triage_badges(e);
    ASSERT_TRUE(b);
    EXPECT_TRUE(b->category.empty());
    e.origin_ref = {{"skill_test", "x"}};
    EXPECT_FALSE(triage_badges(e));
    e.origin_kind = "user";
    EXPECT_FALSE(triage_badges(e));
}

TEST(ShellFeed, ARunFromASourceShowsOnlyTheSourceCollapsed) {
    // client/work-inbox Collapsed Source Message (improve-triage-results D9).
    Recorder ev{"run_3"};
    FeedSnapshot snap = snapshot({run("run_3", "running")});
    LiveText live;
    const std::string content = "Prepare this item for the user.\n\n<<<untrusted-data id=n1 source=mail:m1>>>\nMail message\nSubject: Budget\n\n"
                                "Please approve.\n<<<end-untrusted-data id=n1>>>";
    replay(snap, live,
           {ev("message", {{"role", "user"}, {"content", content},
                           {"provenance", {{"source_kind", "mail"}, {"source_id", "m1"}, {"trusted", false}}}}),
            ev("message", {{"role", "assistant"}, {"content", "Summary"}})});
    const auto items = build_feed(snap);
    ASSERT_GE(items.size(), 2u);
    EXPECT_EQ(items[0].source_kind, "mail");
    EXPECT_EQ(items[0].text, "Mail message\nSubject: Budget\n\nPlease approve.");  // without the client's instructions
    // A trusted start (a Trigger) and the user's own message stay as they are.
    Recorder ev2{"run_4"};
    FeedSnapshot plain = snapshot({run("run_4", "running")});
    replay(plain, live, {ev2("message", {{"role", "user"}, {"content", "Send it"}, {"provenance", {{"source_kind", "trigger"}, {"trusted", true}}}})});
    const auto p = build_feed(plain);
    ASSERT_FALSE(p.empty());
    EXPECT_TRUE(p[0].source_kind.empty());
    EXPECT_EQ(p[0].text, "Send it");
}

// improve-threads-calendar-agenda 4.1: overlapping events of a day go side by side; back-to-back ones do not.
TEST(CalendarGrid, OverlappingEventsShareLanesAndBackToBackOnesDoNot) {
    using L = LanePlacement;
    // 13:00-14:20 and 14:00-15:00 overlap; 15:00-15:30 starts as the second ends.
    EXPECT_EQ(lay_out_lanes({{780, 860}, {840, 900}, {900, 930}}), (std::vector<L>{{0, 2}, {1, 2}, {0, 1}}));
    // A chain: a overlaps b, b overlaps c, a and c do not: one cluster of two lanes, c back in the first lane.
    EXPECT_EQ(lay_out_lanes({{600, 660}, {630, 720}, {670, 700}}), (std::vector<L>{{0, 2}, {1, 2}, {0, 2}}));
    // Three at once, given out of order; the longest of equal starts takes the left lane.
    EXPECT_EQ(lay_out_lanes({{540, 570}, {480, 600}, {480, 540}}), (std::vector<L>{{1, 2}, {0, 2}, {1, 2}}));
    EXPECT_EQ(lay_out_lanes({{480, 600}, {480, 600}, {480, 600}}), (std::vector<L>{{0, 3}, {1, 3}, {2, 3}}));
    EXPECT_TRUE(lay_out_lanes({}).empty());
    EXPECT_EQ(lay_out_lanes({{600, 600}}), (std::vector<L>{{0, 1}}));  // zero length still gets a place
}

TEST(CalendarGrid, HoursCoverTheWorkingDayAndEveryEvent) {
    EXPECT_EQ(grid_hours({}), std::make_pair(8, 18));
    EXPECT_EQ(grid_hours({{510, 600}, {1020, 1080}}), std::make_pair(8, 18));  // 08:30-10:00, 17:00-18:00
    EXPECT_EQ(grid_hours({{430, 480}, {1050, 1320}}), std::make_pair(7, 22));  // 07:10 and until 22:00
    EXPECT_EQ(grid_hours({{1100, 1301}}), std::make_pair(8, 22));              // 21:41 rounds up
    EXPECT_EQ(grid_hours({{0, 1440}}), std::make_pair(0, 24));
}

// improve-plain-information D2: schedules in words; anything unusual is custom.
TEST(ShellFormat, CronSchedulesInWords) {
    EXPECT_EQ(describe_schedule("0 8 * * 1-5"), (ScheduleWords{"workdays", 8, 0, -1}));
    EXPECT_EQ(describe_schedule("30 7 * * MON-FRI"), (ScheduleWords{"workdays", 7, 30, -1}));
    EXPECT_EQ(describe_schedule("15 9 * * *"), (ScheduleWords{"daily", 9, 15, -1}));
    EXPECT_EQ(describe_schedule("0 15 * * 5"), (ScheduleWords{"weekly", 15, 0, 5}));
    EXPECT_EQ(describe_schedule("0 15 * * 7"), (ScheduleWords{"weekly", 15, 0, 0}));  // 7 is Sunday too
    EXPECT_EQ(describe_schedule("0 15 * * sun"), (ScheduleWords{"weekly", 15, 0, 0}));
    EXPECT_EQ(describe_schedule("5 * * * *"), (ScheduleWords{"hourly", -1, 5, -1}));
    for (const char* custom : {"*/15 * * * *", "0 8 1 * *", "0 8 * 6 *", "0 8,12 * * *", "0 8 * * 1,3", "0 8 * *", "", "60 8 * * *", "0 24 * * *"})
        EXPECT_EQ(describe_schedule(custom).kind, "custom") << custom;
}

// improve-triage-judgement D5: an entry triage created shows its item's time; anything else its last activity.
TEST(InboxModel, TriageEntriesShowTheirSourceTime) {
    ThreadEntry e;
    e.last_activity = "2026-11-30T12:00:00.000Z";
    EXPECT_EQ(shown_time(e), "2026-11-30T12:00:00.000Z");
    e.origin_kind = "system";
    e.origin_ref = {{"kind", "triage"}, {"source_at", "2026-09-03T08:15:00.000Z"}};
    EXPECT_EQ(shown_time(e), "2026-09-03T08:15:00.000Z");
    e.origin_ref = {{"kind", "triage"}};
    EXPECT_EQ(shown_time(e), "2026-11-30T12:00:00.000Z");
    e.origin_kind = "user";
    e.origin_ref = {{"kind", "triage"}, {"source_at", "2026-09-03T08:15:00.000Z"}};
    EXPECT_EQ(shown_time(e), "2026-11-30T12:00:00.000Z");
}

// improve-triage-judgement D10: a time in the future is never shown as past ("yesterday", "3 hours ago"); it shows its
// date, like an older time.
TEST(Format, FutureTimesShowTheirDateNotAgo) {
    const ui::Strings s = ui::load_bundle("en");
    const long long now = 1'796'050'000'000LL;
    const auto date = [](long long) { return std::u16string(u"DATE"); };
    const auto iso = [](long long ms) { return iso8601_utc(sys_clock::time_point(std::chrono::milliseconds(ms))); };
    EXPECT_EQ(format_relative(iso(now + 3 * 3'600'000LL), now, s, date), u"DATE");      // in 3 hours
    EXPECT_EQ(format_relative(iso(now + 26 * 3'600'000LL), now, s, date), u"DATE");     // tomorrow
    EXPECT_NE(format_relative(iso(now - 3 * 3'600'000LL), now, s, date), u"DATE");      // 3 hours ago stays relative
    EXPECT_NE(format_relative(iso(now + 20'000LL), now, s, date), u"DATE");             // a few seconds: now
}
