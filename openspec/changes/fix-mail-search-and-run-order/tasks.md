# Tasks

## 1. Mail search

- [x] 1.1 Measure the index search against the body scan on a real mailbox. Verify: same message ids, times recorded in design.md Diagnosis.
- [x] 1.2 Send the date range and attachment condition with the words on the Local Outlook backend (D1). Verify: a unit test in `client/tests/mail/outlook_test.cpp` fails before and passes after; the Graph request is unchanged.
- [x] 1.3 Build the Outlook conditions with the index, the narrowed fallback and the later sort (D1). Verify: unit tests of the condition text, with and without an index.
- [x] 1.4 List conversations in batches (D1, Conversations). Verify: time and message ids compared on a real mailbox before and after, recorded in design.md.

## 2. Run order

- [x] 2.1 Order waiting Runs and exempt continued Runs from the Unattended limit (D2). Verify: unit tests for both new scenarios in `client/tests/runtime/runtime_test.cpp` fail before and pass after.

## 3. Queued display

- [x] 3.1 The `queued` flag, the Action and Running views and the list indicator (D3). Verify: inbox store and shell tests.
- [x] 3.2 The feed's queued line in en, cs and de (D3). Verify: feed unit test and an inspected offscreen picture.

## 4. Acceptance

- [x] 4.1 Run all client test suites. Verify: results recorded here.
  Status: 2026-12-25; every suite passes except ShellDictation.DictateInsertsAtTheCaretEscapeDiscardsAndAvailability in win_tests (1,269 passed, 65 skipped), which fails now and then. The build from before this change fails it too (2 of 12 repeats; this build 3 of 12).
- [x] 4.2 Install the release build and measure on the real mailbox. Verify: search time and a waiting Run recorded in design.md.
- [x] 4.3 Run `openspec validate --all --strict`. Verify: it passes.
  Status: this change and add-scheduled-and-remote-tasks pass. The run as a whole reports add-app-specifications, which main already fails for requirement length.
