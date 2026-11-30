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

### Requirement: Triage Without Responsibilities
When the user's responsibilities text is empty, the instructions SHALL tell the model to treat an event as relevant when it is addressed to the user personally or asks something of them. While triage is on and the text is empty, the triage settings SHALL show a notice that triage can only tell what is addressed to the user personally.

#### Scenario: Empty responsibilities
- **WHEN** triage is on and the user has not entered responsibilities
- **THEN** the triage settings show the notice, and triage still evaluates new items
