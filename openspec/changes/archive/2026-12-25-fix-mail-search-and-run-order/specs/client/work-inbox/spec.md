# work-inbox Delta

## MODIFIED Requirements

### Requirement: Thread List Entries
The inbox SHALL show each Thread as a list entry with:
- an automatically generated title that the user can rename;
- a preview of the last message;
- the relative time of the last activity;
- an unread indicator;
- an Action indicator when the Thread has an Action item;
- a running indicator when a Run is active, or a queued indicator while it waits for a slot;
- an origin badge: user, trigger, remote, meeting, fork or system (System Threads).

#### Scenario: New Thread gets a title
- **WHEN** the first Run of a new Thread produces its first response
- **THEN** the Thread's list entry shows a generated title of at most 80 characters, and the user can rename it

#### Scenario: Origin badge
- **WHEN** a Thread was created by a Trigger
- **THEN** its list entry shows the trigger origin badge

#### Scenario: Answered Run waits for a slot
- **WHEN** the user answers the last open Action item of a Thread's Run and no slot is free
- **THEN** the entry shows the queued indicator and no Action indicator until the Run continues

### Requirement: Smart Views
The inbox SHALL provide the views Unread, Action, Running, All and Archive.
- **Unread:** Threads with unseen results, and Chats with unread messages.
- **Action:** Threads with at least one open Action item.
- **Running:** Threads with a Run that is running or waits for a slot.
- **All:** every Inbox entry not archived, in the Inbox or a folder.
- **Archive:** archived Inbox entries.
Unread and Action show a count badge when the count is greater than zero.

#### Scenario: Thread needs approval
- **WHEN** a Run is interrupted for an Approval
- **THEN** its Thread appears in the Action view and the Action count increases by one

#### Scenario: Running view spans all Threads
- **WHEN** three Threads have active Runs, including Runs started by Triggers while the window was closed
- **THEN** the Running view lists all three Threads after the window opens

#### Scenario: Unread Chat
- **WHEN** a message arrives in a Chat the user does not have open
- **THEN** the Chat appears in the Unread view and the Unread count includes it

## ADDED Requirements

### Requirement: Runs Waiting For A Slot
A Thread's Run waits for a slot when none of the Thread's Runs is running and one is queued, or is interrupted with every Action item resolved. While it waits, the feed SHALL say that the Run is queued and waits for other work to finish, instead of showing it as working.

#### Scenario: Message sent while all slots are in use
- **WHEN** the user sends a message and no slot is free
- **THEN** the feed shows below the message that the Run is queued, and shows the working status once the Run starts
