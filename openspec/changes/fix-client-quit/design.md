## Context
The user reported three quit problems: Quit is ignored, Quit takes about four minutes, and the process stays after it has logged "stopped". On 1 December 2026 they were measured on the user's real data:

- **0.2.0 as installed:** Quit through the local pipe took 60 s before "stopped". The process then exited at once.
- **A build with timing around every shutdown step:**
  - Quit was accepted at once ("quit confirm: allowed"), and the message loop ended in the same millisecond.
  - Then `knowledge_svc->stop()` took 160,932 ms. Everything after "stopped" (UI, workers, pipe, App destructor) took 15 ms.
  - Thread stacks taken with gdb during the wait showed the main thread in `App::shutdown` at `knowledge_svc->stop()`. The knowledge thread was in `KnowledgeService::extract_step` → `ModelClient::chat` → `HttpClient::send` (WinHttpQueryDataAvailable), with an empty cancel token.

"Ignored" is the same thing seen from outside. The quit was accepted, but nothing appeared in the log for minutes, so a second Quit seemed to do nothing. The quit flag discards it.

## Goals / Non-Goals
- **Goal:** Quit exits within seconds, whatever background work is doing, and loses no work.
- **Goal:** a slow quit can be traced from the log.
- **Non-goal:** cancelling non-model HTTP requests (Teams sync, Graph). They were not seen holding up a quit, and mail sync already has a cancel token.
- **Non-goal:** stopping a Tool or worker process that does not respond. The existing 2 s waits and termination stay.

## Decisions

### D1 The model client ends its requests at quit
`ModelClient::close()` cancels every request in flight and every retry wait. Later requests fail at once with `CANCELLED` and are never sent. A request without a caller token gets one of its own while it is in flight, so close() can cancel it too. `App::shutdown` calls close() first, before anything is joined.

- **Alternative:** a cancel token for each background service, passed into each of its model calls. That needs 8 call sites in 5 services, and any new call made without a token would bring the problem back.
- **Ruling:** the central close() covers every present and future caller. It costs one mutex-guarded list per request.

### D2 Cancelled is not failed
A background service that receives `CANCELLED` stops without recording anything.

- **Triage:** the classifier returns the error code `cancelled` instead of `unavailable`. The step then leaves the events pending, with no last_error, no failures count, no backoff and no `batch_failed_*` quality counter.
- **Agenda detection:** the items keep their attempt count and retry time.
- **Knowledge:** keeps its extraction failure state only in memory, and that state ends with the process. Nothing changes there.
- **Runs:** already recover an interrupted Run as failed at the next start (client/agent-runtime). That is unchanged.

### D3 Quit is traced
`App::shutdown` logs "quitting" when it begins. It logs every step that takes 1 s or longer as `quitting: <step> took <n> ms`, without content. The steps are:

- evaluation, runs and report;
- teams, meetings, knowledge, mail and triage;
- tools;
- connections and workers;
- queued work and storage.

### D4 The hang after "stopped" was not reproduced
Earlier quits with a helper script once found the process alive 45 s after "stopped". In both measured quits, everything after "stopped" took at most 15 ms. Without evidence there is no fix for it. The D3 log, and the "stopped" line that comes last, will show where a future hang sits.

## Risks / Trade-offs
- **Risk:** work in progress at quit is repeated after the next start, such as an extraction batch or a triage batch. It is paid for twice.
  - **Mitigation:** this is the same cost as a crash today, and it happens only at quit.
- **Risk:** a caller that keeps using the model client after close() gets `CANCELLED`.
  - **Mitigation:** close() is called only by `App::shutdown`, and all callers end before the client is destroyed.
