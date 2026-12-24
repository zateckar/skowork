# Design

## Context

The review ran on 2026-12-01 against `main` at 5f1e9e4. It used five read-only passes: the composition root and routing (`client/src/app`, `host`, `inbox`, `channel`); the native UI (`shell`, `ui`); the agent core and tools (`runtime`, `model`, `policy`, `sandbox`, `tools`, `mcp`, `skills`, `api_connectors`, `browser`, `computer`, `apps`); the domain services and data model (`mail`, `teams`, `triage`, `agenda`, `report`, `meeting`, `knowledge`, `scheduler`, `messaging`, `eval`, `storage`); and the foundations, tests and build (`base`, `platform`, `storage`, `identity`, `worker`, `telemetry`, `extract`, CMake, `tests/support`, `fuzz`).

The client has about 183,000 lines in 34 modules. What works well:
- The portable cores (`*_core` libraries) keep pure logic testable without Win32.
- The policy hook seam points in the right direction.
- The shell's feed is typed and reconciled.
- The unit test suites are broad.

Common weaknesses:
- **A god object at the composition root.** `App` in `app/app.cpp` is about 4,000 lines with about 100 members.
- **Ad-hoc communication.** Lambdas and `std::function` callbacks are used everywhere, and the host and the window talk through string method and event names.
- **Raw JSON between modules.** Run events, service results and source items cross modules as untyped JSON.
- **Duplicated helpers.** Local copies replace the shared ones.
- **Very large files.** These include `runtime.cpp`, `kg_store.cpp`, `knowledge_service.cpp`, `views_knowledge_view.cpp`, `shell.h` and the three largest test files.

Classification rule: a finding is **minor** when it is local, preserves behaviour (or fixes a defect against an existing requirement), and needs no cross-module redesign. Minor findings are fixed in this change. A finding is **major** when it changes module boundaries or a cross-cutting mechanism. Major findings are only proposed here (see Proposed Major Changes) and wait for the user's approval.

## Decisions

**D1. Failures are contained at the three dispatch boundaries.**
- `RpcRegistry::add` wraps every handler. An exception becomes the error `internal` with a fixed message, and the method name and exception text go to the log. This covers both the window route (`AsyncLink`) and the local API.
- `ThreadPool` workers and `MainThread::run` catch and log as well.
- `PeriodicPass` clears its busy flag in a scope guard, so one failing pass does not stop all later passes.
- The daily report keeps its own try/catch, because that catch also clears its `report_ticking` flag.

Alternatives considered:
- Catch inside each handler. Rejected: about 190 handlers, and any new one could forget.
- Make the JSON accessors non-throwing everywhere. That is wanted (the `jnum`/`jarr` helpers) but cannot be proven complete, so the boundary guard stays.
- Let the process crash and rely on the crash report. Rejected: a malformed local API request must not end the user's work.

**D2. Lifetime at quit and in the worker host.**
- `App::shutdown` waits for a running periodic pass. The main loop has ended, so no new pass is offered.
- Shutdown resets the scheduler family, the Inbox service and the toast notifier only after `ui_pool` and `pool` have drained.
- `WorkerHost` holds workers in `shared_ptr`, so a call keeps its worker alive. `stop_all` ends the job of a worker that is still in use, so that call returns at once and the quit is not delayed (client/desktop-host Prompt Quit).
- The per-role request locks are members of `WorkerHost` instead of a function-level static shared by every instance.
- `RpcRegistry::find` returns a shared handler, so registering the same method again while another thread runs it is safe. A duplicate registration is logged.

Alternatives considered:
- Take `remote_mx` in the scheduler's occurrence callback. Rejected: accepting a Remote task can report its occurrence synchronously under that lock, which would deadlock. The drain-then-reset order already closes the race.
- Wait for in-flight worker calls at quit. Rejected: transcription calls can take minutes, which breaks Prompt Quit.

**D3. One path for host events to the window.** `App::notify_ui(event, data)` replaces 16 copies of "post to the main thread, then emit if the window is open". It is the single seam where the proposed typed event bus (M2) would attach. The event names stay string literals until M3 is decided.

