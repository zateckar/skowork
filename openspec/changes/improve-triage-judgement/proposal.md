## Why
The user saw a months-old mail in the Inbox as "5 hr ago" and "Needs your action", and asked for common sense in triage. The evaluation (add-evaluation-export design D7; harden-triage-batches tasks 3.2) measures the same problem on 324 of the user's items: 46 % of verdicts are uncertain, fewer than half of "action required" verdicts are right, and 30 % of items whose moment has passed are still marked as needing action.

The causes are in what triage knows:
- The model sees each item's date but not today's date, so it cannot tell an old request from a new one.
- It does not know whether the user is a direct recipient, one of many in Cc, or reached through a list, nor whether the user already replied.
- The user's responsibilities text is empty, and the instructions give no rule for that case.
- An Inbox entry created by triage shows the time of the preparation Run, not the time of the item.

## What Changes
- Each relevance request states the current date and time. Each mail states how the user was addressed (To, Cc or neither) and the number of recipients, and whether the user already replied. Each Teams message states the kind of conversation and whether it mentions the user.
- The instructions say that an item whose moment has passed, or that the user already answered, does not require action; that uncertain is only for items with no basis to judge; and how to judge when no responsibilities are given.
- A mail or Teams message older than 14 days when evaluated, and a calendar event that has ended, never get action required: such a result is kept as information.
- Settings show a notice while the responsibilities text is empty.
- The Inbox shows the date of the source item for an entry triage created.
- Triage does not take in items that are already lapsed, such as mail history that reappears after a change of mail ids, and once removes "Needs your action" from existing suggestions whose source is lapsed.
- The No action needed button is labelled as an action: "Mark as no action needed".
- Calendar triage looks only at events starting within 7 days, and at the next occurrence of a recurring series; suggestions for events that move out of that window are deferred until they come back.

## Capabilities

### New Capabilities

### Modified Capabilities
- `client/event-triage`: the context of a relevance request, lapsed items, triage without responsibilities.
- `client/work-inbox`: the date shown for an entry that triage created.

## Impact
- `client/src/triage/{classifier,triage}.{h,cpp}`, `client/src/eval/replay.cpp` (the replay builds the same context from the export and applies the same rule), `client/src/app/app.cpp` (the user's addresses and conversation kind for triage), `client/src/shell/{inbox_model,views_list,views_triage}.cpp`, UI strings en, de and cs.
- The triage instructions change, so the triage instruction identifier changes.
- Roadmap position 59. Depends on harden-triage-batches (request format) and add-evaluation-export (measurement).
- Out of scope: Teams and calendar triage being off by default, batch size, Agenda and knowledge steps, sorting of the Inbox.
