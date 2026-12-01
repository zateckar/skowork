# Spec Delta

## ADDED Requirements

### Requirement: Daily Report Is One Answer
The Daily report SHALL be one assistant answer. Its instructions SHALL ask the model to write nothing before the report, also when it uses tools first.

#### Scenario: Report after a tool call
- **WHEN** the model reads a mail with mail.read before it writes the report
- **THEN** the instructions it received ask it not to announce that step, and the Thread's answer is the report
