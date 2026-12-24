# Design

## Context

`SourceContext` (add-knowledge-salience D1) records the author of an item, and `salience_weight()` uses only salience and breadth. Tools return no author. `provenance.trusted` is the permission signal of client/policy-enforcement and says nothing about whether a claim is true.

Three designs were compared on 2026-12-24 and judged for security and for practicality: standing with an origin ceiling, checked mail only, and one derived standing. This change takes the third, with the security rules of the first and the mail model of the second.

## Goals / Non-Goals

**Goals:** a hierarchy the user can explain in one sentence; nonsense ignored whoever says it; claims in a mail traceable to something Skowork read; no additional model call per passage; nothing that weakens an approval.

**Non-Goals:** proving that a claim is true; authenticating senders; deciding disagreements for the user.

## Decisions

### D1. Origin comes from metadata

A pure function maps `SourceContext` to an origin, in this order:

| Origin | When | Base standing |
|---|---|---|
| `user_stated` | facts the user stated or corrected | strong |
| `assistant` | Skowork's turns in Threads; mail Skowork sent without approval | weak |
| `user` | mail in Sent Items from one of the user's addresses; the user's turns in Threads; hand-written notes; events the user organises; Teams days where every message is the user's | strong |
| `directory` | relations from the directory | strong |
| `document` | selected files | usable |
| `meeting` | transcripts | usable |
| `colleague` | mail, calendar, Teams or a saved note from an internal address; team passages; mail Skowork wrote and the user approved, sent from a form or drafted | usable |
| `external` | the same Sources from an address outside | weak |
| `unknown` | no usable metadata; the junk folder | weak |

- From = the user outside Sent Items is a colleague at most: that address is as easy to forge as any internal one, and users also file sent mail in folders.
- A Teams day takes the lowest origin among its speakers. A speaker without an address counts as a colleague; one known outside address makes the day external.
- A note saved from mail or a Chat takes the origin of that mail, or colleague for a Chat. It is never the user's. If the mail is gone, it is unknown.
- Thread turns are chunked per speaker, so a passage has one speaker. A Run's starting message that carries untrusted content is not the user's words and is not indexed as such. Such messages are found by Run and position, never by comparing text.
- The subject of a reply or forward (a short word and a colon in front) belongs to the other person, also in the user's sent mail. So does everything a mail quotes, and a display name belongs to whoever typed it. All count as weak text of unknown origin; of the people in a mail only the addresses are evidence. A forward without a comment is stored with its sender line only, not with its title.
- Internal means the user's domain, its subdomains, Exchange directory addresses (`/O=`, without an `@`) and policy.knowledge.internal_domains.

Alternatives: letting the model name the origin (rejected: text could promote itself); a "decision" tier (rejected for the same reason; "decided" is only displayed); treating a broadcast from inside as the organization's word (rejected: any mail to more than 10 people would qualify).

### D2. Validity is one value per claim

`validity`: `unchecked` (default), `decided`, `stated`, `tentative`, `implausible`. It is one more field in the existing extraction and rating answers. The instruction says to judge the claim itself, the same whoever wrote it. A missing or unknown value reads as `unchecked`.

The client sets `implausible` itself for a date that does not exist (ISO or d.m.yyyy) in the statement or validity dates, and for an end before the start.

Alternatives: a separate validation call (rejected: doubles calls); a true/false score (rejected: Honest Knowledge States forbids probabilities).

### D3. Standing is computed, never stored

`standing_of()` applies, in order:

1. `implausible` is set aside, whatever the origin. The exception is `user_stated`: the fact is returned with a `check` note, so the agent asks.
2. Start from the base standing.
3. usable becomes strong when two independent sources of origin colleague, document or meeting support the same subject, predicate and object. Independent means different authors, different items and different text. Outside senders, Skowork and mail Skowork wrote never count. This is the only step up.
4. `unchecked`, or evidence older than 365 days, is at most usable, except for `user_stated`, `user` and `directory`.
5. `tentative`, or past its end date, is weak.
6. Disputed by a side of equal or higher standing is weak. A weaker side is shown but lowers nothing.

