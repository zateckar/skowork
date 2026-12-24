## 1. Contract (D1)

- [x] 1.1 Add `client/src/contract/` (`wb_contract`, portable): the method, window event and push type lists, with unit tests for uniqueness and the naming pattern. Verify: the new portable tests pass.
- [x] 1.2 Make `RpcRegistry::add` take `contract::Method` (the `dev.*` hooks are in the contract too), and switch every registration and every test stub to the constants. Verify: the client and all tests build, and the unit suite passes.
- [x] 1.3 Make `HostLink::call` take `contract::Method`, and switch every window call. Verify: `ui_tests` and the Shell* tests pass.
- [x] 1.4 Use `contract::WindowEvent` in `ModuleContext::notify`, `AppWindow::emit` and the window's dispatch table, and `contract::PushType` in the control channel and its subscribers. Verify: the unit suite passes, and no string event or push name is left (checked with grep).
- [x] 1.5 Add `dev.methods`, plus an app e2e test that the running client registers exactly the contract's methods. Verify: the e2e test passes locally.

## 2. Event bus and service slots (D2, D4)

- [x] 2.1 Add `EventBus` with `Subscription`, and `ServiceSlot`, with unit tests: ordered delivery; unsubscribe on destruction; subscribe and publish from a handler; a throwing handler skipped; a held slot value outliving `clear`. Verify: the tests pass.
- [x] 2.2 Define the events in `events.h`, and move the cross-capability fan-out in `app.cpp` (mail events, Chat messages, Run events, finished Threads, policy and skill changes, window notices) onto the bus. Verify: the unit suite passes.

## 3. Capability modules (D3)

- [x] 3.1 Add `CapabilityModule`, `ModuleHost`, `ModuleContext` and `HostServices`; add a lifecycle unit test with fake modules (start order, needs, reverse stop, release after the drain, a failed start reported with its reason). Verify: the test passes.
- [x] 3.2 Move each `start_*` into its module (D5), and compare the modules with the old `app.cpp` statement by statement. Verify: the client builds, the unit suite passes, a unit test finds every module after the ones it needs, and the review finds no lost callback.
- [x] 3.3 Remove the leftover `App` members, the `*_live` atomics and the old `start_*` functions; start the local API after the last module. Verify: `app.cpp` holds only the process itself (single instance, tray, window procedure, run loop, start and shutdown sequence) and no capability wiring; the module list is in `modules/modules.cpp`; the unit suite passes.

## 4. Build, test and validate

- [x] 4.1 Build and run every unit suite except `e2e_tests`, and run the app e2e cases that need neither the organization stack nor the desktop. Verify: all pass, or a failure is explained and passes when repeated; record the results in design.md Acceptance.
- [ ] 4.2 Acceptance with the user's app: start, open the window, run a Thread, receive mail, quit from the tray during a Run. Verify: the behaviour is unchanged, and the quit trace names the modules.
- [x] 4.3 Run `openspec validate restructure-client-composition --strict` and `openspec validate --all --strict`. Verify: both pass.
- [ ] 4.4 Archive after every task is checked: `openspec archive restructure-client-composition --yes`. Verify: the archive succeeds.
