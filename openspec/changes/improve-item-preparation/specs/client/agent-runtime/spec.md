# Spec Delta

## ADDED Requirements

### Requirement: Failed Reads Are Failures
When a call of a Tool declared with the read risk class fails, the Run SHALL receive it as a failure and continue. The runtime SHALL NOT treat it as a call of unknown outcome and SHALL NOT ask the user whether to continue without knowing.

#### Scenario: Search fails in an Unattended run
- **WHEN** a mail search in an automatic preparation fails with an error
- **THEN** the Run gets the error as the tool result, no "Continue without knowing" question appears, and the Run goes on
