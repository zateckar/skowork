# Design

## Context

This change implements proposals M1, M2 and M3 from `improve-client-internals/design.md`, which the user approved on 2026-12-03. Facts as read on `main` after improve-client-internals:

- `App` (`client/src/app/app.cpp`) is a struct with about 100 members.
  - Start-up runs in `run_app` in this order: `register_rpc`, the pipe start, `start_identity_and_channel`, `start_agent`.
  - `start_agent` creates the model, the policy enforcer, local apps, browser, computer, the agent service, the core tools, MCP, apps, skill authoring, the scheduler, mail (which starts triage), Teams, knowledge, meetings, messaging, the Agenda and the report, in that order.
  - Telemetry and the Inbox are started from `start_storage` and `start_agent`.
  - `App::shutdown` stops and releases them by hand, in an order that improve-client-internals D2 corrected.
- Cross-thread access to services uses six `std::atomic<T*>` "live" pointers, one `mcp_mx`-guarded set of `shared_ptr`s, and plain `unique_ptr`s read from pool and pipe threads.
- Host-to-window events go through `App::notify_ui(event, data)` (improve-client-internals D3). The window dispatches them in `Shell::emit` (`client/src/shell/shell.cpp`).
- The window calls methods through `HostLink::call(const std::string&, …)` (`client/src/shell/host_link.h`).
- Push types are listed in `client/src/channel/control_channel.cpp` and again in `app.cpp`.

## Goals / Non-Goals

Goals:
- A wrong method or event name fails to compile.
- One place lists which capabilities exist, in what order they start, and what each needs.
- Services read from other threads have one access rule, safe for lifetime.
- Cross-capability reactions are subscriptions, not lambdas spread through `App`.

Non-goals:
- Changing behaviour.
- Changing the services' own public interfaces.
- Making capabilities independent of the agent's creation.
- Changing the shell's page structure (M5).

## Decisions

**D1. A portable contract library, `wb_contract` (`client/src/contract/`).**
- **Headers.** `methods.h`, `events.h` and `push_types.h`.
- **Strong types.** Each name is a `constexpr` value of a strong type (`contract::Method`, `contract::WindowEvent`, `contract::PushType`) that holds a `std::string_view`. Only the contract headers create values, through a private constructor and a friend factory.
- **One list per header.** An X-macro list in each header produces the constants and an `all()` array that tests can iterate.
- **Users.**
  - `RpcRegistry::add` takes a `contract::Method`. The `dev.*` test hooks of development builds are in the contract too, so no string-taking overload is left. `find` also accepts a string, for names that arrive over the local API.
  - `HostLink::call` takes a `contract::Method`.
  - `AppWindow::emit` and `ModuleContext::notify` take a `contract::WindowEvent`; `notify` publishes `events::WindowNotice`, which the window module forwards.
  - The control channel and its subscribers use `contract::PushType`.
- **The window's dispatch.** `Shell::emit` becomes a table from `WindowEvent` to handler. It is a small portable class, `shell::WindowEvents` (`client/src/shell/window_events.h`): the shell and its views subscribe to the events they show, and a subscription ends with its view. It runs on the window's thread only, so it needs no lock, unlike the `EventBus` of D2.
- **Contract test.** A development-build method `dev.methods` lists the registered method names. An end-to-end test (`client/tests/e2e/app_e2e_test.cpp`, run locally like the other e2e tests) checks that the running client registers every method in the contract, and none outside it. The test uses a configuration that reaches no service, so it needs no organization stack.
- **Unit tests.** Portable tests check that names are unique and sorted, that methods follow `area.verb[.detail]`, that window events are lower-case words joined by dots (one word, such as `status`, is allowed), and that push types are kebab-case. A Windows Shell test (`ShellWindow.HandlesEveryHostEvent`) checks that the window handles every event of the contract.

Alternatives considered:
- Plain string constants. Rejected: they are not enforced, so a literal still compiles.
- Generated typed wrappers per method, with typed parameters. Rejected for now: about 270 methods with JSON parameters would double the size of this change. The strong-name step comes first, and typed parameters can follow per area.
- An IDL with a code generator. Rejected: a new tool in the build for a gain the X-macro already gives.

