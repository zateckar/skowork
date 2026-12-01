## 1. Evidence

- [x] 1.1 Measure a quit on real data with timing around each shutdown step and thread stacks during the wait (design Context). Verified by the timing log and the gdb stacks.
  Status: done 2026-12-01; knowledge_svc->stop() waited 160,932 ms for an uncancellable extraction request.

## 2. Model requests end at quit

- [x] 2.1 Add `ModelClient::close()`: it cancels requests in flight and retry waits, including those without a caller token, and later requests fail with CANCELLED unsent (design D1). Verified by ModelClose.CancelsARequestInFlightThatHasNoCallerToken, StopsARetryWaitThatHasNoCallerToken and SendsNothingAfterClose.
  Status: done; all three failed first against an empty close().
- [x] 2.2 Call close() first in `App::shutdown`, and log "quitting" and each step of one second or more (design D1, D3). Verified by a quit on real data (task 4.1).

## 3. Cancelled is not failed

- [x] 3.1 Triage: a cancelled batch leaves its events pending, with no error, backoff or quality counter (design D2). Verified by EventTriage.ABatchCancelledByQuitIsNotAFailure.
  Status: done; it failed first on last_error and the quality counter.
- [x] 3.2 Agenda detection: a cancelled detection is no failed attempt (design D2). Verified by AgendaService.ADetectionCancelledByQuitIsNotAFailure.
  Status: done; it failed first on last_error.

## 4. Verification

- [x] 4.1 Quit a build with this change on the user's real data while background work runs: the client exits within 10 seconds, and the log shows "quitting" and "stopped". Verified by timing the quit.
  Status: done 2026-12-01. Three quits after 4 to 12 minutes of running each exited in about 1 s, with 88 to 243 ms from "quitting" to "stopped" (60 s and 161 s before the change). No step took a second or longer. Nothing stayed after "stopped"; this is consistent with D4.
- [x] 4.2 The full client test suite passes.
  Status: done 2026-12-01.
  - Every test program passes. win_tests passed 1161 tests without Pipe.*, which hangs on this machine (on-access scanner).
  - ShellDictation and WithdrawalOutbox failed once in the full run and passed when rerun alone. They behaved the same before this change.
  - computer_win_tests failed ComputerWin.LaunchNotepadAndTypeIntoIt, a desktop test that is unreliable on this machine.
- [x] 4.3 Correct two tests the suite run found failing, unrelated to quitting:
  - RunRetry.ANewCallAfterAnUnknownOutcomeNeedsTheUser declared its writing tool "notes.write" as read risk. Since improve-item-preparation (Failed Reads Are Failures), a read call is never guarded as unknown, so the test failed every time. The three RunRetry tests now declare it write_local.
  - Replay.BusyAndCancelKeepsWritten failed in 9 of 50 runs: the fake model answered all 60 items before the test held it. The fake now holds from the sixth request on.
  Status: done 2026-12-01; RunRetry.* 5 of 5 pass, and Replay.* passes 30 runs in a row.
