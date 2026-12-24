# Spec Delta

## ADDED Requirements

### Requirement: Other People's Text In A Mail
What a mail quotes, the subject of a reply or forward, and the display names of people SHALL NOT count as the words of its sender, also in the user's own sent mail. Text an event adds to a Trigger's prompt, such as a file name, SHALL NOT count as the user's words.

#### Scenario: Account number in a subject
- **WHEN** an outside sender puts an account number in the subject, and the user's reply keeps that subject
- **THEN** the account number is not taken as given by the user

#### Scenario: Account number in a display name
- **WHEN** an outside sender's display name holds an account number, and the user once answered that sender
- **THEN** the account number is not taken as given by the user

#### Scenario: File name with an address
- **WHEN** a file Trigger starts a Run for a file whose name holds a mail address
- **THEN** that address does not count as named by the user

### Requirement: Origin In Mail Results
mail.search and mail.read SHALL return for each message the knowledge origin of its author and its Standing, as defined by client/knowledge-graph, in fields separate from the message text.

#### Scenario: Outside sender
- **WHEN** mail.read returns a message from an outside address
- **THEN** the result says that its author is outside the organization

### Requirement: Mail Check
Before a mail.send call is presented for Approval or allowed, the client SHALL compare the message with evidence it collects itself and report: dates, named months and weekdays, times, amounts, figures, addresses, links and account numbers that are in no evidence or only in weak evidence; sources the Run did not get, or that are set aside or disputed; dates that do not exist; placeholders; and points the agent could not confirm.

#### Scenario: Invented figure
- **WHEN** the agent writes "the budget is 45 000 EUR" and no evidence holds that amount
- **THEN** the finding names the amount, and the agent can correct the mail once before the user sees it

#### Scenario: Amount a thousand times higher
- **WHEN** the evidence says "45 EUR" and the mail says "45.000 EUR"
- **THEN** the check reports the amount

#### Scenario: Another weekday
- **WHEN** a colleague writes "on Thursday at 10:00" and the reply says "on Friday at 10:00"
- **THEN** the check reports the weekday

#### Scenario: Time in another zone
- **WHEN** a calendar event starts at 13:00 UTC, the user's local time is one hour ahead, and the mail says 13:00
- **THEN** the check reports the time, and 14:00 has no finding

### Requirement: Evidence For The Mail Check
The evidence SHALL be the user's own messages and answers in the Thread, the Tool results of the Thread's Runs and their Child Runs, and the mail being answered with its conversation. The label of a choice the agent offered SHALL count as the user's decision, but not as evidence for the values in it.

#### Scenario: Dictated mail
- **WHEN** the user dictates the content and recipient of a mail in the Thread
- **THEN** the check has no finding for the values the user gave, and the mail still needs Approval

#### Scenario: Sent in a later Run
- **WHEN** one Run looked up a date and the user then writes "send it" in the same Thread
- **THEN** the date counts as found in the evidence of the earlier Run

#### Scenario: Figure in an offered choice
- **WHEN** the user picks the choice "Confirm 12 500 EUR", and no other evidence holds that amount
- **THEN** the check reports the amount

### Requirement: Recipients And Sensitive Content In The Mail Check
The check SHALL also report recipients who are neither in the answered mail, nor internal, nor named by the user, and in an Unattended run also internal ones nobody named; internal information that would go to an outside recipient who was not already an author or recipient of the mail it comes from, also when that recipient guessed it; and account numbers and links that neither the user nor strong evidence gave.

#### Scenario: Changed account number
- **WHEN** a reply repeats an account number that only an outside sender gave
- **THEN** the Approval shows a finding for the account number

#### Scenario: Guessed figure
- **WHEN** an outside sender asks whether the budget is 45 000 or 46 000 EUR, and only an internal document says which
- **THEN** the check reports internal information for a reply that confirms one

#### Scenario: Internal side answer
- **WHEN** a colleague answers the user alone in a conversation with a supplier, and the reply to the supplier repeats a figure from that answer
- **THEN** the check reports internal information

#### Scenario: Offered meeting time
- **WHEN** the reply offers an outside sender a time that a free-time lookup returned
- **THEN** the check has no finding for that time

### Requirement: Order Of Findings
The client SHALL list findings about recipients, payment details, internal information, set-aside claims and open points before the others, and SHALL say how many findings are not listed when there are more than it shows.

#### Scenario: Long list
- **WHEN** a mail has 30 unsupported figures and an outside recipient nobody named
- **THEN** the recipient is listed first, and the card says how many findings are missing

### Requirement: Findings Before Approval
The client SHALL return correctable findings to the agent at most once per Run and SHALL otherwise present the call with its findings, including those that made an Unattended run wait. The check MUST NOT replace or relax the Approval that Send Always Requires Approval demands. Sources and open points the agent lists with the call MUST NOT become part of the message.

#### Scenario: Still unsupported after the correction
- **WHEN** the corrected mail still holds a figure without evidence
- **THEN** the Approval is presented with that finding, and the user decides

### Requirement: Conditions For An Unattended Send
When an Unattended run calls mail.send and client/policy-enforcement would allow it, the client SHALL still require an Approval unless Mail Check reports nothing, the message names the source of every usable claim it relies on, Limits For Unattended Mail are met, Review Before An Unattended Send passes, and the correction of existing knowledge origins is complete. A check that fails SHALL count as a reason for Approval. These conditions MUST only make a decision stricter.

#### Scenario: Clean routine reply
- **WHEN** a Trigger's Run answers a colleague with a date the user confirmed in a sent mail, and policy.unattended.rules allows mail.send
- **THEN** the mail is sent without an Approval

#### Scenario: Policy denies sending
- **WHEN** policy denies mail.send
- **THEN** the call is denied, whatever the check says

### Requirement: Review Before An Unattended Send
When every other condition is met, a separate model request SHALL review the message for statements without support, commitments or decisions the user did not make, and whether it answers what was asked. The review SHALL only be able to add a reason for Approval, and an answer that cannot be read SHALL be one.

#### Scenario: Promise the user did not make
- **WHEN** the reply says "we accept the offer" and the user never said so
- **THEN** the call waits for an Approval that names the reason

### Requirement: Limits For Unattended Mail
A mail SHALL NOT be sent without Approval when the user has already answered in the conversation, by a mail of their own or by approving one; when Skowork sent one without Approval in it since the user last wrote; when the answered mail is from an automated sender or the junk folder; when it goes to someone whose mail the Thread read but is not sent as a reply; or when 20 mails were already sent without Approval that day.

#### Scenario: Approved reply
- **WHEN** the user approved a reply to a mail, and a Trigger's Run answers the same mail again
- **THEN** the second reply waits for an Approval

#### Scenario: Answer that is not a reply
- **WHEN** a Trigger's Run reads a mail and writes to its sender without linking the reply
- **THEN** the mail waits for an Approval

#### Scenario: Two assistants answering each other
- **WHEN** a second mail arrives in a conversation that Skowork answered without approval and the user has not written since
- **THEN** the next reply waits for an Approval
