# Spec Delta

## ADDED Requirements

### Requirement: Opening Cited Sources
Choosing a cited source SHALL open it where it lives:
- a Thread in the window;
- a web address through the link confirmation;
- an indexed file in its application;
- a mail or calendar event of the Local Outlook backend in Outlook;
- a Teams message's conversation in Teams.

This SHALL hold for citations in answers and generated surfaces and for the Agenda's Open source. When the source cannot be opened, the window SHALL say so visibly with the reason.

#### Scenario: Cited mail
- **WHEN** the user clicks the citation of a mail in a prepared answer, with the Local Outlook backend
- **THEN** the mail opens in Outlook

#### Scenario: Cited Teams message
- **WHEN** the user chooses Open source on an Agenda item whose source is a Teams message
- **THEN** Teams opens that conversation

#### Scenario: Source no longer there
- **WHEN** the user clicks the citation of a mail that was deleted
- **THEN** the window shows that the source cannot be opened and why

### Requirement: Compact Citation Links
The citations of a generated component SHALL be one wrapping row of compact links, each showing the citation number, the source's title and, when known, its date.

#### Scenario: Three messages of one conversation
- **WHEN** a component cites three mails titled "Aktivace majetku" from 28.11., 30.11. and 1.12.
- **THEN** one row shows three links, each with its number, the title and its date
