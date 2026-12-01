## Context
When triage judges an item as needing action and automatic preparation is on, the client starts an Unattended run in the item's Thread (improve-triage-results). Its instructions (`triage::prepare_preamble`) describe one flow: a summary with the action_prep Content template, one ask_user question with response options, then the response. For a calendar event they add only "do not accept, decline or change it". There is no step that establishes what the item is, no guidance per kind of item, and no limit on size.

The user's example, 1 December 2026: "Skoda IdP DevOps Team", a meeting that recurs with a fixed agenda stated in its invitation. Preparation produced a workshop pack (minute-by-minute agenda, exercises, a decision and risk log with CSV export, 17 cited sources) and opened it in the browser. The user called the direction wrong and described the useful help: gather topics, problems and ideas about the IdP for the fixed agenda, record outcomes, and create follow-up tasks where needed.

## Goals / Non-Goals
Goals: preparation that first understands, fits the kind of item, stays proportionate, asks when unsure, and learns per series; set-aside Threads that leave the Inbox.

Non-goals: Start work Runs, meeting capture, an evaluation replay step for preparation (follow-up), automatic creation of Agenda items.

## Decisions

### D1. Understand first, and show it
The first step of every preparation is read-only and answers, from evidence:
- **Kind**: for a calendar event, whether it is an occurrence of a series (and how many earlier occurrences exist), and whether it is a regular meeting, a review or decision meeting, a workshop, or an external meeting; for mail or Chat, whether it asks the user to do something, decide, answer, or only informs.
- **The user's role**: organiser, required or optional attendee; direct recipient or in Cc.
- **Stated purpose**: the invitation's agenda or the mail's request, quoted briefly.
- **History**: Threads, meeting summaries and transcripts of earlier occurrences of the same series, and mail and Chats about the same subject since the last occurrence.

Finding of task 1.2: a preparation Run can read calendar events (`calendar.list`, `calendar.get`), search mail and Teams (`mail.search`, `mail.read`, `teams.search`, `teams.read`) and knowledge (`knowledge.search`, `knowledge.timeline`, which hold facts from meetings). No Tool reads earlier preparation Threads or meeting summaries. The client therefore passes the series context with the item: whether it is an occurrence of a series, the number of earlier occurrences in the stored calendar, the user's role, and the series preference of D5.

The prepared summary opens with "What this is": one or two lines with the kind, the role and the purpose, and one line "How I will help" naming the pattern (D2). The summary uses meeting_prep for a calendar event and action_prep otherwise (add-content-templates).

Alternatives considered:
- A separate classification call before the Run: cheaper per item, but a second prompt to keep in step, and it cannot read history.
- Leave understanding implicit: what failed in the example.

### D2. A help pattern per kind
| Kind | Help |
|---|---|
| Recurring meeting with a fixed agenda | Collect open topics, problems and ideas since the last occurrence from mail, Chats, knowledge and earlier notes; propose them as points under the agenda's headings; offer a place to record outcomes; after the meeting, propose follow-ups as Agenda items for the user to confirm. |
| One-off review or decision meeting | A short pre-read: what is decided, the options, the user's likely position and open questions. |
| A meeting the user organises | A draft agenda from the attendees' open items, and what the user needs from whom. |
| A request (mail or Chat) | The current flow: summary, one question with response options, the response. |
| Information only | No preparation; the item goes to the Daily report. |

The pattern is chosen from the evidence of D1. When two fit, the smaller one is chosen and the other is offered.

Alternative considered: free-form "prepare what is useful". Rejected: it is what produced the workshop pack.

### D3. Small until asked
An automatic preparation produces at most about one screen: the summary and, where the pattern calls for it, one list or one question. Until the user has answered, its Run gets only read-risk Tools, and the client also removes from its Tool catalog the Tools that create Apps or pages, open a browser, or write files, whatever their risk class. Bigger help (a pre-read pack, a workshop plan) is offered as an ask_user choice.

Finding of task 1.1: the pack was built and opened with `apps.create` and `apps.open`, both declared `write_local`. "Only read-risk Tools until the user answers" existed only as a sentence in the instructions; the Run was limited by policy.unattended.allowed_risk alone, which on this instance allows write_local. So the runtime now enforces the limit for a Run started as an automatic preparation (its origin carries a preparation marker, so the limit survives a restart): until a question of the Run has an answer, only Tools declared `read` are available, minus Tools that create Apps, drive the browser or control the computer (`apps.*`, `browser.*`, `computer.*`); `find_tools`, `ask_user`, `read_attachment` and `update_plan` stay. Reading files stays allowed.

Alternatives considered:
- Instructions only: they already said "never write files" and did not hold.
- A token cap on the Run: limits cost, not direction.

### D4. Ask when the direction is unclear
When D1 does not establish the purpose (for example a meeting with no agenda, no history and a vague title), the first output is "What this is" and one ask_user question with two or three directions, each in a few words, instead of a guessed result.

