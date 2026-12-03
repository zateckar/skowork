## 1. Review

- [x] 1.1 Run the five read-only review passes listed in design.md Context, and classify each finding as minor or major. Verify: every finding cites file and line, and design.md lists the major ones as proposals.

## 2. Host and composition root (client/desktop-host)

- [x] 2.1 Contain failures at the RPC registry, the thread pools, the main-thread dispatch and the periodic pass (D1). Verify: the unit tests `Rpc.AThrowingHandlerFailsOnlyItsRequest`, `HostPools.AThrowingClosureDoesNotStopThePool` and `PeriodicPass.APassThatThrowsDoesNotBlockTheNextOne` pass.
- [x] 2.2 Make `RpcRegistry::find` return a shared handler and log duplicate registrations (D2). Verify: `Rpc.ReRegistrationKeepsAHeldHandlerValid` passes.
- [x] 2.3 Reorder shutdown so that queued work finishes before the objects it uses go, and give `WorkerHost` shared worker ownership and per-instance role locks (D2). Verify: the existing worker and host tests pass, and a quit during a transcription is checked in 6.3.
- [x] 2.4 Count executing Runs for the tray's Quit confirmation (D5). Verify: by code review against Tray Presence, and the manual check in 6.3.
- [x] 2.5 Add `App::notify_ui`, `rpc_reply`, `ServiceMethods`, `kUiAndDevPipe` and `parse_worker_role` (D3, D4), and use them. Verify: `ServiceMethods.UnavailableServiceAndStatusReplies` and `Workers.RoleNamesRoundTrip` pass, as do the existing Inbox, EvalRpc and Replay tests.

## 3. Foundations, tests and build

- [x] 3.1 Replace duplicated string, hex, time, encoding, RAII, socket and job-object code with shared helpers in `base/` and `platform/`, and fix the Remote task expiry offset. Verify: `base_tests` passes, including the new time tests and a `+01:00` expiry test.
- [x] 3.2 Reject duplicate migration versions, record bind failures, and add `Database::in_transaction`. Verify: the new storage tests pass.
- [x] 3.3 Add a `skowork_test` CMake helper, list tests individually in CTest, add shared test support, and align the build comments with client/build-pipeline. Verify: `ctest -N` lists individual tests, and every suite builds.

## 4. Agent core and tools

- [x] 4.1 Re-check rewritten tool arguments against their own resources and risk. Verify: a unit test where a hook rewrites a path to a denied folder ends with the call denied.
- [x] 4.2 Release replaced tool definitions; keep one source for tool recovery; share the unknown-outcome mapping and the browser and computer tool builders; validate tool definitions at registration; strip `rationale` once. Verify: the Runtime*, Tools*, Mcp*, Connector*, Browser*, Computer* and Apps* tests pass, including the new ones.

## 5. Domain services and native UI

- [x] 5.1 Use shared JSON readers, source references, one key–value state store and one `PolicyLookup`; fix the Teams day reference, make live triage and replay use one triage text, and surface messaging database failures; move the daily report digest collection into `report/` with tests. Verify: the Mail*, Triage*, Agenda*, Teams*, Meeting*, Knowledge*, Messaging*, Eval* and Report* tests pass, including the new ones.
- [x] 5.2 Unify status handling in the window, and share UI building blocks (action runner, widgets, placeholders, confirm dialog, error text, lifetime guard, timers, formatters, route builders) and the shell test harness. Verify: `ui_tests` and the Shell* tests pass, with unchanged goldens.

## 6. Build, test and validate

- [x] 6.1 Merge the area branches and build the client: `cmake --build --preset test` in `client/` (from a path without spaces). Verify: the build succeeds.
- [x] 6.2 Run every unit suite except `e2e_tests`. Verify: all pass, and the results are recorded in design.md Acceptance.
- [ ] 6.3 Acceptance, done with the user's app: quit from the tray while a Run is executing, and quit while a meeting transcription runs. Verify: the tray asks first, and the client exits within 10 seconds.
- [x] 6.4 Run `openspec validate improve-client-internals --strict` and `openspec validate --all --strict`. Verify: both pass.
- [ ] 6.5 Repeat the review on the merged result until it finds no new minor issues. Verify: the last pass's result is recorded in design.md Acceptance.
- [ ] 6.6 After every task above is checked, run `openspec archive improve-client-internals --yes`, then reread the merged specs under `openspec/specs/client/` for coherence. Verify: the archive succeeds.
