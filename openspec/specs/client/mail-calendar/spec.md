# client/mail-calendar Specification

## Purpose

Defines how the client reads, searches, drafts and sends the user's email and manages their calendar. The full capability arrives with add-mail-calendar and add-local-outlook-and-teams; this spec holds the requirements already merged from later changes.

## Requirements

### Requirement: Mail Search On Local Outlook
On the Local Outlook backend, mail.search SHALL apply the words, the date range and the attachment condition of a call together, before it limits the number of results. When the mailbox has a search index, it SHALL match the words through that index, from the beginning of a word, without reading message bodies. Without an index it SHALL read message bodies only for messages that match the other conditions.

#### Scenario: Words and a date range
- **WHEN** the agent searches for a word since a date, and more messages than the result limit contain that word after the end of the range
- **THEN** the matching messages inside the date range are returned

#### Scenario: Indexed mailbox
- **WHEN** the agent searches all folders of an indexed mailbox for a word
- **THEN** messages with a word in the subject, body or sender name that begins with it are returned, and no message body is read to find them

#### Scenario: Mailbox without an index
- **WHEN** the mailbox has no search index and the agent searches for a word in a date range
- **THEN** only messages received in that range are read for the word

### Requirement: Conversation Lookup On Local Outlook
On the Local Outlook backend, mail.read of a whole conversation SHALL open only messages that belong to that conversation.

#### Scenario: Short conversation in a large inbox
- **WHEN** the agent reads the conversation of a message, and the inbox holds thousands of other messages
- **THEN** the conversation's messages in the inbox and Sent Items are returned, and no other message is opened
