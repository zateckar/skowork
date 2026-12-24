# Spec Delta

## ADDED Requirements

### Requirement: Origins In The Daily Report
The Daily report SHALL be told the knowledge origin of each mail and Teams message it covers, SHALL name the source of a claim that is not strong, and SHALL leave out implausible claims.

#### Scenario: Outside claim
- **WHEN** an outside sender announces a price change
- **THEN** the report says who announced it and does not present it as a fact

### Requirement: Mail Sent Without Approval
The Daily report SHALL list every mail Skowork sent without approval since the previous report, with recipient, subject and a link to its Thread. The client SHALL add this list itself from its records, not from the model's answer.

#### Scenario: Two routine replies
- **WHEN** Skowork sent two replies without approval since the last report
- **THEN** the report lists both, each with a link to its Thread

#### Scenario: None sent
- **WHEN** no mail was sent without approval
- **THEN** the report has no such list
