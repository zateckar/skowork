## Why
The evaluation baseline of 30 November 2026 (add-evaluation-export design D7) shows that triage fails in whole batches. A replay with the live instructions failed 184 of 324 items (57 %): 80 because a result's id or revision did not match an event, and 104 because the gateway call failed. The live log shows the same failures since 26 November, plus answers that were cut off. After each invalid response the batch is halved, so items end up sent alone and set aside as uncertain, and the queue falls behind: no inbox mail received after 24 November has a verdict.

Two causes are in the request itself. The model must copy each event's source identifier (about 150 characters for a mail) and revision back exactly, and one wrong character fails the batch. The same copies, and unbounded reasons, make the answer long enough to be cut off. A third problem hides the rest: every gateway failure is reported only as "unavailable", so neither the log nor a replay says whether it was a timeout, a rate limit or an HTTP error.

## What Changes
- Each event in a triage request is identified by a short key local to that request. The model no longer sees or repeats source identifiers or revisions; the client maps results back by key and keeps the revision itself.
- The model is asked for a reason of one short sentence, so 20 results fit well within the output limit.
- A failed gateway call is logged and reported with its failure kind (the model failure code, such as `TIMEOUT`, and the HTTP status), never with provider text or content.

## Capabilities

### New Capabilities

### Modified Capabilities
- `client/event-triage`: how a batch identifies its events, how long a reason is, and how a failed call is reported.

## Impact
- `client/src/triage/classifier.{h,cpp}`: request and response format, failure detail. The instructions change, so the triage instruction identifier changes (client/evaluation).
- `client/tests/fixtures/instructions/triage.instructions.txt` and the model fakes in triage, mail, eval and runtime tests.
- No storage, policy or UI change.
- Roadmap position 58. Depends on improve-triage-results (D10 batch halving, which stays) and add-evaluation-export (the replay that measures this change).
- Out of scope: item age and staleness in triage, verdict quality, batch size.