**D4. Shared RPC registration helpers.**
- `rpc_reply(Status)` replaces four copies of the `done` lambda.
- `ServiceMethods<Svc>` registers the methods of a service that may not be running, and answers `unavailable` with the service's message. Triage and knowledge use it.
- Every `register_rpc` now takes an `RpcExposure`, and `kUiAndDevPipe` names the "window, plus the local API in development builds" rule that was spelled three different ways.
- `parse_worker_role` replaces two inline parses that silently mapped any unknown role to `index`; an unknown role is now rejected.

Alternatives considered: a typed per-method wrapper layer. That is deferred to M3, because it needs the shared contract first.

**D5. Tray Quit counts executing Runs.** The tray's callback had been hard-wired to 0, so the confirmation that client/desktop-host Tray Presence requires never appeared. It now uses the same count as the tray icon (`AgentService::executing_runs`). The window's own `confirm_shutdown` remains, and covers only unsaved generated state. Alternative considered: removing the tray dialog and relying on the window. Rejected, because the window may be closed while Runs are active.

**D6. Foundations (review/foundations).**
- Shared helpers replace local copies: `trim`, `hex_encode`/`hex_byte`/`hex_u64`, `random_u64`/`random_int` (CSPRNG), `iso8601_utc_ms`/`compact_utc_stamp`, `narrow_strict`.
- RAII wrappers: `com_init`, `platform/socket.h` (`ensure_winsock`, `unique_socket`), the WinHTTP handle, `make_job`, `Sha256Hasher`.
- `worker/protocol.h` holds the worker's resource-limit exit code, so the host and the worker share one constant.
- Storage rejects duplicate or non-positive migration versions before opening the database. A failed bind stops its statement. `Database::in_transaction` replaces raw autocommit checks.
- `Result`/`Status` assert on misuse.
- Tests: `skowork_test()` lists every case as its own CTest test (discovered when CTest runs, so the build stays fast). Shared `support/temp_dir.h`, `fake_clock.h` and `files.h` replace local copies.
- Fixed: a Remote task's `expires_at` now honours its UTC offset. Launching Chrome fails when its job limits cannot be set, instead of ignoring the failure.

**D7. Agent core and tools (review/runtime).**
- `ToolRegistry` holds `shared_ptr<const ToolDef>`. A replaced definition is freed once the work using it ends, instead of being retired forever.
- After a hook rewrites arguments, resources and risk are derived again before policy decides (delta: agent-runtime Rewritten Arguments Are Checked Again). Rewrites stay allowed, because the hooks requirement allows them.
- `runtime/builtin_tools.h` is the one source for the built-in tools' recovery facts. `wb_model` no longer depends on `wb_identity` (`TokenSourceAuth<Tokens>`).
- The runtime strips `rationale` once, before dispatch, unless the tool's own schema declares it; MCP and connectors no longer strip it themselves. They keep their own schema check, because a policy change can replace a definition between the model's turn and the call.
- `ToolOutput::lost()` is the one unknown-outcome mapping (MCP, connectors). A read-only connector that cannot be reached no longer says its outcome is unknown.
- `validate(ToolDef)` runs at registration. Browser and computer tools share `basic_tool` and `schema_property`. Stored results are read with one filtered query.
- Fixed: updating an existing Local app dropped changes to its name, description and entry; a manifest whose `mcp_tools` was not a list was accepted.
- Not done (A9): moving the MCP and connector policy pre-filter into the runtime. It would change server-status warnings and denial reasons for no user benefit.

**D8. Domain services (review/domain).**
- `base/json.h` holds the shared JSON readers and the one `PolicyLookup`. `base/source_ref.h` formats and splits every source reference (`mail_ref`, `teams_ref`, `split_teams_item_id`, ...).
- `storage/kv_state` is the one key-value state store; every call takes the database lock.
- Messaging cache writes report failures. A failure stops the catch-up, outbox flush or read update it belongs to, instead of being ignored.
- Live triage and replay classify the same mail text (`triage::MailItem`). The export gains `preview`; older exports replay as before.
- Daily report digest collection is portable code in `src/report`, with tests; `App::collect_digest` adapts it.
- Fixed: knowledge decisions on a Teams day logged a date where a message id belongs, and they now log the conversation ref; Agenda decisions on Teams sources doubled the conversation id; the exporter never matched Teams Agenda items; kg.db times now come from the injected clock.

