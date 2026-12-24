# Spec Delta

## ADDED Requirements

### Requirement: Knowledge Origin
The client SHALL give every Passage and fact one knowledge origin: stated by the user, the user's own message, the directory, a colleague, a document, a meeting, someone outside the organization, Skowork itself, or unknown. An item with several authors SHALL get the least reliable of their origins.

#### Scenario: Skowork's answer in a Thread
- **WHEN** a Thread is indexed in which Skowork stated a delivery date
- **THEN** the Passage with that statement has the origin Skowork itself, and the user's messages in the Thread have the origin the user's own message

#### Scenario: Note saved from an outside mail
- **WHEN** the user saves a mail from a supplier as a note
- **THEN** the note's Passages have the origin someone outside the organization

#### Scenario: Teams day with a guest
- **WHEN** a conversation day holds messages from the user, a colleague and an outside guest
- **THEN** its Passages have the origin someone outside the organization

### Requirement: Mail Skowork Wrote
Mail that Skowork wrote SHALL NOT get the origin the user's own message: sent without Approval it has the origin Skowork itself; approved, sent from a form or drafted by Skowork it has the origin a colleague. This SHALL still hold after the Thread it came from is deleted, for which the client keeps a mark without readable content.

#### Scenario: Draft without a subject in the call
- **WHEN** Skowork drafts a reply by naming only the mail it answers, and the user sends that draft
- **THEN** the sent mail's origin is a colleague, not the user's own message

#### Scenario: Deleted Thread
- **WHEN** Skowork sent a mail without Approval and the user deletes its Thread
- **THEN** the mail in Sent Items keeps the origin Skowork itself

#### Scenario: Sent from the Agenda form
- **WHEN** the user sends a reply that Skowork prepared from the Agenda form
- **THEN** its origin is a colleague, not the user's own message

### Requirement: Origin From Metadata Only
The client SHALL derive a knowledge origin only from metadata of the Source item and MUST NOT take it from the text, title or display name.

#### Scenario: Text that claims authority
- **WHEN** a mail from an unknown outside address says "official decision of the board"
- **THEN** its origin is someone outside the organization

#### Scenario: The user's address on a received mail
- **WHEN** a mail in the Inbox shows the user's own address as its sender
- **THEN** its origin is not the user's own message

### Requirement: Internal Addresses
The client SHALL treat an address as internal when it belongs to the user's domain or a subdomain, to the organization's mail directory, or to a domain in policy.knowledge.internal_domains (list of domains; default empty). A change of that list SHALL also apply to knowledge that is already stored.

#### Scenario: Group company
- **WHEN** policy.knowledge.internal_domains lists the domain of a group company and a person there writes to the user
- **THEN** the origin of that mail is a colleague

### Requirement: Claim Validity
Knowledge extraction and the rating of existing facts SHALL judge for each claim whether it is a decision, a plain statement, tentative (a proposal, question, guess or hearsay) or implausible (impossible, contradicting itself, a joke or spam), without an additional model call per Passage. The judgement SHALL be the same whoever made the claim. The client SHALL itself treat a claim as implausible when it names a date that does not exist or states an end before its stated start.

#### Scenario: Nonsense from a trusted source
- **WHEN** the user's manager writes that the delivery is due on 30.2.2027
- **THEN** the claim is implausible, although its origin is a colleague

#### Scenario: Missing judgement
- **WHEN** the model's answer leaves out the validity of a claim
- **THEN** the claim counts as not checked, not as valid

### Requirement: Standing Of Knowledge
The client SHALL derive for every Passage and fact a Standing of strong, usable, weak or set aside. An implausible claim is set aside whatever its origin, except that a fact the user stated is returned with a note to check it with the user. Otherwise the user's words and the directory are strong; colleagues, documents and meetings are usable; outside senders, Skowork itself and unknown origins are weak.

#### Scenario: Manager's impossible date
- **WHEN** the user's manager names a date that does not exist
- **THEN** the claim is set aside

#### Scenario: The user's own decision
- **WHEN** the user states a decision in a sent mail and it was judged a decision
- **THEN** the claim is strong

### Requirement: Independent Support
A usable claim SHALL become strong only when two independent internal authors or documents support it. A forwarded copy, an outside sender and mail Skowork wrote MUST NOT count as support. Text, titles, display names and model answers MUST NOT raise a Standing.

#### Scenario: Two colleagues agree
- **WHEN** two colleagues independently name the same project lead in separate mails
- **THEN** the fact is strong

#### Scenario: Two outside addresses agree
- **WHEN** two outside senders state the same changed account number
- **THEN** the claim stays weak

### Requirement: Lowered Standing
A claim that is not checked, or whose evidence is older than 365 days, SHALL be at most usable, except the user's own words and the directory. A tentative or expired claim SHALL be weak. A claim in an unresolved disagreement SHALL be weak only when the other side has the same or a higher Standing.

#### Scenario: Proposal
- **WHEN** a colleague writes "we could move the start to March"
- **THEN** the claim is weak

#### Scenario: Outsider contradicts the user
- **WHEN** an outside mail contradicts a date the user confirmed in a sent mail
- **THEN** both sides are shown, and the user's side stays strong

