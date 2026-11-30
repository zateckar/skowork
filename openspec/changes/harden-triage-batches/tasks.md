## 1. Classifier

- [x] 1.1 Send events with keys 1 to n and no id or revision; accept results with `key`; require exactly one result per key sent; fill id and revision from the event (design D1). Tests: matched by key in any order, unknown key, missing key, duplicate key, the request holds no source id.
- [x] 1.2 Ask for a reason of at most 20 words (design D2). Update the instructions golden fixture; the triage instruction identifier changes.
- [x] 1.3 Report an unavailable call as `Triage is unavailable (<code>[, HTTP <status>]).` without provider text (design D3). Test: a timeout names its kind and no provider message.

- [x] 1.4 Accept the results array without its wrapper (design D4). Test: TriageClassifier.AcceptsTheResultsArrayWithoutItsWrapper; whole client suite 1148 passed.

## 2. Callers

- [x] 2.1 Update the model fakes in the triage, mail, evaluation and runtime tests to answer by key. Verify the whole client suite passes.
  Status: done 2026-11-30; all test executables pass (win_tests 1137 passed, 65 skipped; speech_tests and computer_win_tests failed once under load and passed alone).

## 3. Verification

- [x] 3.1 Run `openspec validate harden-triage-batches --strict`.
- [x] 3.2 Replay triage over the evaluation baseline folder with a client built from this change and compare the failure rate with design D7 of add-evaluation-export (57 %).
  Status: done 2026-11-30, run `run_8162083198bd`, instructions `90a418a37cb4`: failures 6.2 % (one batch of 20 whose answer had no results array), 751 s instead of 1,993 s, 1,275 tokens per item. On the 140 items both runs classified, verdict quality is unchanged within noise (action required precision 47 % -> 43 %, recall 72 % -> 76 %) and uncertain outcomes rose from 35 % to 46 %, which is input for the verdict-quality follow-up.