**D2. A typed in-process event bus (`client/src/app/event_bus.h`, portable).**
- **API.** `EventBus::subscribe<E>(std::function<void(const E&)>)` returns a move-only `Subscription`, which unsubscribes when it is destroyed. `publish(const E&)` calls the current subscribers of `E` synchronously, on the publisher's thread.
- **Dispatch.** It copies the handler list under a lock and calls the handlers outside it, so a handler may subscribe or publish. Subscriptions are recorded in registration order.
- **Rules.**
  - A handler may do short local store work on the publisher's thread. Network calls, model calls and long waits go to the pool. A handler of an event that is published on the pool may work there.
  - A handler that throws is logged and skipped. The other handlers still run.
  - Once a `Subscription` is reset or destroyed, its handler is never called again. The reset waits for calls of that handler that are running on other threads, so a module's `stop()` may free what the handler uses right after it unsubscribes. No lock is held while a handler runs. A handler may reset its own subscription, but must not wait for a thread that is resetting it. (Found by the improve-client-internals re-review: copying the list alone would let a handler run after its module was released.)
- **Events** are plain structs in `client/src/app/events.h` (`wb::events`). Each one's comment names the thread it is published on. Examples:
  - `MailEventSeen`, `MailSent{conversation, sent_at}`, `MailChanged` and `MailAvailability`;
  - `TeamsEventSeen`, `ChatMessageReceived{payload}`, `RunEventEmitted{event}` and `ThreadFinished{thread_id}`;
  - `ConnectionChanged{up}`, `PolicyChanged{policy}` and `SkillsChanged{name}`;
  - `WindowNotice{contract::WindowEvent, json}`.
- **The window bridge.** It is one subscriber, in the window module. It sends a `WindowNotice` to the window on the main thread, while the window is open. The Run event relay (`RunEventRelay`) belongs to the Inbox module, so that the Inbox is handed a Run event before the window. The Inbox records it on its own thread, and the change reaches the window as `inbox.changed`.

Alternatives considered:
- Asynchronous dispatch on a bus thread. Rejected: it adds a thread and reorders events relative to their cause. Today's behaviour is synchronous callbacks.
- A string-keyed bus with `json` payloads. Rejected: it loses the typing this change is for.
- Signals and slots from a library. Rejected: no new third-party dependency for about 150 lines of code.

**D3. Capability modules (`client/src/app/modules/`).**
- **Interface.** `class CapabilityModule` (`client/src/app/module.h`, portable) has a `name()`, the modules it `needs()`, and these steps:
  - `register_rpc()`, for every module before any starts: the methods that also answer while the capability is not running ("unavailable");
  - `start() -> Status`: create the services, publish them in their slots, subscribe, and register the methods that need them;
  - `ready()`, once every module has started: threads that produce events (the control channel, mail sync, Teams, knowledge, meetings) start here, so none of their events is missed because its subscriber starts later. Runs and the scheduler start in `start()`, in the old order; modules that start later (knowledge) do not see the Run events of the recovery at start-up, as before;
  - `tick(unsigned tick)`, on the main thread every second;
  - `begin_stop()`: end the work in flight (model requests, Runs, evaluation jobs);
  - `stop()`, before the pools drain: end the subscriptions, withdraw the slots, stop the module's threads. Evaluation jobs are cancelled in `begin_stop()` and joined in `release()`; the Inbox worker and a running speech set-up also end in `release()`;
  - `release()`, after the pools drain: destroy what queued work used;
  - `add_status(json&)`: the module's part of `app.status`, also while it is not running.
- **`ModuleContext`** (`client/src/app/module_context.h`) is given to each module's constructor. It holds:
  - the RPC registry, the event bus, the two thread pools and the `HostServices` slots;
  - the forget registry, the background gate, the storage quota, the data root and the machine configuration;
  - the few helpers that several modules share: a window notice, a toast, the policy in force, a new Thread with its origin.