### D5. Series preferences
A recurring series is identified by its series id, or by organiser and normalised subject when there is none. Triage keeps, per series, the pattern used last time and the user's answer (from the User Decision Log, client/evaluation), and the next occurrence's preparation starts from them. The suggestion card of a series occurrence has a "Stop preparing this series" button next to "Mark as no action needed". It stores `stopped` for the series: its later occurrences are still triaged but not prepared. Settings > Triage lists stopped series and lets the user resume one. The answer the user gave to the previous occurrence's preparation question is passed to the next occurrence's preparation as context ("Last time the user chose: ...").

Alternatives considered:
- Stop automatically after one No action needed: one occurrence can be skipped for a reason that does not apply to the next.
- Ask "Stop preparing this series?" after No action needed: that action archives the Thread, so the question would sit in a Thread the user has just left.

### D6. Set-aside Threads leave the Inbox
A suggestion Thread whose item triage set aside (lapsed or out of view, improve-triage-judgement D7, D9), in which the user has not written and which has no Run the user started, is archived and marked read. When triage evaluates the item again in the same Thread (D9 of improve-triage-judgement), the Thread returns from the archive, unread. Threads the user wrote in or started stay where they are, without "Needs your action".

Alternative considered: delete them. Rejected: the Thread may hold a preparation the user wants to look at later.

A Run counts as the user's only when the user sent it: a message or Start work, not unattended and not marked as a preparation (`runtime::started_by_user`). Found on 1.12.2026: the organiser updated a weekly series. The installed 0.2.0, which has no calendar window, took in every occurrence up to 2027 and started a preparation Run for each. A build of this change then set them aside but left about 40 Threads in the Inbox. 0.2.0 had marked its preparation Runs only as unattended, without `kPreparationOriginRef`, so the hook took them for the user's Runs. The once-pass for existing Threads runs once more under a new key (`setaside_archived.2`), so Threads deferred under the old hook leave the Inbox too.

### D7. Judged as the user sees it
Before the change is archived, ten real items prepared with it (three recurring meetings, two one-off meetings, three requests, two informational items) are reviewed on screen, and for each the user marks whether the direction was right. This review is the acceptance; an evaluation replay step for preparation is a follow-up.

Review of 1 December 2026, on the user's data with a build of this change. The user asked Claude to judge the results; the items were prepared through a developer-only command (`dev.triage_prepare`, developer-endpoint builds only) that runs the same instructions, context and Tool limit as automatic preparation in a separate "Review: ..." Thread. Eleven items: four recurring meetings (two organised by the user), a recurring team lunch, the user's own vacation, three requests and two notifications.

First round, as the user would read it:
- Right direction: SKODA LLM status, API Portal status, New Software Delivery (topics under the standing agenda, offer to record outcomes), the ŠIP request (a question with three response options), and three notifications (one sentence, nothing to prepare).
- Blocked: the IdP DevOps meeting (the user's own example) and the asset-activation request stopped at "Continue without knowing / Stop". Cause: `mail.search` failed on a preview cut in the middle of a Czech character (local Outlook previews were cut at byte 255 before the UTF-8-safe cut), and the runtime treated a failed read as an unknown outcome. Both fixed: the preview is cut on a character boundary, and a Tool declared `read` is replay-safe, so its failure is a plain failure (client/agent-runtime delta).
- Too much: the lunch and the vacation said "nothing to prepare" but still added a meeting_prep block; meeting preparations ran to 18 to 23 lines. The instructions now say "without the Content template" for nothing to prepare, and "at most 8 points or lines in total, each one line".

Second round after the fixes (six items): the IdP DevOps meeting opens "a recurring, in-person IdP DevOps workshop; you are a required attendee, and the standing agenda covers strategy, technical issues, operations, and risks", lists the pressing updates since 16 October under those headings and offers to record outcomes, which is what the user described as useful; the status meetings are 11 and 18 lines including the meeting facts; the lunch and the vacation are one sentence each; the asset-activation request shows what is asked, the amount and the deadline of 7 December. Eleven of eleven in the right direction. Tokens per item were not measured.

Seen, not fixed here: triage judged the user's own vacation and a social lunch as needing action (a triage verdict, input for a triage follow-up); in the first IdP run a `delegate` call got a subagent without usable Tools; Skowork sometimes ignores `app.quit`, takes about four minutes to stop, or hangs after logging "stopped".

## Risks / Trade-offs
- [Risk] The understanding step costs more reading per item. -> Mitigation: it is bounded to the four questions of D1 and to the daily cap of 30 preparations; the review in D7 records tokens per item.
- [Risk] A wrong kind leads to the wrong pattern. -> Mitigation: "What this is" shows the kind, so the user sees the mistake at once, and D4 asks when the evidence is thin.
- [Risk] Archiving hides a Thread the user expected in the Inbox. -> Mitigation: only Threads the user never wrote in or started, and they return when their item is current.

## Migration Plan
Existing set-aside Threads are archived once on the first sweep after the change is installed (D6). Existing preparations are left as they are.
