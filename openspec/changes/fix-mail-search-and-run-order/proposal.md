# Proposal

## Why

On 2026-12-24 Skowork was used for a day's email triage and meeting preparation on a real mailbox (4,557 messages in the inbox, 34 mail folders). These problems made it slow:

- **Mail search.** A Thread that searched mail was still on its first step after 57 minutes, with Outlook using 95 to 97% of one core. On the Local Outlook backend a search with words reads the body of every message in every folder. The date range of the call is not used to narrow that read; it only removes results afterwards. It can also lose matches: the newest matches fill the result limit before the date range is applied.
- **Conversations.** Reading a whole conversation opened every message in the inbox and Sent Items to compare its conversation id, about 6 ms each.
- **Waiting Runs.** The user answered a question at 23:47 and the Run continued at 00:06, because background preparation held the slots. Nothing showed that the Run was waiting: the Thread kept "Needs your action", and queued Threads said "Running".

## What Changes

- On the Local Outlook backend, mail.search uses Outlook's search index when the mailbox has one, and applies the date range and attachment condition in Outlook together with the words.
- On the Local Outlook backend, mail.read finds the messages of a conversation from a batched listing of the two folders and opens only those.
- When a slot becomes free, the user's Runs start before other Unattended runs. A Run that continues after the user's answer counts as the user's, and does not wait for an Unattended slot.
- A Thread whose Run waits for a slot shows "Queued" in the Thread list and in the feed. A Run whose Action items are all answered no longer counts as needing action.

Out of scope:
- The slot limits themselves, and pausing an Unattended run that is already running.
- The Microsoft Graph backend, whose search runs on the server (design.md D1).
- The sender condition of mail.search, which still filters the results.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `client/mail-calendar`: Mail Search On Local Outlook and Conversation Lookup On Local Outlook (added).
- `client/agent-runtime`: Order Of Waiting Runs (added).
- `client/work-inbox`: Thread List Entries and Smart Views (modified), Runs Waiting For A Slot (added).

The delta of `add-scheduled-and-remote-tasks` for `client/scheduler`, Concurrency Of Unattended Runs, gains a reference to Order Of Waiting Runs for the answered Run, so that the two agree.

## Impact

- **Roadmap:** 70, Hardening. Depends on add-local-outlook-and-teams, add-scheduled-and-remote-tasks and add-work-inbox.
- **Code:** `mail/mail_tools`, `mail/com_outlook_session`, `runtime/runtime`, `inbox/inbox_store`, `inbox/inbox_service`, `shell` (list and feed), strings (en, cs, de).
- **Data:** none. No migration and no new policy key.