- **`HostModule`**, the base class of the client's modules, keeps the subscriptions and published slots. Its `stop()` ends the subscriptions first, then the slots published until then, then calls the module's own `on_stop()`. Its `release()` withdraws the other slots and calls `on_release()`.
- **Lifecycle.**
  - `ModuleHost` runs the list, which `add_modules` (`client/src/app/modules/modules.cpp`) builds in start order.
  - A module whose start fails, or that needs a module that is not running, logs the reason, stays stopped, and is listed in `app.status` under `modules_not_running` with that reason. Before this change such features were silently missing; the behaviour is otherwise unchanged.
  - Shutdown calls `begin_stop()` in list order and `stop()` in reverse order, stops the local API and drains the pools. It then calls `release()` in reverse order, and last runs the closures still queued for the main thread, which find empty slots. The quit-trace step names (fix-client-quit D3) become the module names.
- **Module boundaries** follow the old `start_*` functions. A module owns its service objects, its RPC registration, its ticks and its subscriptions. The `*_rpc.cpp` files stay beside the modules, because their unit tests use them without the host.
- **References.** A module holds a strong reference, from `start()` to `release()`, to its own services and to those of the modules it needs. Any other module's service is read through its slot, with a null check. Queued work of a service published until `stop()` reads that slot again when it runs, so it is skipped after `stop()`.
- **Agent and Runs** are two modules. `agent` creates the agent service, so that the tools can be registered; `runs` starts it once every tool is there.
- **New Threads.** `new_thread` logs an origin that the store does not take and leaves it out, as the old code did. It is an error only for `system` Threads, which are found again by their origin.
- **The Policy bundle** is loaded from the cache while the policy module starts, not on the pool. Every later module therefore starts with the policy in force. That `PolicyChanged` is published before they subscribe, so a module that acts on the policy also applies it once itself, in `start()` or `ready()`. Sign-in starts after the bundle is loaded, so `identity.offline_sign_in` applies first.
- **Older changes** in flight name `App::tick`, `start_agent` and `app.cpp` for wiring that now lives in `client/src/app/modules/`. The behaviour they describe is unchanged.

Alternatives considered:
- A dependency-injection container. Rejected: implicit wiring is harder to read than an ordered list.
- One file per capability without a common interface. Rejected: it keeps the hand-kept start and stop order.
- Dependency resolution by declared needs, with a topological sort. Rejected for now: the order is already known, and a fixed list is simpler to review. Each module declares the modules it needs, and a unit test checks that the list order satisfies them. A module may use an optional service without declaring it (evaluation uses the model if there is one).

**D4. Service slots (`client/src/app/service_slot.h`).**
- **`ServiceSlot<T>`** holds a `std::shared_ptr<T>` behind `std::atomic<std::shared_ptr<T>>`, which GCC supports from version 12. `get()` returns a `shared_ptr`, so a caller on any thread keeps the service alive for the length of its call. `set` and `clear` publish and withdraw it. `getter()` serves the `*_rpc` registration helpers, which take a plain pointer: the pointer stays valid because services are destroyed only after the threads that run host methods have ended.
- **`HostServices`** (`client/src/app/services.h`) is one struct of named slots for every service read across modules or threads: store, policy, enforcer, agent, inbox, mail, Teams, triage, knowledge, meetings, dictation, messaging, the Agenda, the report, MCP, connectors, browser, computer, local apps, telemetry and workers. Modules fill the slots when they start, and withdraw them in one of two steps, as the old shutdown did:
  - Most services stay published until `release()`. Work queued before the user quits still runs while the pools drain, and without the policy, the signed-in user, the agent or the store it would run on defaults. (The review of the first draft found cases: a queued mail refresh without the policy could empty the local mail copy, and a claimed Remote task could be lost.)
  - Knowledge, messaging, the Agenda, the Daily report, triage and the window are withdrawn in `stop()`: their queued work is skipped once Skowork quits. Teams is not among them: triage reads a missing Teams message as deleted and would withdraw its suggestion.
  - A subscription also ends in `stop()`, unless the module asks to keep it until `release()`: the storage and identity modules still apply a policy that is accepted while the pools drain.
  - A service with its own threads must not take itself from its slot on them: that copy could be the last one, and the service would join its own thread.
