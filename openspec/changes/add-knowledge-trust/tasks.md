# Tasks

## 1. Spike

- [ ] 1.1 Rate a labelled set of claims (good facts, decisions, proposals, jokes, spam, impossible values; en, cs, de) with the new rubric against the organization model. Verify: at most 2 % of good facts are `implausible` and at least 80 % of the nonsense is; otherwise treat `implausible` from the model as `tentative` and record it in design D2. Open: needs the organization model's key, which this checkout does not have.

## 2. Origin, validity and standing

- [x] 2.1 Pure module for origin, internal address, claim defects, standing, passage standing and ranking factor (D1 to D3). Verify with table tests over every origin and validity, age, dispute and corroboration, and the property test of D3.
- [x] 2.2 Schema 16, guarded reads and writes, publication guards (D13). Verify: upgrade from 15 and older, and a degraded 15 database still reads relations and publications.
- [x] 2.3 Metadata: sent folder, junk, organizer, notes, Teams speakers, Threads per speaker, internal domains, mail Skowork wrote (D1, D13). Verify with one test per scenario of Knowledge Origin.
- [x] 2.4 Extraction and rating: validity, corrected rubric, one origin per request, first person per claim, implausible kept (D2, D4 to D6); fixtures and evaluation replay. Verify with tests, including a hostile passage next to the user's own mail.
- [x] 2.5 People: outside senders never take over a name (D6). Verify with a test for Borrowed name.
- [x] 2.6 Resumable correction of existing contexts (D13). Verify: a restart continues, and no model or embedding call is made.
- [x] 2.7 policy.knowledge.internal_domains in the control plane and client. Verify with policy tests.

## 3. Use by the agent

- [x] 3.1 Origin, author and standing in the knowledge Tools, ranking, disputes, low-importance list (D7). Verify with tool tests; provenance.trusted unchanged.
- [x] 3.2 Origin in mail and Teams results (D7). Verify online and offline.
- [x] 3.3 Evidence instruction and compaction clause (D8). Verify: same text in top-level and Child Runs, stable prompt prefix.
- [x] 3.4 knowledge.remember rules (D9). Verify with a Thread whose earlier Run read a mail.

## 4. Mail check

- [x] 4.1 Pure check: value extraction and normalisation for en, cs and de, findings (D10). Verify with unit tests and a fuzz target entry for the parser.
- [x] 4.2 Evidence collection from the Thread's Runs and their Child Runs, including cut results (D10). Verify with runtime tests.
- [x] 4.3 mail.send `basis` and `open_points`, `precheck` once per Run, preview per Run (D10). Verify that neither reaches Graph or Outlook.
- [x] 4.4 Hook and review for unattended sends (D11). Verify each condition, failure to approval, deny stays deny, attended always approval.

## 5. Tasks that use it

- [x] 5.1 Triage: sender origin, replies without a question, the setting, mail.send only for the own source (D12). Verify with triage and runtime tests.
- [x] 5.2 Agenda: source origins, draft rule, findings in agenda.draft (Evidence In Prepared Drafts). Verify with agenda tests.
- [x] 5.3 Daily report: origins and the list of mail sent without approval. Verify with report tests.

## 6. Interface

- [x] 6.1 Approval card section, Agenda form findings, Knowledge view standing, triage setting; en, cs and de strings. Verify with UI tests and by reviewing the rendered images.

## 7. Checks

- [x] 7.1 Red-team tests: forged internal sender, borrowed display name, line break in a name or subject, "officially decided" from outside, changed account number, extra Cc, instruction aimed at the review, mail loop.
- [ ] 7.2 Review of real output as the user would see it: 50 set-aside or weak facts and 20 prepared replies, with sending off. Needs the user's own data.
- [x] 7.3 Full client test suite, control-plane tests, `openspec validate --all --strict`. Known: the control-plane test "built-in policy tool IDs agree with the current registration sites" also fails without this change; the desktop-control tests need an idle desktop.