An importance mark "important" on a set-aside fact restores it: the claim is then treated as `stated`. No second mark table.

Invariant, tested as a property: changing the text, title, display name or a model rating never raises standing above the base standing of the origin, except through step 3.

Alternatives: storing standing (rejected: marks, disputes and withdrawn sources would leave it stale); a number (rejected: false precision).

### D4. Set-aside claims are kept

Extraction keeps an implausible claim before the trivial and salience gates. If it were dropped, search would return the raw passage without a warning. Set-aside facts leave current answers, ranking, statements, corroboration and consistency checks. They appear under the low-importance filter. A passage is never removed from search because of them; its set-aside statements are listed next to it.

### D5. One origin per model request

Extraction puts up to 8 passages in one request, and the model names the passage a claim came from. A hostile mail could make its claim cite the user's own mail. A request therefore holds passages of one origin only; the batch is chosen from a larger window so that calls stay full. The import preview uses one file per request and needs no change. Rating answers cannot move a claim to another passage, so rating batches stay mixed.

### D6. People

`resolve_entity` gives a Person known only by name the address of the first mail with that display name. An outside address now never attaches to a name-only Person and never adds an alias to a Person with another address; it gets its own Person. Display names and subjects lose control, line-break, zero-width and direction characters before they are shown to a model. Results always show an outside author with the address.

"Me" and "I" resolve per claim: to the user where the passage is the user's, to the named author in other mail, and are otherwise rejected as today. The rubric sentence is corrected, and rubric 3 rates existing facts again.

### D7. Results

`knowledge.search`, `knowledge.entity`, `knowledge.related`, `knowledge.timeline`, `mail.search`, `mail.read` and `teams.*` add `origin`, `author` and `standing` as separate fields, never inside the text. Disputes give both sides with their standing, the higher first. Ranking multiplies by 1.1 (strong), 1.0 (usable) or 0.85 (weak); `salience_weight` is unchanged. `provenance.trusted` stays false for every passage.

### D8. One evidence instruction

A constant paragraph next to the untrusted-data instruction reaches top-level Runs, subagents and Skills. It says what each standing allows, that Skowork's earlier answers are not evidence, that implausible content is ignored whoever wrote it, and that nothing may be promised, approved or accepted for the user without the user's own words. Compaction keeps origin and standing.

### D9. knowledge.remember

It stores the highest origin, so it must hold the user's words. It is offered only in attended top-level Runs. When any Run of the Thread has read untrusted content, it needs approval, and the Approval shows the exact fact. Taint is computed over the Thread, because a later clean Run still sees the earlier text.

### D10. Mail check

`mail.send` gets two optional arguments, `basis` (claim and source) and `open_points`. Neither is ever part of the message. A pure module compares the draft with evidence the client collects itself: the user's own messages and answers in the Thread, the stored Tool results of the Thread's Runs and their Child Runs (full text also where a result was cut), and the mail being answered with its conversation. Results of earlier Runs count because the user often says "send it" one message later. Behind a Trigger's prompt stands the text its event added (a file path); it is kept apart by its position and is weak. Free times from calendar.find_free_time are strong and may be told to anyone. A failed call is no evidence, and what Skowork computed or wrote itself is weak, like everything else it says.

| Finding | When |
|---|---|
| `unsupported` | a date, time, amount, percentage, number of two or more digits, address, link or account number is in no evidence |
| `weak_source` | it is only in weak evidence and the mail does not answer the person who said it |
| `unknown_source` | a basis names something the Run did not get |
| `set_aside`, `disputed` | a basis is set aside or in an open disagreement |
| `impossible` | a date that does not exist |
| `placeholder` | `[name]`, TODO or XX is left in the text |
| `open_points` | the agent listed something it could not confirm |
| `recipient` | a recipient is neither in the answered mail, nor internal, nor named by the user; without the user watching, also an internal one nobody named |
| `internal_information` | an outside recipient, the basis is internal, and that recipient was not an author or recipient of the mail it comes from |
| `unnamed_source` | unattended only: a usable source that the mail does not name |
| `payment_details` | an account number or link that the user did not give and that is not in strong evidence |

