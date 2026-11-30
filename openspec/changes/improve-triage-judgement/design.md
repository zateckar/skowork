## Context
A relevance request holds the user's responsibilities and up to 20 events, each a short text: for a mail its sender, subject, received time and body (`triage::mail_event_text`). The model returns outcome, action and category per event (harden-triage-batches). The client then opens a suggestion Thread for action required, starts a preparation Run in it, and the Run's messages set the Thread's last activity to now.

Measurements on the user's data (324 items, 304 with a result, labels reviewed by the user): action required precision 43 %, recall 76 %, uncertain 46 %, stale items marked required 25 to 30 %. The user's responsibilities text is empty.

## Goals / Non-Goals
Goals: fewer uncertain verdicts, no action required for items whose moment has passed, an honest date in the Inbox, and a usable result with empty responsibilities.

Non-goals: changing which Sources are triaged, the batch format, or the Inbox sort order.

## Decisions

### D1. Context in the request
The request data gains `"now"`: the current time in the same ISO-8601 UTC form as the events' Received and Sent lines, for example `2026-11-30T17:05:00.000Z`, so the model compares like with like. Each event's text gains lines after its header:
- mail: `To you: directly | in Cc | not by name`, then `Recipients: <n>` (To plus Cc), then `You replied: yes` when the user replied in the conversation after this mail (`MailStore::user_replied`);
- Teams: `Conversation: one-to-one chat | group chat | meeting chat | channel`, and `Mentions you: yes` when it does.

The user's addresses are the ones Agenda already uses (`agenda::Identity::emails`). The replay builds the same lines from the export: `to`, `cc`, `user_replied`, `conversation_type` and `mentions_me`, with `now` taken from the replay's clock.

Alternative considered: send structured fields instead of text lines. Rejected: the event text is already the unit the instructions talk about, and lines keep the request format of harden-triage-batches.

### D2. Instructions
The instructions add, in order:
- Judge as of "now". An event whose deadline, meeting or question has passed, or that the user already answered, does not require action; give info or not_relevant.
- An event addressed to many people or not to the user by name is usually not_relevant or info, unless it asks the user personally.
- When responsibilities are empty, an event is relevant when it is addressed to the user personally or asks something of them.
- Use uncertain only when the event gives no basis to judge.

### D3. Lapsed items keep information, never action
After the model answers, the client applies one rule, `triage::lapsed(scope, source_ms, now_ms)`: a mail or Teams message received more than 14 days before evaluation, or a calendar event whose end is before evaluation, is lapsed. A lapsed result with action required becomes action info, with its reason and category kept. So it appears in the Daily report, not as a suggestion Thread. The same function runs in the replay, so the evaluation measures what the user would see.

14 days: the labelled sample has no item older than 14 days that still needed action, and a request older than two weeks with no reply is better shown as information.

### D4. Notice for empty responsibilities
While the responsibilities text is empty and triage is on, the triage settings show the notice "No responsibilities yet: triage can only tell what is addressed to you personally." in the user's language.

### D5. Source date in the Inbox
A suggestion Thread's origin reference gains `source_at`, the item's time in ISO-8601 UTC (received or sent time; the start for a calendar event). An Inbox row whose origin is triage and whose reference has `source_at` shows that time instead of the last activity. Sorting stays by last activity. Rows created before this change have no `source_at` and show their last activity as before.

### D6. Lapsed items are not taken in
The user's example (30 November 2026): a mail of 7 October became "Needs your action" on 26 November. The export shows 838 of 1,015 mail verdicts made more than 14 days after the mail arrived, almost all on 24 to 26 November, when the client moved to local Outlook and mail ids changed, so triage saw the whole history as new mail. 253 of them were marked action required.

So triage does not queue an item that is already lapsed (D3) when it takes it in, whether it is new to triage or a changed revision of a known item. A known item that is not queued keeps its current state. This also saves the model calls such a resync would cost.

### D7. One cleanup of lapsed suggestions
Once, on the first sweep after this change is installed (state key `lapsed_cleanup`), triage goes through suggestion Threads whose source is lapsed:
- an `open` suggestion becomes `withdrawn`;
- a `started` suggestion keeps its state, because automatic preparation and the user's Start work cannot be told apart for items started before the decision log existed.

In both cases the Thread's origin reference gets action `none`, so "Needs your action" goes away. The title, the reason and the Thread stay, and no Run is cancelled. Nothing is written to the User Decision Log, because the user decided nothing.

### D8. The No action needed button names an action
The button reads like a verdict next to a Request label and a preparation question. Its label becomes "Mark as no action needed" (de: „Als ‚keine Aktion nötig‘ markieren“, cs: „Označit jako bez akce“). Behaviour is unchanged.

## Risks / Trade-offs
- [Risk] Longer event texts use more tokens: about 30 more per event. -> Accepted; the evaluation records tokens per item.
- [Risk] The model may now mark real but older requests as info. -> D3 keeps them in the Daily report, and the replay measures recall against the user's labels.
- [Trade-off] Sorting by activity with a shown source date can place an older date above a newer one. Changing the sort is out of scope.

## Migration Plan
None. New requests use the new context; existing suggestions keep their state.