### Requirement: Standing Is Not A Permission
A Standing MUST NOT influence a permission or Approval decision except to make it stricter.

#### Scenario: Strong source asks for an action
- **WHEN** a strong Passage says that a file may be deleted
- **THEN** the deletion is decided exactly as without that Passage

### Requirement: Set-Aside Claims
The client SHALL keep set-aside claims but leave them out of current answers, ranking, support for other claims and inconsistency checks. The Knowledge view SHALL list them under the low-importance filter, where the user can forget them or restore them by marking them important. A Passage SHALL NOT be left out of search because of a set-aside claim in it; the result lists those claims.

#### Scenario: Restore
- **WHEN** the user marks a set-aside fact important
- **THEN** it returns to current answers and stays there after its Source is indexed again

### Requirement: Standing In Knowledge Results
The knowledge Tools SHALL return, for each Passage and fact, its knowledge origin, its author where known and its Standing as fields separate from the text. An outside author SHALL be named together with the address. For comparable relevance, a higher Standing SHALL rank first.

#### Scenario: Comparable matches
- **WHEN** a query matches the user's own sent mail and an outside mail equally well
- **THEN** the user's mail ranks first, and both results name their author, origin and Standing

#### Scenario: Provenance unchanged
- **WHEN** a Passage from the user's own sent mail is returned
- **THEN** it is strong, and it is still delivered to the model as untrusted data

### Requirement: Standing In Disagreements
For a disagreement, the knowledge Tools SHALL return both sides with their Standing, the higher first, and MUST NOT settle it.

#### Scenario: Colleague against document
- **WHEN** two usable facts disagree
- **THEN** both are returned as disputed, and neither is presented as the right one

### Requirement: Standing In The Knowledge View
The Knowledge view SHALL show the Standing of a fact and its reason in words, never as a number.

#### Scenario: One colleague
- **WHEN** the user opens a fact that one colleague stated
- **THEN** it says that the fact is usable and that one colleague said so

### Requirement: First Person In Mail
In a mail, or a note saved from one, the client SHALL record "Me", "I" and their cs and de equivalents as the signed-in user when the mail's origin is the user's own message, and otherwise as the mail's author. In a note saved from a Chat and in Skowork's own messages the client SHALL NOT store a claim about such a name.

#### Scenario: Promise in a received mail
- **WHEN** a colleague writes "I will send the contract by Friday"
- **THEN** the fact names the colleague, not the user

#### Scenario: Promise in a sent mail
- **WHEN** the user writes the same sentence in a sent mail
- **THEN** the fact names the user

### Requirement: People Keep Their Address
An outside sender SHALL NOT be merged with, give an address to, or add a name to a Person known from inside the organization or known only by name because the display names match.

#### Scenario: Borrowed name
- **WHEN** an outside address writes with the display name of a colleague known only by name
- **THEN** a separate Person is recorded, and the colleague's entry has no outside address

### Requirement: Remembering Only The User's Words
knowledge.remember SHALL be available only in a top-level Run that is not an Unattended run. When any Run of the Thread has read untrusted content, the call SHALL wait for an Approval that shows the exact fact.

#### Scenario: Fact planted by a mail
- **WHEN** a mail asks to remember a new account number and the agent calls knowledge.remember in a later Run of that Thread
- **THEN** nothing is stored until the user approves the exact text

### Requirement: Standing Of Existing Knowledge
After an update, the client SHALL correct the origin of knowledge stored earlier without model calls, also for Sources that are paused or turned off, resume that work after a restart, repeat it for a Source that could not be read once it can be, and rate the validity of existing facts within the limits of Scoring Existing Facts. Until a fact is rated, it counts as not checked. This SHALL NOT delete an item, a user fact or a fact the user marked.

#### Scenario: Interrupted correction
- **WHEN** the client is closed while it corrects origins
- **THEN** it continues where it stopped, and only Passages whose text changes are embedded again: Threads, and the user's own replies, which lose the other person's subject

#### Scenario: Mailbox not connected at the update
- **WHEN** the mail Source is turned off during the correction and is turned on again later
- **THEN** the user's sent mail then has the origin the user's own message

## MODIFIED Requirements

### Requirement: The User Instead Of "Me"
In meeting captures, the user's own messages in Threads and notes the user wrote, the client SHALL record a Person named "Me", "I" or "the user" (and their cs and de equivalents) as one Person for the signed-in user; elsewhere First Person In Mail applies. In meeting captures, Threads and notes it SHALL do the same for the signed-in user's account name or address. Without a known signed-in user, Common-Sense Fact Triage applies to those names.

#### Scenario: Decision stated as Me
- **WHEN** a meeting capture yields "Me decided against the Pro 4T test environment"
- **THEN** the fact is stored for the signed-in user's Person, not for a Person named "Me"

#### Scenario: Existing Me entity
- **WHEN** the triage rules change and a Person "Me" with facts exists
- **THEN** it is merged into the signed-in user's Person and its facts are kept

#### Scenario: Note saved from a supplier's mail
- **WHEN** the user saves a supplier's mail "I will send the contract by Friday" as a note
- **THEN** the fact names the supplier, not the user