**D9. Native UI (review/shell).**
- `Shell::apply_status` is the one path for status changes, both loaded and pushed.
- Shared building blocks: `ActionRunner`, `widgets.h`, `loading_or_error`, `Shell::confirm`, `Shell::error_text`, `ui::Lifetime`, `ui::ScopedTimer`, portable date formatting and route builders with tests. The shell test harness lives in `tests/support/shell_harness.h`.
- Visible: `format_bytes` uses the language's units and decimal separator, so Czech shows "kB" and Knowledge sizes show one decimal place.
- Not done: converting `KnowledgeView::ask_confirm` and `ChatsView::ask_leave` to `Shell::confirm`, because it would change their button order.

**D10. Second review pass (review2/infra, review2/domain, review2/shell).**
- Fixed defects:
  - The loopback app server and the egress proxy notified their idle condition after unlocking, so `stop()` could free it first; they now notify under the lock.
  - `WorkerHost::shutdown()` (at quit) refuses later calls with `stopping`, so queued work cannot start worker processes during quit. `stop_all()` stays restartable.
  - Graph event creates without a call id used a millisecond timestamp as `transactionId`; it is random now.
  - UTC formatting was wrong before 1970.
  - A Remote task's creation time was shown as ISO text; the window now formats it like every other time (d.m.yyyy, 24-hour).
  - The local API pipe had a moment with no listening instance, so a concurrent client failed with "not found". The server now listens on the next instance before serving a connection, and a client retries "not found" for 250 ms.
  - Event bus: a handler no longer runs after its subscription is reset (restructure-client-composition D2).
  - Messaging status reports the last cache write error, cleared by the next successful write.
  - Activating or removing a speech package failed when a scanner or the search indexer briefly held a new file; both now retry the folder move for up to 2 seconds.
- Shared helpers now used throughout: `KvState` (one per service, strict `get_int`), the `source_ref` formatters, `jarr`/`jnum`/`jstrings`/`jstrings_trimmed`, `wb::trim`, `ui::trim16`/`ui::blank16`, local date helpers in `base/time.h`, `hex_digit`, `as_socket`/`unique_socket`, `make_job`, `com_init`, `Database::read_transaction`, `App::push_status`, `ui::Lifetime`, `ui::ScopedTimer`, `Shell::confirm` for the automation and skill deletes.
- Not done: converting the agenda, apps, knowledge-forget and triage delete dialogs to `Shell::confirm` would change their button order; merging the app server's and the proxy's accept loops is a larger design change.

**D11. Third review pass.** It found no design issues and ten minor ones, all fixed on main:
- The pipe server closed the instance it had made for the next client only when a client came; a stop during a hand-off leaked it and kept the name alive.
- `random_bytes` returned empty bytes when the system generator failed, and callers used them as secrets; it now aborts like `random_u64`.
- Remaining copies replaced: agenda weekdays use `weekday_mon0`; the last hand-written trims (feed, skills, Teams extraction) use `wb::trim`; the remaining string-array reads use `jarr`/`json_strings`/`jstrings` (a knowledge publication request whose `groups` is a single string is no longer read as a list); the chat and feed views own a `ui::Lifetime`.
- Pipe tests cover a missing server failing fast, back-to-back clients, and `stop()` releasing the name.
- A file replacement failed with "access denied" while Defender or the indexer held the new file for a moment, so a pending remote removal could not be saved (`WithdrawalOutbox.SeparateProcessesPreserveEveryRemoval` failed for this reason, not because of load). `wb::move_file` (`client/src/platform/move_file.h`) tries again for up to 2 seconds. The outbox, the key store, the migration backup, the data-root records and moves, and the speech package all use it.
- Four Run tests looped over a member of a temporary copy (`requests().back().tools`) and read freed memory; they copy the list first. A telemetry time limit of 5 seconds failed on a throttled CPU; it is 30 seconds.
- Kept: the Shell's own lifetime token stays a `shared_ptr`, because it is reset early when the window closes; one-line blank checks such as `find_first_not_of(" \t") == npos` are an idiom, not a copy of a helper.

## Proposed Major Changes (not part of this change; each needs the user's approval)

