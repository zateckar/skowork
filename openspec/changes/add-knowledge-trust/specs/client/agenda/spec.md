# Spec Delta

## ADDED Requirements

### Requirement: Evidence In Prepared Drafts
Agenda preparation SHALL be told the knowledge origin of each source of the item. Its draft SHALL state only claims with strong or usable evidence and list everything else as information the user still has to supply. When the user opens a prepared mail draft for sending, the client SHALL show the findings of Mail Check (client/mail-calendar) for it above Send. The findings MUST NOT prevent the user from sending.

#### Scenario: Figure without evidence
- **WHEN** a prepared draft holds an amount that no source of its preparation has
- **THEN** the form names the amount above Send, and Send stays available