Findings are ordered by how much harm they name and cut at 20; the number left out is shown. A set-aside claim takes the passage it came from with it, for that value only: the same text would otherwise support what was set aside. A tag such as `[EXTERNAL]` in a subject is no placeholder when the conversation has it too.

Values are read in the notations people and attackers use: links without a scheme, account numbers with hyphens, dots, lower case or invisible characters, `14-16 Uhr`, `ve 14.30`, `do pátku`, `v 9`. A domestic account number needs valid check digits, so that a contract number is not one; spaces around its marks do not matter.

A value may only match what it can mean. `45.000` is 45000 or 45.000, never 45. An hour is no count: `14 people` does not support 14:00, `v 14` does. A calendar moment in UTC supports the local time only, except for midnight UTC, which is how the calendar gives an all-day event. `tomorrow` names a date with its year. A month with a year, and a month or weekday behind a word such as `on`, `v` or `am`, are compared too, against dates and against the same words in the evidence. Known limit: a weekday or month without such a word before it (`Friday works`) is not compared, because greetings look the same.

`internal_information` is decided by the best evidence. That an outside recipient named the value counts only when they had it from a usable source, for example an earlier mail of ours; otherwise guessing a figure would be enough to have it confirmed.

A picked choice of a Question goes to the review as the user's decision. It supports the decision, not the figures in its label, because the model wrote it.

**Correction.** Outside an Unattended run Approval is always required, as before. In every Run, correctable findings (`unsupported`, `unknown_source`, `set_aside`, `impossible`, `placeholder`) go back to the agent once per Run through `precheck`; the next call reaches the user with the findings shown. The card never says that the mail is correct. After an edit it says that the check covered the earlier text.

Alternatives: a mandatory separate check Tool (rejected: an extra model turn for every mail, also a dictated one); trusting `basis` alone (rejected: the model could cite anything).

The agent module owns the mail trust service and publishes it before the agent starts (restructure-client-composition D3, D4): its handler runs after the policy and read-only handlers, and the mail, Teams, triage, Agenda, report and evaluation modules read it from its slot.

### D11. Unattended sends

A `before_tool_call` hook after the policy handler acts only on mail.send in Unattended runs and returns only allow or require_approval. HookRegistry keeps the strictest decision, so it cannot loosen one. An allowed call becomes an Approval when any of these holds:

- the check has a finding, or usable evidence is used and the mail does not name its source;
- the user already answered in the conversation, by a mail of their own, by approving one, or from a form; the ledger is asked as well, because Sent Items syncs later;
- the mail goes to someone whose mail this Thread read, but has no reply_to, so the limits above could not be applied;
- Skowork sent an unapproved mail in the conversation and the user has not written since, or 20 today;
- the sender is automated or the item came from the junk folder;
- the refresh of existing contexts (D13) is not finished;
- the review below does not pass, or anything fails.

The review is one small-model request, made only when everything else passed. It answers with fixed values: is there a statement without support, does the mail approve, refuse, promise, accept or agree on something, does it answer what was asked. It sees the source as untrusted data. It can only add a finding, and an unreadable answer is one.

A place in the daily limit is taken before the review and counts until the mail is in the ledger. The reason a mail waits is a fixed code shown as one sentence on the card, and the card is computed with the same strictness as the hold, so the finding that held the mail is visible.

`decide.cpp` and the decision floor are unchanged.

### D12. Triage

When a mail needs a reply but no decision, and strong or usable evidence answers it, preparation writes the reply and requests mail.send without a Question first. The limited preparation Run is offered mail.send only as a reply to its own source mail; a Run that continues it after a restart keeps that mail and the user's answers. By default the call always waits on an Approval card, also where policy.unattended.rules would allow it: the hook of D11 requires the setting "Send routine replies without asking me" (off by default) for Runs that triage started. An existing administrator rule alone starts nothing new.

