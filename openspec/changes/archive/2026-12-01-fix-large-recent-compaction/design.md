# Design

## Context

Checked in the code on 2026-12-01 (client f25a103).

**What compaction keeps.** `compaction_boundary` (`client/src/runtime/context.cpp`) returns the first message to keep: the `compaction_keep_messages` (6) most recent messages stay, the boundary never falls on a tool result, and never after an assistant message whose tool calls have no result yet. When the Thread has no more than 6 messages after the last checkpoint, it returns none, and `AgentRuntime::compact` fails with `nothing_to_compact`. The size of the kept messages is never considered.

**Automatic compaction.** `maybe_compact` (`client/src/runtime/runtime.cpp`) compacts when the calibrated request estimate reaches the trigger, then again at most once while the estimate stays above the target and decreases. `compact_now` records every failure in the Activity log except `nothing_to_compact`, which is silent.

**What fails.** A large model answer is one of the 6 kept messages. The first pass summarises the small older messages, so the estimate drops a little but stays above the target. The second pass finds no more than 6 messages after the new checkpoint and stops silently. The Thread rests above the trigger, and grows with every message until the request estimate exceeds the input budget. The Run then fails with `context_length` ("could not be reduced"), and its primary remedy, "Compact", fails with `nothing_to_compact` ("the Thread is too short to compact"). Retry is not offered. The Thread cannot continue.

**Reproduced.** `RuntimeCompaction.LargeRecentAnswerIsCompactedBelowTheTrigger`: after a fifth Run whose answer is larger than the target, the Thread's usage was 7,340 tokens against a trigger of 7,027, with a compaction record. `RuntimeCompaction.ManualCompactionReducesALargeRecentMessage`: manual compaction of a Thread with one large answer failed with `nothing_to_compact`. The reporter's data was not read: the local API pipe does not expose Thread methods in this build.

## Decisions

**D1. Keep fewer recent messages when they do not fit.** `compaction_boundary` takes an optional test of whether the messages from a candidate boundary onwards fit. When the messages from the usual boundary do not fit, the boundary moves to the next valid position (not a tool result, not after an assistant message with unanswered tool calls) until they fit. When none fits, it takes the last valid position, so only the messages that must stay remain. The latest user message is carried by the checkpoint as before (Context Compaction).

**D2. What "fit" means.** The kept messages, calibrated for the main role, must be at most the compaction target minus the calibrated estimate of the configured system prompt, the last request's tool definitions of the Thread (as the context indicator uses them) and room for the summary (`kSummaryRoomTokens`). These are the parts of the next request that compaction cannot reduce. When the budget is not known, the size is not tested and the boundary is the usual one.

**D3. A boundary after the last message.** When every message can be summarised, the boundary is one sequence past the last stored message, in that message's Run. The Thread view keeps messages at or after the boundary, so every later message of that Run and every later Run stays in view. No change to the record format.

**D4. One pass usually suffices.** Because the first pass already keeps only what fits, the second pass of `maybe_compact` is needed only when the summary itself is large. `nothing_to_compact` stays silent: it now means only that there is nothing to summarise.

**D5. Child Runs.** `compact_run` uses the same boundary with the same test, so a child Run with a large recent tool result or answer is reduced the same way.

## Risks

- A large latest answer is replaced by a summary of at most 400 words. The full answer stays in the Thread's history and on screen; only the model's view is reduced. Without the change the Thread could not continue.
- A latest user message larger than the budget still cannot be reduced, because it must stay. The Run fails with `context_length`, as specified for that case.

## Acceptance

- 2026-12-01, before the change: `RuntimeCompaction.LargeRecentAnswerIsCompactedBelowTheTrigger` failed (usage 7,340 against a trigger of 7,027 after the Run) and `RuntimeCompaction.ManualCompactionReducesALargeRecentMessage` failed (`nothing_to_compact`).
- After the change, both pass. Two tests asserted the old behaviour and now expect the new one:
  - `ModelRemappingRechecksTheRequestBudget`: after the window shrinks, the earlier 220,000-token message used to make the next Run fail without a request. It is now summarised, the Run succeeds, and no agent request above the new budget is sent.
  - `MultiplePassesCoverAllMessagesBeforeOneCheckpoint`: the two kept messages (about 4,000 tokens) do not fit the 12,000-token window's target, so all ten parts are summarised, still over several passes.
- `win_tests --gtest_filter=Runtime*:StablePromptPrefix*:Inbox*`: 208 passed, 2 skipped (crash-spike children run only as subprocesses), 0 failed.
- Not checked in the running app with the reporter's Thread: the local API pipe does not expose Thread methods.
