# Design

## Diagnosis

Measured on 2026-12-25 on the user's mailbox with Outlook 16, one search term, results compared by message id:

| Inbox only | Hits | Time |
|---|---|---|
| Body scan (`LIKE`) with the date range | 65 / 9 / 3 | 5,482 / 286 / 284 ms |
| Search index (`ci_startswith`) with the date range | 65 / 9 / 3, none missing | 257 / 63 / 74 ms |
| Body scan, a two-word phrase | 1 | 18,695 ms |
| Search index, the same phrase | 1 | 289 ms |

Over all 34 mail folders the index search took 9.8 s when each folder was sorted before it was filtered, as the client does, and 5.2 s when only the matches were sorted.

Over the same 34 folders (35,639 messages), the body scan for "Azure DevOps" as the client ran it took 48 s.

In the runtime, `pump_locked` starts Runs in the order they became ready. A preparation Run stays marked Unattended after the user answers it, so it also waited for one of the two Unattended slots, which other preparation Runs held.

## D1 Use Outlook's search index

- **Choice:** when the store reports that instant search is enabled, words are matched with `ci_startswith` on subject, body text and sender name. Otherwise, or when Outlook refuses the index condition, the old body scan runs, but only on the messages that pass the cheap conditions (date, attachments). Matches are sorted after filtering, not the whole folder before it.
- **Date range:** on the Local Outlook backend the tool sends the words and the conditions together. Microsoft Graph does not accept `$search` with `$filter` on messages, so its request stays as it is.
- **Alternatives:** the local mail copy (fast, but it covers only the sync window and would miss older mail); Outlook's AdvancedSearch (one search over all folders, but it is asynchronous and needs an event sink, and the index already gives most of the gain); `ci_phrasematch` (whole words only: it found 19 of 65).
- **Consequence:** the index matches the beginning of words. "stack" no longer finds "Azurestack". The local copy used offline already behaves this way. The tool description says so.

### Conversations

Outlook has no filter for the conversation id. The client compared it message by message: 300 messages took 1,701 ms, so an inbox of 4,557 takes about 26 s plus Sent Items.

- **Choice:** list both folders in batches with the conversation id as a column, as the sync already lists folders, and open only the matches. Measured: 5,930 rows of inbox and Sent Items in 255 ms.
- **Alternatives:** Outlook's own conversation object (40 ms, but it needs a message to start from, includes other folders and is not available in every store); the local copy (only the sync window).

## D2 The user's Runs first

- **Choice:** a free slot goes to, in this order: Runs that continue after an interrupt, queued attended Runs, queued Unattended runs. Within each group the existing order stays. An Unattended run is only ever continued by the user's answer (subagent approvals that expire belong to attended Runs), so every continued Run is the user's work and no new stored state is needed, also after a restart.
- **Unattended slots:** a continued Run does not wait for an Unattended slot. While it runs it still counts as one, so background work gives way rather than adding load. `policy.llm.max_concurrent_runs` stays a hard limit.
- **Alternatives:** a reserved slot for the user (wastes a slot when the user is away; with the defaults of 3 and 2 one slot is already free of Unattended runs); stopping an Unattended run to make room (loses paid work); marking the answered Run attended (would also change its approval rules and limits).

## D3 Show waiting as waiting

- **Choice:** a Thread entry gets a `queued` flag: no Run is running, and one is queued or is interrupted without an open Action item. Such an interrupted Run also counts for the Running view and no longer for the Action view. The feed's status line says that the Run waits for other work to finish.
- **Alternatives:** a new Run state (needs a migration and touches every consumer of the state for a display matter).

## Risks

- [Mail that arrived seconds ago may not be in Outlook's index yet] -> Outlook indexes new mail within seconds; the triage and Agenda read new mail through the sync, not through search.
- [Many answered Runs hold back background work] -> They are bounded by the user's own answers, and background work continues when they end.
- [The index of a mailbox is switched off or damaged] -> The old scan is the fallback, narrowed by the date range.

## Acceptance

2026-12-25, the client's own Outlook session on the same mailbox (`local_apps_probe search`), all folders, up to 50 results opened:

| Words | With a 22-day range | Any date | Conversation lookup |
|---|---|---|---|
| A frequent word | 3.16 s (50) | 3.02 s (50) | 0.17 to 0.61 s |
| A rare word | 0.80 s (10) | 3.08 s (50) | 0.17 to 0.37 s |
| "Azure DevOps" | 0.55 s (1) | 2.23 s (35) | 0.17 to 0.19 s |

Every result was inside the date range, and every conversation held only its own messages. The Thread list and feed were inspected in offscreen pictures with three Runs holding the slots: an answered Run and a new Run both show "Queued", and the Action view is empty.

The release build was then used on the same mailbox: three Threads that search mail and one calendar question, started within 25 seconds. The fourth showed "Queued" until a slot was free. All four had answered about 90 seconds after the first one started, with Outlook at 6% of one core on average (before: 95 to 97%, and a triage Thread still on its first step after 57 minutes). The order after an answered question was verified by unit tests only.
