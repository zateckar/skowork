# Proposal

## Why

The user wants Skowork to write emails and answer them on its own (2026-12-24). A mail in the user's name is only as good as the knowledge behind it, and today Skowork cannot tell good knowledge from bad:

- Search and ranking do not consider who said something. A stranger's claim, a colleague's answer and the user's own decision look the same to the agent, and no knowledge Tool returns the author.
- Nothing checks whether a claim makes sense. "Delivery on 30 February" from the user's manager is stored like any fact.
- Some origins are recorded wrongly. Skowork's own answers in Threads, notes saved from other people's mail, and a whole day of a Teams chat can count as the user's words. The extraction instruction says the author of every passage is the user, also for received mail.
- An outside sender who uses a colleague's display name can become that colleague's entry in knowledge, with the outsider's address.
- Nothing compares a mail Skowork wrote with what it read before the user approves it, or before a Trigger sends it without approval.

## What Changes

- **Knowledge origin.** Every Passage and fact gets an origin derived from metadata only: the user's statement, the user's own message, the directory, a colleague, a document, a meeting, someone outside, Skowork itself, or unknown.
- **Validity.** The existing extraction and rating requests also judge whether a claim makes sense in itself, the same whoever made it. The client finds impossible dates itself.
- **Standing.** Origin and validity together give one word: strong, usable, weak or set aside. Nonsense is set aside even when the user or a manager wrote it. Text can never raise its own standing. The user can restore a set-aside fact.
- **Use by the agent.** Knowledge, mail and Teams results carry origin, author and standing. One constant instruction tells every Run how to use them.
- **Mail check.** Before a mail is approved or sent, the client compares its dates, figures, links, addresses, sources and recipients with what the Run actually read. Findings are shown on the Approval card and above Send in the Agenda.
- **Unattended sending.** Where policy.unattended.rules already allows mail.send, a mail goes out without approval only when the check has no finding, a second model review agrees, and the limits are met. Otherwise it waits for approval.
- **Replies without a question.** When a mail needs an answer but no decision from the user, triage writes the reply directly, so the user gets one ready Approval card. A new setting, off by default, lets such replies go out without a card where the administrator also allows it. The Daily report lists every mail sent that way.
- **Corrections.** Threads are split by speaker, saved notes keep their source's origin, "I" in a mail is its sender, an outsider cannot take over a colleague's entry, and knowledge.remember needs approval once the Thread has read outside content.

## Capabilities

### New Capabilities

None.

### Modified Capabilities

- `client/knowledge-graph`: Knowledge Origin, Claim Validity, Standing Of Knowledge, Set-Aside Claims, Standing In Knowledge Results, First Person In Mail, People Keep Their Address, Remembering Only The User's Words, Standing Of Existing Knowledge (added). It owns policy.knowledge.internal_domains.
- `client/agent-runtime`: Evidence Use Instructions (added).
- `client/mail-calendar`: Origin In Mail Results, Mail Check, Conditions For An Unattended Send (added).
- `client/event-triage`: Replies Without A Question, Sending Routine Replies, Sender Origin In Triage (added); Automatic Preparation Of Action Items and Response From The User's Decision (modified).
- `client/agenda`: Evidence In Prepared Drafts (added).
- `client/daily-report`: Origins In The Daily Report, Mail Sent Without Approval (added).
- `client/work-inbox`: Mail Check On The Approval Card (added).

## Impact

- Roadmap position 68 [Knowledge, Productivity] (67 is taken by add-app-specifications).
- Depends on add-knowledge-salience, add-common-sense-knowledge-triage, improve-skowork-and-knowledge-control, add-mail-calendar, add-local-outlook-and-teams, add-policy-and-sandbox, improve-triage-results and improve-item-preparation. It must be archived after them.
- It reverses, at the user's request, the scope notes that excluded automatic outgoing mail in improve-proactive-durable-work and add-agenda. Send Always Requires Approval and its single exception do not change.
- Knowledge database schema 16. No main-database migration.
- Existing Triggers that send mail unattended will wait for approval when the mail check has a finding.

**Out of scope:** sending Teams or Chat messages automatically; settling disagreements automatically; checking whether a sender's address is authentic; standing as a condition for Publication; limits on what read-risk Tools can transmit.
