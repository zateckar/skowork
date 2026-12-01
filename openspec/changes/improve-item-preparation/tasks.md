## 1. Validation Spikes

- [x] 1.1 Find which Tools the "Skoda IdP DevOps Team" preparation Run of 30 November 2026 used to build its pack and open the browser, and why "only read-risk Tools" allowed them. Verified by the Run's events; the finding is recorded in design.md D3.
  Status: done 2026-12-01 from the code (the release build exposes no Run events): apps.create and apps.open, write_local, allowed by policy.unattended.allowed_risk; see D3.
- [x] 1.2 Check which reading Tools a preparation Run has for D1 (earlier occurrences of a series, their Threads and meeting summaries, mail and Chats by subject). Verified by listing the Run's catalog; gaps are recorded in design.md D1 before task 2.1.
  Status: done 2026-12-01; no Tool reads earlier Threads or meeting summaries, so the client passes the series context (D1).

## 2. Understanding and patterns

- [x] 2.1 Rewrite the preparation instructions: the understanding step, "What this is" and "How I will help", the patterns per kind, asking when unclear (design D1, D2, D4). Verified by an instructions golden test and by tests that a calendar item uses meeting_prep and a mail action_prep.
  Status: done 2026-12-01; EventTriage.PreparationUnderstandsFirstAndFitsTheKind failed first. The "What this is" sentences are the prose before the template block (design D1), so the templates are unchanged.
- [x] 2.2 Pass the series context to the Run: series id, number of earlier occurrences, the user's role (design D1). Verified by tests on the Run's input for a series occurrence, a one-off meeting and a mail in Cc.
  Status: done 2026-12-01; EventTriage.PreparationGetsTheSeriesContextAndTheUsersRole failed first.

## 3. Proportion

- [x] 3.1 Remove App, page, browser and file Tools from the catalog of an automatic preparation Run until the user answers (design D3). Verified by a test that the catalog lacks them and that they return after the answer.
  Status: done 2026-12-01; RuntimePreparation.OnlyReadingToolsUntilTheUserAnswers, seen failing with the check disabled.

## 4. Series preferences

- [x] 4.1 Keep the pattern and answer per series and pass them to the next occurrence's preparation (design D5). Verified by a test with two occurrences.
  Status: done 2026-12-01; EventTriage.SeriesPreferencesCarryOverAndASeriesCanBeStopped failed first (did not compile).
- [x] 4.2 A Stop preparing this series button on the card of a series occurrence; stopped series are triaged but not prepared; Settings > Triage lists and resumes them, in en, de and cs (design D5). Verified by service and shell tests.
  Status: done 2026-12-01; service test above and ShellTriage.StopAndResumePreparingASeries (written after the UI code). A screen preview showed the card row overflowing, already with Open in Outlook; the row now wraps and the series control has its own line. An event without organizer read "Event from :"; it now reads "Event: ...".

## 5. Inbox

- [x] 5.1 Archive and mark read set-aside suggestion Threads the user never wrote in or started, and return them unread when re-evaluated; once for existing Threads (design D6). Verified by tests for an untouched, a written-in and a returning Thread.
  Status: done 2026-12-01; EventTriage.SetAsideThreadsTheUserNeverTouchedLeaveTheInbox and EventTriage.ExistingSetAsideThreadsLeaveTheInboxOnce failed first.

## 6. Verification

- [x] 6.1 Run the whole client suite and `openspec validate improve-item-preparation --strict`.
  Status: done 2026-12-01; win_tests 1155 passed (Pipe.* excluded, see improve-triage-judgement 5.1), all other executables pass.
- [x] 6.2 Review on screen ten real items prepared with the change, as listed in design.md D7, with the user marking whether each direction was right; record the outcome and tokens per item in design.md D7.
  Status: done 2026-12-01 by Claude at the user's request (eleven items, two rounds, design.md D7); tokens per item not measured. Fixes from the review: OutlookGraph.PreviewNeverEndsInHalfACharacter and RuntimeRecovery.AFailedReadIsAFailureNotAnUnknownOutcome (both seen failing), and two instruction changes tested in EventTriage.PreparationUnderstandsFirstAndFitsTheKind. EventTriage.ReviewPreparationRunsLikeAnAutomaticOne covers the developer command (written with its code).

## 7. Fixes after review

- [x] 7.1 Automatic preparations of 0.2.0 (unattended, no preparation marker) are not the user's Runs; the set-aside once-pass runs again (D6).
  Status: done 1.12.2026; RunOrigin.StartedByUserExcludesUnattendedAndPreparationRuns, EventTriage.SetAsideThreadsLeaveTheInboxOnceMoreAfterThePreparationMarkerFix, ExistingSetAsideThreadsLeaveTheInboxOnce; triage_tests 16 pass. On the user's data, a build with the fix moved the set-aside EwITA occurrences out of the Inbox: today's Inbox went from 45 to 21 Threads, unread from 179 to 47, and no Run was left running.
