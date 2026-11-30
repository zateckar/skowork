## Why
Automatic preparation (improve-triage-results) prepares every action item the same way: summarise what is asked, ask how to respond, write the response. Nothing makes it first find out what kind of item it is and what would help the user. On 1 December 2026 a recurring "Skoda IdP DevOps Team" meeting with a fixed agenda received a full workshop pack: a minute-by-minute agenda, exercises, an editable decision log with CSV export and 17 cited sources, opened in the user's browser. The user's judgement: the purpose was missed. For a regular meeting the useful help is to gather topics, problems and ideas for its fixed agenda, give a place to record outcomes, and turn follow-ups into tasks. The run also produced pages and opened a browser, which an Unattended run that has not heard from the user should not do.

The same screen showed 82 meeting Threads in the Inbox, most of them later occurrences of one series that triage had set aside (improve-triage-judgement D9). They no longer said "Needs your action", but they stayed in the Inbox and unread, so for the user nothing had been cleaned up.

## What Changes
- Preparation first establishes, read-only, what the item is: its kind, the user's role, its stated purpose or agenda, and what happened before (earlier occurrences of a series, related mail and Chats). The result opens the prepared summary as "What this is", with the help Skowork intends to give.
- Each kind of item has a help pattern: a recurring meeting with a fixed agenda, a one-off meeting, a meeting the user organises, a request, and information that needs no preparation.
- Preparation stays small until the user asks for more: about one screen, no Apps, pages, browser or files. Larger help is offered as a choice.
- When the evidence does not make the purpose clear, preparation asks first instead of guessing.
- Preparation remembers, per recurring series, what the user chose, and after "Mark as no action needed" on an occurrence asks once whether to stop preparing that series.
- A suggestion Thread that triage set aside and that the user never wrote in is archived and marked read; it returns to the Inbox when its item becomes current again.

## Capabilities

### New Capabilities

### Modified Capabilities
- `client/event-triage`: how an action item is prepared, series preferences, and where set-aside suggestion Threads go.

## Impact
- Client: the preparation instructions and the Run's Tool catalog for automatic preparation, triage state for series preferences, archiving of set-aside Threads. The meeting_prep and action_prep Content templates (add-content-templates) gain the "What this is" part.
- Roadmap position 60. Depends on improve-triage-results (automatic preparation), add-content-templates (action_prep, meeting_prep) and improve-triage-judgement (set-aside items, calendar view).
- Out of scope: preparation the user starts with Start work (it already has the user's attention), meeting capture and transcripts themselves, a replay step for preparation in the evaluation (a follow-up), and turning meeting outcomes into Agenda items automatically (the Run proposes them; the user confirms).
