# Proposal

## Why

The architecture review in improve-client-internals proposed three major changes to the client's composition root. On 2026-12-03 the user approved M3 together with M1 and M2:

- **The host–window contract is untyped strings (M3).** The host registers 270 RPC methods. The window calls about 230 of them by string literal. The 15 window event names are emitted as literals and dispatched by an if-chain in the window. The control-channel push types are typed out twice. A typo shows up only at run time, as `method_not_found` or a silently ignored event, and dead names have already crept in.
- **The composition root is one object (M1).** `App` in `client/src/app/app.cpp` is about 4,000 lines with about 100 members. It holds every service, its wiring, its RPC handlers and its ordering:
  - The start order and the shutdown order are kept in step by hand.
  - Services that other threads read are reached in two inconsistent ways: `std::atomic<T*>` "live" pointers and plain `unique_ptr`s. The local API starts before those pointers are set, which is a data race.
  - Adding a capability means editing the same giant file in five places.
- **Cross-service communication is ad-hoc (M2).** Capabilities react to each other through lambdas written into `App`. Mail events reach the Agenda, triage and knowledge through hand-written fan-out. "Something changed" signals reach the window through per-service callbacks. There is no single place that says who listens to what.

## What Changes

- **A shared contract library.** It names every host method, every window event and every control-channel push type once, as typed constants. Host registration, the window's calls, the window's event dispatch and the control channel all use these constants. The window can no longer call a method that the contract does not name, and a test checks that every window method in the contract is registered by the running client.
- **Capability modules.** Each capability becomes a module with one lifecycle (register methods, start, ready, tick, begin stop, stop, release). Examples: storage, identity and channel, policy, agent, tools, MCP, browser, computer, local apps, skills, the scheduler (with Remote tasks), mail, Teams, triage, knowledge, meetings, messaging, the Agenda, the Daily report, telemetry and the Inbox.
  - `App` keeps the modules in dependency order. It starts them in that order, and stops and releases them in reverse.
  - Services that other threads use are published in typed service slots that keep each service alive while a caller holds it.
  - The local API starts after every module has started.
- **A typed in-process event bus.** Capabilities publish typed events (for example, a mail change, a Run event, a finished Thread or a policy change) and subscribe to the ones they need, with RAII unsubscription. The window bridge is one subscriber that forwards window events.

Behaviour stays the same. Every RPC method, event, start condition and shutdown step keeps its meaning.

These are the only differences:
- The local API, the control channel, mail sync, Teams, knowledge and meetings start after every module has started.
- The cached Policy bundle is loaded during start-up, not in the background.
- A second launch waits up to 15 seconds, instead of 5, for the first one to answer.
- `app.status` gains `modules_not_running`.

Out of scope:
- Decoupling capabilities from the agent's creation. Mail sync, for example, still starts only when the agent does. This changes behaviour and would be its own change.
- Changes to the domain services' own interfaces (proposal M6), the agent core (M4) and the native UI's page structure (M5).
- Any change to the method names, parameters or results themselves, apart from the new `app.status` field.

## Capabilities

### New Capabilities
- None.

### Modified Capabilities
- None. This change is internal. It declares `skip_specs`, and design.md records the decisions.

## Impact

- **Roadmap:** 66 [Hardening].
- **Depends on:** improve-client-internals. That change adds `notify_ui`, `ServiceMethods`, `rpc_reply`, `kUiAndDevPipe` and the shutdown order that this change builds on.
- **Code:**
  - New: `client/src/contract/`, `client/src/app/modules/`, `client/src/app/event_bus.h` and `client/src/app/service_slot.h`.
  - Reworked: `client/src/app/app.cpp`, `client/src/host/rpc.*`, `client/src/shell/` (calls and event dispatch), `client/src/channel/control_channel.cpp`, and the tests that register stub methods.
- **Data:** none.
- **Client:** no visible change.
