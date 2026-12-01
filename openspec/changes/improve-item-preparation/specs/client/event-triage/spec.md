# Spec Delta

## ADDED Requirements

### Requirement: Understanding Before Preparation
An automatic preparation SHALL first establish, using only reading Tools, the kind of item, the user's role in it, its stated purpose or agenda, and what happened before it (earlier occurrences of the same series and related mail and Chats). The prepared summary SHALL open with what the item is and how Skowork intends to help.

#### Scenario: Recurring meeting
- **WHEN** an occurrence of a weekly meeting with an agenda in its invitation is prepared
- **THEN** the summary opens by saying it is a recurring meeting with a fixed agenda, the user's role, and that Skowork will gather topics for that agenda

### Requirement: Preparation Fits The Kind Of Item
An automatic preparation SHALL help in the way that fits the kind of item: for a recurring meeting with a fixed agenda, by gathering open topics, problems and ideas for that agenda and offering to record outcomes and follow-ups; for a one-off review or decision meeting, with a short pre-read; for a meeting the user organises, with a draft agenda; for a request, with the response flow of Automatic Preparation Of Action Items. An item that only informs SHALL NOT be prepared.

#### Scenario: Regular meeting, not a workshop
- **WHEN** a recurring team meeting whose invitation lists its standing agenda is prepared
- **THEN** the result is a list of topics for that agenda and an offer to record outcomes, not a workshop plan

### Requirement: Proportionate Automatic Preparation
Until the user has answered, an automatic preparation SHALL produce at most about one screen of content, and SHALL NOT create Apps or pages, open a browser or write files, whatever the risk class of the Tools that would do so. Larger help SHALL be offered to the user as a choice.

#### Scenario: Large help offered, not built
- **WHEN** a workshop invitation is prepared
- **THEN** the Thread shows the summary and a question offering a fuller preparation, and no page or browser window was opened

### Requirement: Asking When The Purpose Is Unclear
When the evidence does not establish an item's purpose, an automatic preparation SHALL ask the user, with two or three possible directions, before producing anything beyond the summary.

#### Scenario: Meeting without agenda or history
- **WHEN** a one-off meeting titled "Sync" with no description and no related mail is prepared
- **THEN** the Thread shows what is known and a question with possible directions, and nothing else is produced

### Requirement: Series Preparation Preferences
For a recurring series, preparation SHALL be told the answer the user gave to the previous occurrence's preparation. The suggestion of a series occurrence SHALL offer to stop preparing that series; once stopped, later occurrences SHALL still be triaged but not prepared, until the user resumes the series in the triage settings.

#### Scenario: Stopping a series
- **WHEN** the user chooses Stop preparing this series on this week's "API Portal - status meeting"
- **THEN** next week's occurrence gets a suggestion without a preparation Run, and the triage settings list the series with a way to resume it

### Requirement: Set-Aside Threads Leave The Inbox
A suggestion Thread whose item triage set aside, in which the user has not written and in which the user started no Run, SHALL be archived and marked read. When triage evaluates its item again, the Thread SHALL return to the Inbox unread. A Thread the user wrote in or started SHALL stay where it is.

#### Scenario: Later occurrences of a series
- **WHEN** triage sets aside 40 later occurrences of a weekly meeting whose Threads the user never opened
- **THEN** none of them is in the Inbox or counted as unread, and each returns to the Inbox in the week of its occurrence

#### Scenario: Automatic preparation is not the user's work
- **WHEN** a set-aside Thread holds only an automatic preparation Run, also one started by an earlier version
- **THEN** the Thread leaves the Inbox like a Thread without Runs
