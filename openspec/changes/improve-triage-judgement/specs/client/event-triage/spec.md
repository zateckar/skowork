# Spec Delta

## ADDED Requirements

### Requirement: Relevance Request Context
Each relevance request SHALL state the current date and time, in the same form as the times of its events. Each mail event SHALL state whether the user is a direct recipient, in Cc, or not named, the number of recipients, and whether the user already replied in the conversation after it. Each Teams event SHALL state the kind of conversation and whether it mentions the user.

#### Scenario: Old request already answered
- **WHEN** a mail from six days ago asks the user a question and the user replied the same day
- **THEN** the event text says the user replied, and the request states today's date

#### Scenario: Mass mail
- **WHEN** a mail reaches the user in Cc with 45 other recipients
- **THEN** the event text says the user is in Cc and that there are 46 recipients

### Requirement: Judging As Of Now
The triage instructions SHALL ask the model to judge as of the current time, to not require action for an event whose moment has passed or that the user already answered, to treat an event addressed to many people or not to the user by name as information or not relevant unless it asks the user personally, and to answer uncertain only when an event gives no basis to judge.

#### Scenario: Instructions sent
- **WHEN** triage sends a relevance request
- **THEN** its instructions include these rules

### Requirement: Lapsed Items Need No Action
A mail or Teams message received more than 14 days before it is evaluated, and a calendar event that ended before it is evaluated, SHALL NOT get action required. When the model answers action required for such an item, triage SHALL keep it as information with its reason and category, and SHALL NOT open a suggestion Thread for it.

#### Scenario: Old mail evaluated late
- **WHEN** triage evaluates a mail received 40 days ago and the model answers relevant with action required
- **THEN** the item is stored as relevant information, appears in the Daily report, and no suggestion Thread is opened

### Requirement: Lapsed Items Are Not Taken In
Triage SHALL NOT queue a source item for evaluation when that item is already lapsed as Lapsed Items Need No Action defines, whether triage has seen the item before or not. A known item that is not queued SHALL keep its current state.

#### Scenario: History seen again
- **WHEN** a change of mail ids makes a mail of 7 October reach triage as new on 26 November
- **THEN** it is not queued, no model call is made for it, and no suggestion Thread is opened

### Requirement: Lapsed Suggestion Cleanup
Once after this change is installed, triage SHALL remove "Needs your action" from every suggestion Thread whose source item is lapsed: an open suggestion SHALL become withdrawn, and a started one SHALL keep its state. The Thread, its title and its Runs SHALL stay, and the cleanup SHALL NOT be recorded as a user decision.

#### Scenario: Old open suggestion
- **WHEN** the client starts with this change and an open suggestion exists for a mail received 54 days earlier
- **THEN** the suggestion is withdrawn, its Thread keeps its title and no longer shows "Needs your action", and the User Decision Log has no entry for it

#### Scenario: Old started suggestion
- **WHEN** a suggestion for a mail received 54 days earlier was started by automatic preparation
- **THEN** it stays started and its Thread no longer shows "Needs your action"

### Requirement: No Action Needed Names An Action
The control with which the user records that a suggestion needs no action SHALL be labelled as an action the user takes ("Mark as no action needed"), not as a state.

#### Scenario: Suggestion card
- **WHEN** a suggestion Thread shows its card
- **THEN** the control reads "Mark as no action needed" in English, and the same action in German and Czech

### Requirement: Calendar Events Within A Week
A calendar event SHALL be eligible for triage only while it has not ended and starts within 7 days, and, for an occurrence of a recurring series, only while no earlier occurrence of that series is still to come. After each sync cycle triage SHALL take in calendar events that have become eligible.

#### Scenario: Weekly series
- **WHEN** a weekly meeting has occurrences tomorrow, in 8 days and every week until August 2027
- **THEN** only tomorrow's occurrence is queued, and the next one is taken in after tomorrow's has ended

### Requirement: Deferred Calendar Suggestions
When the event of a calendar suggestion still exists but is no longer eligible, triage SHALL defer the suggestion: an open one becomes withdrawn, a started one keeps its state and its Runs are cancelled, and its Thread no longer shows "Needs your action". The Thread and its title SHALL stay, nothing SHALL be recorded as a user decision, and the item SHALL be evaluated again in the same Thread when its event becomes eligible.

#### Scenario: Meeting moved far out
- **WHEN** a meeting with a started suggestion is moved from next week to March
- **THEN** its preparation Run is cancelled, its Thread no longer shows "Needs your action", and in the week before March the item is evaluated again in the same Thread

### Requirement: Set Aside Suggestions Say Why
A suggestion Thread whose item was set aside because its source is lapsed, or because its event is not yet in view, SHALL say which of these applies, and SHALL NOT say that its source changed or was removed, or that Skowork is preparing it.

#### Scenario: Old mail
- **WHEN** the user opens a suggestion withdrawn because its mail is more than 14 days old
- **THEN** the card says Skowork took it out of Needs your action because the item is more than 14 days old

### Requirement: Triage Without Responsibilities
When the user's responsibilities text is empty, the instructions SHALL tell the model to treat an event as relevant when it is addressed to the user personally or asks something of them. While triage is on and the text is empty, the triage settings SHALL show a notice that triage can only tell what is addressed to the user personally.

#### Scenario: Empty responsibilities
- **WHEN** triage is on and the user has not entered responsibilities
- **THEN** the triage settings show the notice, and triage still evaluates new items