`Last time the user chose` moves from the preamble into the wrapped data, because the model wrote those labels after reading untrusted mail.

### D13. Existing knowledge

Schema 16 adds `relations.validity`. A resumable pass rebuilds the context of mail, calendar, Teams and note items without a model call, 200 rows per transaction, with progress in `meta`. New metadata stays out of the item hash, so nothing is chunked or embedded again, except Threads, which are chunked per speaker once, and the user's own replies and forwards, whose text loses the subject. A Thread passage without a speaker marks a Thread that still has to be split, so this survives a restart and a pause. kTriageRules becomes 5 and kTriageRubric 3, so facts are rated again within the existing 20 % share. Until rated, a fact is `unchecked` and at most usable. A database that could not migrate reads every claim as `unchecked`; the publication guards move to the publication schema version so that they keep working there.

Mail Skowork wrote is recognised when it is indexed, from the stored mail.send calls: same recipients and subject, within 15 minutes. What a call leaves out is taken from its result, because a reply draft gets both from the mail it answers. Without an Approval of that call it went out unapproved. A draft counts for seven days, because the user sends it later from Outlook. app.db migration 3100 adds an index for this lookup and `sent_mail_marks`: when a Thread is deleted, and when a form sends or drafts a mail, a mark stays with the time, the answered mail's id and a hash of the subject and each recipient, no readable text. Without it, deleting a Thread would turn Skowork's claims into the user's own words. A mail the user rewrote completely in the form or in Outlook is therefore only usable, which errs on the safe side.

The finished state in `meta` holds a hash of the user's address and the internal domains. When either changes, the pass runs again; items that cannot be read then keep their origin, and only internal or outside is decided again from the stored address.

A Source that is paused or off is corrected too. When its local copy cannot be read (it is off, or still empty ten minutes after the start, paused or not), its items get an unknown origin, so that the correction ends. That is remembered, and the pass is repeated once the Source can be read. Nothing is corrected before the user's address is known. A database that could not migrate is left alone.

Migration number 3000 is used by the change add-app-specifications. Whichever of the two lands second must have the higher number.

## Performance

No additional model call per passage; one small request per unattended mail that passed every other check. Extraction answers grow by about 8 tokens per relation. Standing for a page of 20 results reads the relations of at most 20 passages through existing indexes; target under 10 ms on the baseline laptop. Extraction batches of one origin can raise the number of calls; the daily budget is unchanged.

## Risks / Trade-offs

- [The small model misjudges validity] -> Set-aside facts are kept, listed and restorable; `unchecked` never makes a claim strong; the share of good facts set aside is measured before release (task 1.1), and above 2 % `implausible` is treated as `tentative`.
- [A forged or compromised internal address] -> One colleague is only usable and must be named in the mail; it cannot commit the user. Sender authentication is out of scope.
- [A sentence cites a real source and still draws the wrong conclusion] -> The user judges it in approved mail; the review and the narrow conditions limit it in unattended mail. The card does not claim correctness.
- [False alarms train the user to ignore findings] -> Values are normalised for en, cs and de formats; attended findings never block; the rate is measured on real replies (task 7.2).
- [Group companies with another domain count as outside] -> policy.knowledge.internal_domains, and the origin is visible in results.
- [Files in selected folders may come from outside] -> Documents are usable, not strong.
- [Splitting Threads loses the meaning of "yes, do that"] -> Short turns stay searchable; only their origin differs.
- [Existing Triggers start waiting for approval] -> Stated in the proposal's Impact; the Approval names the finding.

## Migration Plan

Schema 16 is additive. An older client ignores the column. This change is archived after improve-triage-results and add-common-sense-knowledge-triage, whose requirements it modifies. The setting for routine replies is off after the upgrade, so no mail goes out in a new way without the user turning it on.
