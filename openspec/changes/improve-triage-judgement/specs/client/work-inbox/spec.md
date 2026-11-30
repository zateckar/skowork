# Spec Delta

## ADDED Requirements

### Requirement: Source Date Of Triage Entries
An Inbox entry that triage created for a Source item SHALL show the date and time of that item (when it was received, sent, or starts) instead of its last activity. The order of entries SHALL NOT change. An entry without a recorded item time SHALL show its last activity.

#### Scenario: Meeting tomorrow
- **WHEN** an entry shows the time of a meeting that starts tomorrow
- **THEN** it shows the meeting's date, never "yesterday" or another past wording

#### Scenario: Old mail surfaced today
- **WHEN** triage opens a suggestion today for a mail received on 3.9.2026 and its preparation Run finishes
- **THEN** the Inbox entry shows 3.9.2026, not the time of the Run
