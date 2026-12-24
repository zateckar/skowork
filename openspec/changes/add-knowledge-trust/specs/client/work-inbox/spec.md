# Spec Delta

## ADDED Requirements

### Requirement: Mail Check On The Approval Card
The Approval card of a mail.send call SHALL show the findings of Mail Check (client/mail-calendar) before the arguments, each as one sentence in the user's language, followed by the sources the mail rests on with their author and Standing. Sources and open points SHALL NOT be listed as arguments. Without findings, the card SHALL say what was compared and MUST NOT say that the mail is correct. While the user edits the message, the card SHALL say that the check covered the earlier text.

#### Scenario: Finding
- **WHEN** the mail names a date that no source has
- **THEN** the card says so before the message, and the user can still approve, edit or reject

#### Scenario: Older Approval
- **WHEN** a pending Approval was created before the check existed
- **THEN** the card is shown as before, without the section
