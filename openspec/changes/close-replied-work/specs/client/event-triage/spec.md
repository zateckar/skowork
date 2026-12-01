# Spec Delta

## ADDED Requirements

### Requirement: Replied Items Close
An open or started triage action item from mail or Teams SHALL be closed as replied when the user replies to its source after it arrived: its active Run is cancelled and its Thread archived and marked as replied. Triage SHALL NOT create a Thread for a source the user had already answered. A mail reply is a sent, non-draft message in Sent Items with the same conversation id; a Teams reply is a non-system message of the user posted later in the same conversation and, in a channel, the same thread.

#### Scenario: Replied in Outlook
- **WHEN** a prepared action Thread waits on its Question card and the user answers the mail in Outlook
- **THEN** the Run is cancelled, the Thread moves to the Archive, and restoring it shows that the user already replied

#### Scenario: Replied in Teams
- **WHEN** a colleague asks the user a question in a one-to-one Teams chat, triage opens an action Thread, and the user answers in that chat
- **THEN** the Thread is archived and shows that the user already replied

#### Scenario: Another thread of the channel
- **WHEN** the user is mentioned in one channel thread and later posts in a different thread of that channel
- **THEN** the action Thread for the mention stays open

#### Scenario: Replied before triage
- **WHEN** the user answered a mail before triage classified it as needing action
- **THEN** no action Thread is created for it

#### Scenario: Source revised after the reply
- **WHEN** the source of an item closed as replied is revised
- **THEN** the item is not reopened

#### Scenario: Daily report
- **WHEN** the Daily report lists open action items
- **THEN** an item closed as replied is not among them
