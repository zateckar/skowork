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
  - `RpcRegistry::add` takes a `contract::Method`. A `dev_method(std::string)` escape hatch stays only for the `dev.*` test hooks of development builds.
  - `HostLink::call` takes a `contract::Method`.
  - `AppWindow::emit` and `App::notify_ui` take a `contract::WindowEvent`.
  - The control channel and its subscribers use `contract::PushType`.
- **The window's dispatch.** `Shell::emit` becomes a table from `WindowEvent` to handler. Views register for the events they care about, through a subscription that ends with the view.
- **Contract test.** A development-build method `dev.methods` lists the registered method names. An end-to-end test (`client/tests/e2e/app_e2e_test.cpp`, run locally like the other e2e tests) checks that every window method in the contract is registered by the running client.
- **Unit tests.** Portable tests check that names are unique, that they follow the `area.verb[.detail]` pattern, and that the events the window handles are a subset of the contract.

Alternatives considered:
- Plain string constants. Rejected: they are not enforced, so a literal still compiles.
- Generated typed wrappers per method, with typed parameters. Rejected for now: about 190 methods with JSON parameters would double the size of this change. The strong-name step comes first, and typed parameters can follow per area.
- An IDL with a code generator. Rejected: a new tool in the build for a gain the X-macro already gives.

**D2. A typed in-process event bus (`client/src/app/event_bus.h`, portable).**
- **API.** `EventBus::subscribe<E>(std::function<void(const E&)>)` returns a move-only `Subscription`, which unsubscribes when it is destroyed. `publish(const E&)` calls the current subscribers of `E` synchronously, on the publisher's thread.
- **Dispatch.** It copies the handler list under a lock and calls the handlers outside it, so a handler may subscribe or publish. Subscriptions are recorded in registration order.
- **Rules.**
  - Handlers must not block. Work goes to the pool, as today's lambdas already do.
  - A handler that throws is logged and skipped. The other handlers still run.
  - Once a `Subscription` is reset or destroyed, its handler is never called again. The reset waits for calls of that handler that are running on other threads, so a module's `stop()` may free what the handler uses right after it unsubscribes. No lock is held while a handler runs. A handler may reset its own subscription, but must not wait for a thread that is resetting it. (Found by the improve-client-internals re-review: copying the list alone would let a handler run after its module was released.)
- **Events** are plain structs in `client/src/app/events.h`, for example:
  - `MailChanged`, `MailEventSeen{mail::MailEvent}` and `MailSent{conversation, at}`;
  - `TeamsEventSeen`, `ChatMessage{payload}`, `RunEventEmitted{json}` and `ThreadFinished{thread_id}`;
  - `PolicyChanged`, `SkillsChanged` and `TriggersChanged`;
  - `WindowNotice{contract::WindowEvent, json}`.
- **The window bridge.** It is one subscriber, which turns `WindowNotice` into `notify_ui`. The Run event relay (`RunEventRelay`) stays where it is and subscribes to `RunEventEmitted`.

Alternatives considered:
- Asynchronous dispatch on a bus thread. Rejected: it adds a thread and reorders events relative to their cause. Today's behaviour is synchronous callbacks.
- A string-keyed bus with `json` payloads. Rejected: it loses the typing this change is for.
- Signals and slots from a library. Rejected: no new third-party dependency for about 150 lines of code.

**D3. Capability modules (`client/src/app/modules/`).**
- **Interface.** `class CapabilityModule` has:
  - `name()`;
  - `start(ModuleContext&) -> Status`;
  - `register_rpc(RpcRegistry&)`;
  - `tick(unsigned tick)`, called on the main thread every second;
  - `stop()`, called before the pools drain: stop threads and stop accepting new work;
  - `release()`, called after the pools drain: destroy what queued work used.
- **`ModuleContext`** gives:
  - the RPC registry, the event bus and the two thread pools;
  - the `Services` slots, the machine configuration, the data root and the clock;
  - `MainThread` posting.
- **Lifecycle.**
  - `App` builds the module list in today's start order and starts each module in turn.
  - A module whose start fails, or whose required slot is empty, logs the reason, stays stopped, and is listed in `app.status` as unavailable with that reason. Today such features are silently missing; the behaviour is otherwise unchanged.
  - Shutdown calls `stop()` in reverse order, drains the pools, then calls `release()` in reverse order. The quit-trace step names (fix-client-quit D3) become the module names.
- **Module boundaries** follow today's `start_*` functions, so each move is mechanical. A module owns its service objects, its RPC registration (the `*_rpc.cpp` files move under it), its ticks and its subscriptions.

Alternatives considered:
- A dependency-injection container. Rejected: implicit wiring is harder to read than an ordered list.
- One file per capability without a common interface. Rejected: it keeps the hand-kept start and stop order.
- Dependency resolution by declared needs, with a topological sort. Rejected for now: the order is already known, and a fixed list is simpler to review. Each module declares the slots it needs, and a unit test checks that the list order satisfies them.

**D4. Service slots (`client/src/app/service_slot.h`).**
- **`ServiceSlot<T>`** holds a `std::shared_ptr<T>` behind `std::atomic<std::shared_ptr<T>>`, which GCC supports from version 12. `get()` returns a `shared_ptr`, so a caller on any thread keeps the service alive for the length of its call. `set` and `clear` publish and withdraw it.
- **`Services`** is one struct of named slots for every service read across modules or threads: store, policy, enforcer, agent, inbox, mail, Teams, triage, knowledge, meetings, dictation, messaging, the Agenda, the report, MCP, connectors, browser, computer, local apps, telemetry and workers. Modules fill the slots when they start, and clear them in `stop()`.
- **Replaces** the `*_live` atomics, the `mcp_mx` getters and the plain `unique_ptr` reads.
- **The local API pipe** starts after the last module has started.

Alternatives considered:
- A mutex per slot. Rejected: the atomic `shared_ptr` is enough, and lock-free for readers.
- Raw pointers with a stop-order guarantee. Rejected: that is today's model, and it is what failed.

**D5. Migration order.** Each step builds, passes the unit suite, and is committed on its own:
1. The contract library, used by host registration and the window.
2. Push types and the window event dispatch.
3. The event bus and service slots, with their tests.
4. The module interface, and `App`'s run loop over modules.
5. Modules one at a time, in start order.
6. Removing the leftover `App` members and the old `start_*` functions.

## Risks / Trade-offs

- [A large mechanical diff in `app.cpp` hides a changed order or a lost callback] -> Each module move is its own commit, keeps the old statement order inside the module, and is checked with the full unit suite plus the local app e2e test. A start-order unit test with fake modules locks in the lifecycle.
- [Synchronous bus handlers that block hold up the publisher] -> The bus rule says handlers never block. Every handler moved from `App` already posted its work to the pool, and the review checks each subscription.
- [`std::atomic<std::shared_ptr>` is slower than a raw pointer] -> It is read once per RPC call or event, which is negligible next to the JSON and database work around it (no measurable effect on the baseline i5).
- [Tests register stub methods with string literals] -> Tests use the same contract constants. The `dev_method` escape hatch stays only for development hooks.
- [The local API starts slightly later, after start-up] -> No caller depends on answers during start-up. The e2e harness already waits for `app.status`.

## Acceptance

(Filled in as the tasks complete.)
