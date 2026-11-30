## Context
Triage sends the oldest pending events, up to 20, to the small Model role in one request (improve-triage-results D10). The answer must hold one result per event, each with the event's `id` and `revision` copied from the request. A mail's id is `mail:` plus its Graph id, about 150 characters; a Teams id joins the conversation and message ids. Any mismatch makes the whole answer invalid, and D10 then halves the batch, down to single events that are set aside as uncertain.

Evidence (add-evaluation-export design D7, client logs 26 to 30 November 2026):
- replay of 324 items with the live instructions: 60 results whose id or revision matched no event, 20 answers with the wrong number of results, 104 items in batches whose call failed;
- live log: the same failures, and answers cut off at the output limit;
- every failed call is logged as `classification failed: unavailable`, with no kind.

## Goals / Non-Goals
Goals: no batch fails because the model copied an identifier wrongly; answers fit the output limit; failed calls say why.

Non-goals: recency and staleness of items, the quality of the verdicts themselves, the batch size and the D10 halving. These are measured by the evaluation and handled by later changes.

## Decisions

### D1. Short keys per request
The request lists events as `{"key": "1", "text": ...}`, keys `"1"` to `"n"` in order. A result carries `key` instead of `id` and `revision`. The answer is valid only when it holds exactly one result for each key sent. The client fills each Classification's id and revision from the event it sent under that key, so the stored revision is the one evaluated, as before.

Alternatives considered:
- Hash the identifiers to 8 characters: shorter, but still a copy that can go wrong, and collisions need handling.
- Match results by position: the model reorders results (the first classifier test already does), so position is not reliable.

### D2. One short reason
The instructions ask for a reason of one short sentence, at most 20 words. The client keeps its existing 512-character limit on a reason. With D1 this shortens a 20-event answer by roughly 4,000 characters of copied identifiers, so it fits the 8,192-token cap with room to spare.

### D3. Failure kind for an unavailable call
When the model call fails, the error stays `unavailable` (so the D10 back-off and the quality counters are unchanged), and its message names the failure: `Triage is unavailable (<kind>).`, where the kind is the model failure code, with the HTTP status when there is one, for example `TIMEOUT` or `RATE_LIMIT, HTTP 429` (client/model-access failure codes). The provider's message is never included. The triage log line and the evaluation replay's failure detail show it.

### D4. The results array alone is accepted
After D1 to D3, replays on 30 November 2026 still had 5 of 16 batches invalid ("the answer has no results array"). Keeping the answer text of a replay (add-evaluation-export D10) showed all five were the right results as a bare JSON array, without the `{"results": ...}` wrapper. The classifier now reads a top-level array as the results array; text around it, nested arrays and every other check stay invalid. A second earlier failure, "a result has an unknown outcome" (20 items), did not recur; the replay now keeps such answers when it does.

## Risks / Trade-offs
- [Risk] A changed answer format could be followed less well by the small model. -> Mitigation: the evaluation replay measures the failure rate before and after (task 3.2).
- [Trade-off] The instruction identifier changes, so verdicts made after this change are scored separately from earlier ones. This is intended.

## Migration Plan
None: pending events are sent in the new format on the next attempt. Stored results are unchanged.
