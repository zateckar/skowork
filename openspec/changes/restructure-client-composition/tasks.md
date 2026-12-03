## 1. Contract (D1)

- [ ] 1.1 Add `client/src/contract/` (`wb_contract`, portable): the method, window event and push type lists, with unit tests for uniqueness and the naming pattern. Verify: the new portable tests pass.
- [ ] 1.2 Make `RpcRegistry::add` take `contract::Method` (plus `dev_method` for the `dev.*` hooks), and switch every registration and every test stub to the constants. Verify: the client and all tests build, and the unit suite passes.
- [ ] 1.3 Make `HostLink::call` take `contract::Method`, and switch every window call. Verify: `ui_tests` and the Shell* tests pass.
- [ ] 1.4 Use `contract::WindowEvent` in `notify_ui`, `AppWindow::emit` and the window's dispatch table, and `contract::PushType` in the control channel and its subscribers. Verify: the unit suite passes, and no string event or push name is left (checked with grep).
- [ ] 1.5 Add `dev.methods`, plus an app e2e test that every window method in the contract is registered. Verify: the e2e test passes locally.

## 2. Event bus and service slots (D2, D4)

- [ ] 2.1 Add `EventBus` with `Subscription`, and `ServiceSlot`, with unit tests: ordered delivery; unsubscribe on destruction; subscribe and publish from a handler; a throwing handler skipped; a held slot value outliving `clear`. Verify: the tests pass.
- [ ] 2.2 Define the events in `events.h`, and move the cross-capability fan-out in `app.cpp` (mail events, Chat messages, Run events, finished Threads, policy, skill and trigger changes, window notices) onto the bus. Verify: the unit suite passes.

## 3. Capability modules (D3)

- [ ] 3.1 Add `CapabilityModule`, `ModuleContext` and `Services`, and make `App` start, tick, stop and release a module list; add a lifecycle unit test with fake modules (start order, reverse stop, release after the drain, a failed start reported as unavailable). Verify: the test passes.
- [ ] 3.2 Move each `start_*` into its module, in start order, one commit each, with its RPC file under the module. Verify: after each move, the client builds and the unit suite passes.
- [ ] 3.3 Remove the leftover `App` members, the `*_live` atomics and the old `start_*` functions; start the local API after the last module. Verify: `app.cpp` holds only the run loop, the window procedure and the module list, and the unit suite passes.

## 4. Build, test and validate

- [ ] 4.1 Build and run every unit suite except `e2e_tests`, and run the app e2e test locally. Verify: all pass; record the results in design.md Acceptance.
- [ ] 4.2 Acceptance with the user's app: start, open the window, run a Thread, receive mail, quit from the tray during a Run. Verify: the behaviour is unchanged, and the quit trace names the modules.
- [ ] 4.3 Run `openspec validate restructure-client-composition --strict` and `openspec validate --all --strict`. Verify: both pass.
- [ ] 4.4 Archive after every task is checked: `openspec archive restructure-client-composition --yes`. Verify: the archive succeeds.
