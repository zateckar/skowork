# Spec Delta

## ADDED Requirements

### Requirement: Prompt Quit
After the user confirms Quit, the client SHALL exit within 10 seconds, unless a Tool or worker it must stop does not respond. It SHALL NOT wait for background model requests to finish: model requests and retry waits in flight SHALL be cancelled, and no new model request SHALL be sent.

#### Scenario: Quit during knowledge indexing
- **WHEN** the user quits while the knowledge indexer waits for a model answer
- **THEN** the request is cancelled and the client exits within 10 seconds

### Requirement: Work Interrupted By Quit Is Kept
A background request cancelled because the client quits SHALL NOT be recorded as a failure, a failed attempt or in a quality counter. The work it was doing SHALL stay queued and be done after the next start.

#### Scenario: Quit during a triage batch
- **WHEN** the user quits while a triage batch is with the model
- **THEN** the batch's items stay pending, with no triage error, failed-batch counter or backoff recorded

#### Scenario: Passages are extracted after the next start
- **WHEN** the user quits during a knowledge extraction
- **THEN** the passages being extracted are extracted after the next start

### Requirement: Quit Is Traced
The client SHALL log when quitting begins, and SHALL log by name, without content, each shutdown step that takes one second or longer.

#### Scenario: A slow step is traced
- **WHEN** a shutdown step takes one second or longer
- **THEN** the log names the step and how long it took
