## 1. Validation Spikes

- [ ] 1.1 Find which Tools the "Skoda IdP DevOps Team" preparation Run of 30 November 2026 used to build its pack and open the browser, and why "only read-risk Tools" allowed them. Verified by the Run's events; the finding is recorded in design.md D3.
- [ ] 1.2 Check which reading Tools a preparation Run has for D1 (earlier occurrences of a series, their Threads and meeting summaries, mail and Chats by subject). Verified by listing the Run's catalog; gaps are recorded in design.md D1 before task 2.1.

## 2. Understanding and patterns

- [ ] 2.1 Rewrite the preparation instructions: the understanding step, "What this is" and "How I will help", the patterns per kind, asking when unclear (design D1, D2, D4). Verified by an instructions golden test and by tests that a calendar item uses meeting_prep and a mail action_prep.
- [ ] 2.2 Pass the series context to the Run: series id, number of earlier occurrences, the user's role (design D1). Verified by tests on the Run's input for a series occurrence, a one-off meeting and a mail in Cc.

## 3. Proportion

- [ ] 3.1 Remove App, page, browser and file Tools from the catalog of an automatic preparation Run until the user answers (design D3). Verified by a test that the catalog lacks them and that they return after the answer.

## 4. Series preferences

- [ ] 4.1 Keep the pattern and answer per series and pass them to the next occurrence's preparation (design D5). Verified by a test with two occurrences.
- [ ] 4.2 After Mark as no action needed on an occurrence, ask once whether to stop the series; stopped series are triaged but not prepared; Settings > Triage lists and resumes them, in en, de and cs (design D5). Verified by service and shell tests.

## 5. Inbox

- [ ] 5.1 Archive and mark read set-aside suggestion Threads the user never wrote in or started, and return them unread when re-evaluated; once for existing Threads (design D6). Verified by tests for an untouched, a written-in and a returning Thread.

## 6. Verification

- [ ] 6.1 Run the whole client suite and `openspec validate improve-item-preparation --strict`.
- [ ] 6.2 Review on screen ten real items prepared with the change, as listed in design.md D7, with the user marking whether each direction was right; record the outcome and tokens per item in design.md D7.
