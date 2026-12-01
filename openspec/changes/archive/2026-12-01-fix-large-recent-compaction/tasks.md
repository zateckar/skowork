## 1. Test

- [x] 1.1 Write a unit test in `client/tests/runtime/runtime_test.cpp`: four short Runs, then a Run whose final answer is larger than the compaction target. Verify: it fails before the change (usage above the trigger after the Run) and passes after it (usage below the trigger, the latest user message in view, the next Run sent with the summary).
- [x] 1.2 Write a unit test: manual compaction of a Thread with one stored answer larger than the input budget. Verify: it fails before the change (`nothing_to_compact`) and passes after it (usage below the trigger, the next Run succeeds).

## 2. Implementation

- [x] 2.1 Implement D1 and D3 in `client/src/runtime/context.cpp`: the boundary moves later while the kept messages do not fit, and can fall after the last message. Verify: `RuntimeCompaction.BoundaryKeepsToolCallsWithTheirResultsAndPendingCalls` still passes.
- [x] 2.2 Implement D2, D4 and D5 in `client/src/runtime/runtime.cpp` for Thread and child Run compaction. Verify: tests 1.1 and 1.2 pass, and `win_tests --gtest_filter=Runtime*:StablePromptPrefix*` passes.

## 3. Build, test and validate

- [x] 3.1 Build the debug tests. Verify: the runtime tests pass, and the results are recorded in design.md Acceptance.
- [x] 3.2 Run `openspec validate --all --strict`. Verify: it passes with no warnings.
- [x] 3.3 After every task above is checked, run `openspec archive fix-large-recent-compaction --yes`, then reread the merged specs under `openspec/specs/client/` for coherence.
