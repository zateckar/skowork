# Spec Delta

## ADDED Requirements

### Requirement: Quality Counters
At the metadata and content levels of policy.telemetry.level, the client SHALL send daily quality counters. They are operational data, like the other metrics listed in Metadata Level Contents. The counters are:
- **Agenda:** items admitted, and items marked done, dismissed or edited.
- **Knowledge:** facts stored, and facts the user edited, deleted, or marked more or less important.

#### Scenario: Telemetry off
- **WHEN** policy.telemetry.level is off
- **THEN** no quality counters are sent

### Requirement: Triage Quality Counters
With the Quality Counters, the client SHALL send daily triage counters: suggestions created, by category and action; suggestions the user dismissed, marked No action needed, or started work on; suggestions left untouched after 7 days; and batch failures, by kind.

#### Scenario: Untouched suggestion counted
- **WHEN** a triage suggestion created 8 days ago was never dismissed, marked or started
- **THEN** that day's counters include it among the suggestions left untouched after 7 days

### Requirement: Meeting Quality Counters
With the Quality Counters, the client SHALL send daily meeting capture counters:
- meetings and minutes transcribed;
- speakers detected, speakers still unnamed 7 days after the meeting, and speakers renamed by the user;
- vocabulary terms the user added;
- meetings the user had transcribed again;
- the share of segments marked unclear.

#### Scenario: Unnamed speakers counted
- **WHEN** a meeting from 8 days ago still has two speakers named "Speaker 1" and "Speaker 2"
- **THEN** that day's counters include 2 speakers still unnamed after 7 days, and no meeting identifier

### Requirement: Quality Counter Content
Each quality counter SHALL carry the client version and the identifier of the instructions and settings in effect (client/evaluation). Counters MUST NOT carry item, Thread, meeting or person identifiers, names, subjects, sender domains, categories created by the user, vocabulary terms, or any other content.

#### Scenario: Counters without content
- **WHEN** at metadata level the user dismisses 6 of 20 triage suggestions in a day
- **THEN** that day's telemetry holds the counts 20 created and 6 dismissed with the triage instruction identifier, and no subject, sender or item identifier
