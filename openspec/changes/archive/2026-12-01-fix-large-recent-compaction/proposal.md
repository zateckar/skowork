# Proposal

## Why

On 2026-12-01 the product owner reported a Thread whose context reached 100%. Automatic compaction did not bring it down, and "Compact now" failed as well. The Thread could not continue. The reporter suspected a large model answer.

Compaction always keeps the most recent messages (`compaction_keep_messages`, 6) out of the summary. When one of those messages is large, such as a long model answer, the kept messages alone stay above the compaction target. Automatic compaction then summarises only the small older messages, and its second pass finds nothing older to summarise and stops silently. Manual compaction fails with "the Thread is too short to compact" when the Thread has six messages or fewer after the last checkpoint. The next request goes over the budget and the Run fails with `context_length`, whose remedy, "Compact", fails the same way. The diagnosis is in design.md.

## What Changes

- When the messages compaction would keep do not fit within the compaction target, the runtime keeps fewer of them. It moves the boundary later, until the kept messages fit or only the messages that must stay remain: the latest user message and the tool calls without results. Everything else, including the latest answer, can be summarised. Messages too large for one summarizer request are summarised in parts, as before.
- Automatic and manual compaction use the same rule. The full history stays stored, as before.

Out of scope:
- The trigger, the target and the Working Context Budget (improve-skowork-and-knowledge-control).
- Capping the size of a model answer itself (handle-output-limit).

## Capabilities

### New Capabilities
- None.

### Modified Capabilities
- `client/agent-runtime`: adds Compaction Of Large Recent Messages.

## Impact

- **Roadmap:** Hardening. Depends on add-agent-runtime. Compatible with fix-idle-thread-compaction, which compacts after a final answer with this rule.
- **Code:** `client/src/runtime/context.cpp` (the boundary), `client/src/runtime/runtime.cpp` (compaction of a Thread and of a child Run).
- **Data:** none. A checkpoint whose boundary is after the last stored message points one sequence past it, which the existing record format and Thread view already handle.
- **Cost:** a large recent message is summarised once, in parts when needed. Without the change the Thread could not continue.