- **Replaces** the `*_live` atomics, the `mcp_mx` getters and the plain `unique_ptr` reads.
- **The local API pipe** starts after the last module has started.

Alternatives considered:
- A mutex per slot. Rejected: the atomic `shared_ptr` does the same with less code. A load holds its internal lock only while it copies the pointer, never while the service is used.
- Raw pointers with a stop-order guarantee. Rejected: that is today's model, and it is what failed.

**D5. Migration order.** The steps were built one after another and are committed together, because the modules replace the code that the first two steps had adapted:
1. The contract library, used by host registration, the window, the push types and the window's event dispatch.
2. The event bus and service slots, with their tests.
3. The module interface, the modules and the run loop over them, in one step.

The modules were first planned as one commit each. While implementing, this turned out not to be practical: almost every callback in the old `App` reads several other services, so a half-moved `App` would have needed both access rules side by side, with temporary bridges in each commit. The result is instead reviewed statement by statement against the old `app.cpp`.

## Risks / Trade-offs

- [A large mechanical diff in `app.cpp` hides a changed order or a lost callback] -> Each module keeps the old statement order. The result is compared with the old `app.cpp` statement by statement, and checked with the full unit suite plus the local app e2e tests. A start-order unit test with fake modules locks in the lifecycle.
- [Synchronous bus handlers that block hold up the publisher] -> The bus rule keeps network calls, model calls and long waits off the publisher's thread, and the review checks each subscription. The handlers that ran in place before still do short store work there: the storage and meeting-capture policy changes, the Agenda's mail intake and Trigger matching.
- [`std::atomic<std::shared_ptr>` is slower than a raw pointer] -> It is read once per RPC call or event, which is negligible next to the JSON and database work around it (no measurable effect on the baseline i5).
- [Tests register stub methods with string literals] -> Tests use the same contract constants. A test that needs a made-up method uses an existing name.
- [The local API starts slightly later, after start-up] -> No caller depends on answers during start-up. The e2e harness already waits for `app.status`. A second instance that hands over its arguments waits up to 15 seconds for the first one to answer, instead of 5.

## Acceptance

Results of 24.12.2026, on the developer's laptop:

- 1.1–3.3: done. The host's method, window event and push type names are typed constants, so a string literal does not compile. `app.cpp` went from about 4,000 lines to 325, with the capabilities in `client/src/app/modules/`. Two reviews compared the modules with the old `app.cpp` statement by statement; every confirmed finding is fixed.
- 4.1, unit suites (`ctest -E e2e -LE desktop`): 1,781 tests run, 2 failed. 66 of them skipped themselves, among them the tests that drive a real Chrome.
  - `McpManager.CachedToolListRegistersWithoutStartingTheServer` failed now and then because of a fault older than this change: a local MCP server's run folder was cleared in one attempt, which fails with "access denied" while a scanner or the program that has just ended still holds a file. The server then showed as unavailable. The folder is now removed with `remove_folder` (`client/src/platform/move_file.h`), which tries again for up to about 2 seconds. After the fix this test passed 20 times out of 20, and all `McpManager` and `FileMove` tests passed. The whole suite was not run again after it.
  - `LiveFeedLoad.TwoThousandDeltasMeetTheD6LimitsAfterTheChange` measured a p95 of 18.2 ms against its limit of 16 ms while other tests ran beside it. Alone it passed 6 times out of 6, so the limit stays.
- 4.1, app e2e: the five cases that need neither the organization stack nor the desktop passed: `TheClientServesExactlyTheContract`, `SecondLaunchHandsOverAndExits`, `NoListeningSocketsAndNoProcessForTheWindow`, `QuitWithOpenWindowAndNoPendingDrafts` and `GeneratedSurfacePreferenceSurvivesClientRestart`. The cases that need the stack, and those that drive the desktop, were not run.
- 4.2: open, with the user.
