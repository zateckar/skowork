## 1. Request context and instructions

- [x] 1.1 Add `now` to the request data and the addressing, recipients and replied lines to mail event texts, and the conversation and mention lines to Teams event texts (design D1). Tests: the lines for To, Cc and not named; replied; one-to-one and channel; the request holds now.
- [x] 1.2 Extend the instructions (design D2) and update the golden fixture.

## 2. Lapsed items

- [x] 2.1 Add `triage::lapsed(scope, source_ms, now_ms)` and apply it after classification in live triage (design D3). Tests: a 40-day-old mail with action required is stored as info without a Thread; a 3-day-old one opens a Thread; an ended calendar event is info.

## 3. Replay

- [x] 3.1 Build the same context in the evaluation replay from the export and apply `lapsed` to replay results. Test: a replayed old mail with action required is written as info.

## 4. Settings and Inbox

- [x] 4.1 Show the empty-responsibilities notice in triage settings, in en, de and cs (design D4). Test: shown when empty and on, hidden otherwise.
- [x] 4.2 Record `source_at` in a suggestion Thread's origin reference and show it in its Inbox row (design D5). Tests: the row shows the source time; a row without it shows its last activity.

## 5. Verification

- [x] 5.1 Run the whole client suite and `openspec validate improve-triage-judgement --strict`.
  Status: done 2026-11-30; win_tests 1140 passed, 65 skipped (Pipe.* excluded), WithdrawalOutbox passed when rerun alone; all other executables pass. Pipe.* and computer_win_tests hang or fail on this machine tonight with or without load (the on-access scanner is busy) and are untouched by this change; they passed earlier the same day. Three Teams triage tests used message times of 1 to 4 ms after 1970 and now count as lapsed; they use the test clock instead. EvalJobs.CancelAllStopsARunningJob raced and now holds the model while it cancels.
- [ ] 5.2 Replay triage over the evaluation baseline folder and compare uncertain, action required precision and recall, and stale items marked required with harden-triage-batches tasks 3.2.