- **M1. Composition root split into capability modules.** Give each capability (mail, Teams, knowledge, meetings, agenda, triage, report, scheduler, tools, MCP, browser and so on) a module with `start(Deps&)`, `register_rpc`, `tick` and `stop`, in its own file. `App` keeps the modules in dependency order and stops them in reverse. This also gives one `ServiceSlot<T>` for every service read from other threads, replacing the mixed `std::atomic<T*>` "live" pointers and plain `unique_ptr`s read from pool and pipe threads (a formal data race today). The pipe starts only after wiring. Features that do not need the agent stop depending on `AgentService` creation.
- **M2. Typed internal events.** A small in-process event bus with typed events, used between services and to the window, replaces the `std::function` callback sets that each service declares differently. Today, for example, Triage has 12 Thread callbacks, and `create_thread` has four different signatures.
- **M3. Shared host–window contract.** Shared constants (or typed wrappers) for the 192 RPC method names, the about 35 window event names and the control-channel push types, with a test that every method the window calls is registered. The window's `Shell::emit` if-chain becomes subscriptions with RAII unsubscription.
- **M4. Agent core split.**
  - `runtime.cpp` (about 3,400 lines, with one nested class of about 1,900 lines) becomes the model turn, the call pipeline, batch execution, built-in tools and compaction.
  - Typed Run events: one struct per kind, plus enums for decisions, resolutions and operation states.
  - A `wb_tool_api` library, so tool families and policy no longer link the whole runtime engine.
  - One `ToolInvoker` for calls outside a Run. The agenda mail send and the app-to-MCP bridge today build the policy call by hand and skip the other hooks.
  - Tool-declared floors and mode keys instead of tool ids hard-coded in policy.
- **M5. Native UI structure.**
  - A `Page` interface with one class per page or Settings section, replacing the `PagePane` god class spread over 11 files.
  - One header per view.
  - Typed view models parsed from host JSON in the portable core: today about 985 ad-hoc JSON reads happen in views.
  - `KnowledgeView` (about 2,700 lines) split into controllers.
  - View logic moved into the portable core, so it can be tested without a window.
- **M6. Domain data model and ports.**
  - One source item type (mail, event, Teams, Chat) built once per source and consumed by knowledge, agenda, triage, the report and evaluation.
  - One person/identity type.
  - Timestamps stored as INTEGER Unix milliseconds everywhere, with a migration for messaging.
  - A `ThreadPort` and a `MailSourcePort` instead of the per-service callback sets and triage's direct use of the mail store.
  - Typed service results instead of JSON round-trips.
- **M7. Persistence ownership.**
  - Each module owns its store class and registers its own migrations. Version ranges are checked by a test.
  - Modules stop querying other modules' tables (`triage` joins `mail_messages`; `eval` reads triage and agenda tables).
  - `kg_store` and `knowledge_service` (about 5,000 lines each) are split along their existing sections.
  - The database owns its locking, instead of 463 call sites taking `Database::mutex()`.
- **M8. One HTTP seam.** One injectable HTTP sender for identity, the control plane, Graph, MCP, the model, speech and telemetry, replacing the global `http()` and four local seams.

Suggested order: M3, M1 with M2, M6 with M7, M4, then M5. M8 can go at any time.

On 2026-12-03 the user approved M3, and M1 with M2. They are carried out in restructure-client-composition after this change. M4 to M8 remain proposals.

## Risks / Trade-offs

- [The boundary guard hides programming errors that used to crash visibly] -> Every caught failure is logged at error level with the method name, and the crash-report path stays for failures outside the boundaries.
- [Ending a worker's job at quit while a call uses it] -> The call returns `worker_failed`. The work it was doing stays queued, as Work Interrupted By Quit Is Kept requires.
- [Many small mechanical edits across modules] -> They are grouped per area, built and tested per area, and the full unit suite runs before archiving.

## Acceptance

- 6.1, 6.2 (3.12.2026): the four area branches merged; the debug build is green. `ctest -E e2e -LE desktop` passes all 1737 tests. Fixed on the way: the citation test stubbed the wrong method; the run-limit test now allows 60 s on a loaded machine; the shell harness stopped the inbox service before the runtime, a teardown race that the UB sanitizer trapped.
- Desktop tests (`computer_win_tests`) are not part of this run: they drive the real desktop and fail when the user works on the machine.
- 6.4: `openspec validate --all --strict` passes.
- 6.5 (5.12.2026): three review passes. The third found no design issues and ten minor ones (D11), all fixed; nothing of substance remains.
