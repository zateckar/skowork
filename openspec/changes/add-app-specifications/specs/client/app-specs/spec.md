## ADDED Requirements

### Requirement: App Availability
The client SHALL offer Apps while policy.app_specs.mode is on; policy.app_specs.mode takes off or on, default on. While it is off, the Apps view is not in the navigation, its route shows that Apps are turned off by the organization, and the specs.* tools are not offered. Stored Apps are kept and return when the mode is on again.

#### Scenario: Turned off
- **WHEN** the Policy bundle sets policy.app_specs.mode to off
- **THEN** the navigation has no Apps entry, the agent is not offered any specs.* tool, and the user's Apps are still there after the mode returns to on

### Requirement: App Creation
The client SHALL create an App from a name of 1 to 80 characters, a description of at most 300 characters, an optional GitHub repository written owner/name, and three answers: how far it reaches (team, company or external), whether it holds anything about identifiable people, and whether it touches money, safety or records someone must legally keep. An unanswered question takes the cautious answer: company, personal data yes, critical no. Creating an App snapshots the Chapter template into it, creates the App's Thread, and starts the first Run there on the first applicable Chapter.

#### Scenario: New App
- **WHEN** the user creates the App "Parking spaces" for owner/name skoda/parking, reach team, no personal data, not critical
- **THEN** the App is listed in the Apps view, its page opens, its Thread exists, and the agent asks its first question about the Overview Chapter

#### Scenario: Repository written wrong
- **WHEN** the user types "https://github.com/skoda/parking" as the repository
- **THEN** the client stores skoda/parking, and a repository that is not two parts of letters, digits, dots, underscores or hyphens is refused with a message next to the field

### Requirement: Chapter Template
The client SHALL hold one built-in Chapter template of twelve Chapters in this order: Overview, Users and roles, What the application does, Information held, Data classification, Authentication, Authorization, Security, Integration, Licences and third-party components, Telemetry and monitoring, Running the application. Each Chapter has a key, a title, a one-sentence goal shown to the user, a purpose, the questions worth asking, the criteria that decide when it is finished, and the conditions under which it applies. An App keeps the Chapters it was created with when a later client version changes the template.

#### Scenario: Template changed by an update
- **WHEN** a later client version rewords a question of the Security Chapter
- **THEN** an App created earlier keeps its own questions, and an App created after the update gets the new ones

### Requirement: Chapter Applicability
A Chapter SHALL apply when any of its conditions holds: always, personal data, beyond the team (reach company or external), external, or critical. Data classification applies with personal data or critical; Authorization applies beyond the team, with personal data or critical; Telemetry and monitoring applies beyond the team or critical; every other Chapter always applies. A Chapter that does not apply is set aside, never deleted: it is listed as set aside with the reason, the user can include it or set aside any other Chapter, and a set-aside Chapter is left out of progress, caveats, exports and issues.

#### Scenario: Small team tool
- **WHEN** an App is created with reach team, no personal data and not critical
- **THEN** Data classification, Authorization and Telemetry and monitoring are listed as set aside with "does not apply to a team tool without personal data", and the progress counts nine Chapters

#### Scenario: User includes a set-aside Chapter
- **WHEN** the user chooses Include on the set-aside Authorization Chapter
- **THEN** it applies from then on, and the progress counts it

### Requirement: App Thread
Each App SHALL have exactly one Thread, whose origin links to the App's page. The client starts its Runs with a preamble that names the App and tells the agent to use the specs.* tools. The specs.* tools act only on the App of the Thread their Run belongs to, and fail in any other Thread with a message that they work only in an App's Thread. Deleting the App's Thread does not delete the App; the next Discuss creates a new Thread for it.

#### Scenario: Tool used elsewhere
- **WHEN** a Run in an ordinary Thread calls specs.write_chapter
- **THEN** the call fails with the message that specs tools work only in an App's Thread, and no App changes

### Requirement: Discussing A Chapter
A Chapter SHALL be opened deliberately: Discuss on a Chapter sends a message into the App's Thread that names that Chapter, and the agent then asks only about it. While a Run of the App's Thread is active, Discuss queues the message behind it. The Chapter discussed last is the App's open Chapter, which the App page selects when it opens.

#### Scenario: Moving to the next Chapter
- **WHEN** the Overview Chapter becomes complete
- **THEN** the App page offers "Discuss Users and roles" next, and nothing about the next Chapter is asked until the user chooses it

### Requirement: Interview Guidance
specs.read SHALL return the whole App: every Chapter with its state, text, App requirements, App decisions and open questions, and, for the open Chapter, its goal, purpose, questions and criteria together with the interviewing rules: ask one question at a time in plain language about the user's work and never about technology; stay inside the open Chapter; offer at most four answers through ask_user only when a small set of sensible answers exists, with typing always possible; when the user says "you decide", choose a sensible default and record it as an App decision of the assistant; never show `SHALL`, `WHEN`, `THEN` or requirement references in a message; and when the criteria are met, say so in one sentence without suggesting another Chapter.

#### Scenario: Agent starts a turn
- **WHEN** the agent calls specs.read in the App's Thread
- **THEN** the result holds the open Chapter's questions and criteria and the interviewing rules, and every other Chapter's text and requirements, so the agent can see what was settled elsewhere

### Requirement: Writing A Chapter
specs.write_chapter SHALL replace or extend a Chapter's text, given the Chapter key, Markdown text, an append flag, and a done flag the agent sets when it believes the criteria are met. The client refuses text for a set-aside Chapter. Text is stored as Markdown and shown rendered as text, never as active markup. A chapter's text longer than one call allows is written in parts with the append flag (client/agent-runtime Tool Call Size Instructions).

#### Scenario: Long Chapter written in parts
- **WHEN** the agent writes the first half of What the application does and then appends the second half
- **THEN** the Chapter holds both parts in order

### Requirement: Chapter Sections
What the application does SHALL accept sections: the agent creates, renames or removes a section with specs.write_chapter by giving the parent key and a section key and title. A section is one level deep, has its own text, App requirements, decisions and questions, is numbered within its parent, and is its own capability in exports. Removing a section MUST NOT destroy written work: its text is appended to the parent under the section's title and its App requirements, decisions and questions move to the parent.

#### Scenario: Section removed
- **WHEN** the agent removes the section "Booking" that holds text and two App requirements
- **THEN** the text appears at the end of What the application does under the heading Booking, and both App requirements now belong to What the application does

### Requirement: App Requirements
specs.set_requirement SHALL add or change an App requirement of a Chapter, given a title, a statement that contains SHALL or MUST, at least one scenario with a WHEN and a THEN, a scope of in or out, and whether it describes existing behaviour or new work. The client MUST refuse a requirement without SHALL or MUST, without a scenario, or with a scenario missing its WHEN or THEN, with a message that says what is missing. The client assigns each App requirement a reference R-<n> that is never reused within the App; specs.remove_requirement removes one by reference. A requirement scoped out is shown and exported only as something not to build.

#### Scenario: Requirement without a scenario
- **WHEN** the agent calls specs.set_requirement with the statement "The system SHALL send a reminder" and no scenario
- **THEN** the call fails with "a requirement needs at least one scenario with WHEN and THEN", and nothing is stored

#### Scenario: References are not reused
- **WHEN** R-3 is removed and a new requirement is added
- **THEN** the new requirement is R-<highest so far + 1>, not R-3

### Requirement: Notation Is Stored, Not Shown
The App page SHALL show App requirements as plain sentences: the statement with SHALL and MUST shown as "must", MUST NOT and SHALL NOT as "must not", and each scenario as "When …, then …". The stored text, exports and issues keep the original notation.

#### Scenario: Requirement on the App page
- **WHEN** a requirement reads "The system SHALL release a space at 10:00" with the scenario WHEN nobody checked in, THEN the space is free
- **THEN** the page shows "The system must release a space at 10:00" and "When nobody checked in, then the space is free"

### Requirement: App Decisions
specs.record_decision SHALL record an App decision of a Chapter: the question, the choice, why, and who made it, the user or the assistant; when it is unclear who made it, it is the assistant's. An assistant decision stays proposed until the user confirms it on the App page, one at a time or all proposed decisions of a Chapter together. Choosing Wrong on a decision removes it, adds its question as an open question of the Chapter, and sends a message into the App's Thread that names the decision, so the agent asks again.

#### Scenario: User says "you decide"
- **WHEN** the user answers "you decide" about how long a booking is kept and the agent picks 90 days
- **THEN** the App page shows the decision as proposed by the assistant with its reason, until the user confirms it

#### Scenario: Assumption is wrong
- **WHEN** the user chooses Wrong on the proposed decision "Bookings are kept 90 days"
- **THEN** the decision is gone, "How long are bookings kept?" is an open question of the Chapter, and the agent asks about it in the App's Thread

### Requirement: Open Questions
specs.set_question SHALL add an open question to a Chapter or resolve one by its id. Open questions are shown on the App page with their Chapter.

#### Scenario: Question resolved
- **WHEN** the user answers an open question and the agent resolves it
- **THEN** it no longer appears among the Chapter's open questions

### Requirement: Chapter Progress
The client SHALL decide each applicable Chapter's state itself: not started without text; complete only when it has text, the agent's last write set done, it has no open question and no proposed App decision; otherwise in progress. A section counts toward its parent, which is complete only when it and every section are complete. The App page and the Apps view show complete Chapters out of applicable Chapters.

#### Scenario: Agent claims done with a question open
- **WHEN** the agent writes Users and roles with done set while the Chapter has an open question
- **THEN** the Chapter stays in progress, and specs.write_chapter answers that it stays in progress until its open question is resolved

### Requirement: Draft Every Chapter
While no Chapter of the App is complete, the App page SHALL offer Draft all, which sends a message into the App's Thread asking the agent to write every applicable Chapter at once from the name, description and answers, recording every choice it makes as an App decision of the assistant. The Chapters drafted this way stay in progress until their decisions are confirmed.

#### Scenario: Draft all
- **WHEN** the user chooses Draft all on a new App
- **THEN** the agent writes every applicable Chapter, each with proposed App decisions, and no Chapter is complete until the user confirms them

### Requirement: Draft Spec Change
The client SHALL keep the App's working document and a snapshot taken at each submission. The draft Spec change is the difference between the two: App requirements added, changed and removed, with the Chapters whose text changed. A requirement whose scope moved from in to out counts as removed, and from out to in as added. The App page shows the draft as a sentence, for example "3 requirements added, 1 changed, 1 removed; text of 2 chapters changed", with a list of the requirements, and says when there is nothing to submit.

#### Scenario: Change after a submission
- **WHEN** after the first submission the agent changes R-2 and adds R-14
- **THEN** the draft reads "1 requirement added, 1 changed", and lists R-14 and R-2

### Requirement: Spec Change Proposal
specs.set_proposal SHALL set the draft Spec change's title (at most 100 characters), why (at most 2,000 characters), and optional extra tasks (at most 30 of at most 200 characters each). The Submit dialog shows these for the user to edit, with a title from the delta when none was set.

#### Scenario: Proposal written by the agent
- **WHEN** the agent sets the title "Release unused spaces" and the why
- **THEN** the Submit dialog shows both, and the user can edit them before confirming

### Requirement: Spec Change Tasks
The client SHALL derive the tasks of a Spec change from its delta: one task "Implement R-<n> <title>" per added or changed requirement in scope, one task "Remove R-<n> <title>" per removed requirement, then "Check every scenario of this change", followed by the extra tasks of the proposal.

#### Scenario: Tasks of a change
- **WHEN** a Spec change adds R-14 and removes R-5
- **THEN** its tasks are "Implement R-14 …", "Remove R-5 …" and "Check every scenario of this change", in that order

### Requirement: Caveats
The client SHALL compute caveats deterministically, without a model call: applicable Chapters without text, open questions, proposed App decisions, and sections without text. Caveats are shown in the Submit dialog, written at the top of the issue and of exports, and never prevent a submission.

#### Scenario: Submitting with gaps
- **WHEN** the user submits while Security has an open question
- **THEN** the issue is created, and its first section lists that question under the caveats

### Requirement: Spec Change Submission
Submit SHALL create one GitHub issue for the draft Spec change in the App's repository, through the API connector named by policy.app_specs.connector (default github) and its operation issues-create. policy.app_specs.connector takes a Connector id. The Submit dialog shows the repository, the issue title "[Spec] <App name>: <title>", the delta, the tasks, the caveats and the issue text. The call is decided by client/policy-enforcement as a call of the user with the App as origin; an approve decision is met by the user's confirmation in the dialog, and a deny refuses with its reason. Submit is unavailable, with the reason, while the draft is empty, the App has no repository, the Connector or its operation is not offered, or a Run of the App's Thread is active. On success the client stores the Spec change with its number (1, 2, …), title, delta, tasks, issue number and link, and the working document becomes the new snapshot. On failure nothing is stored and the reason is shown in the user's words; when the outcome is unknown, the dialog says that an issue may have been created and links to the repository's issues.

#### Scenario: First submission
- **WHEN** the user confirms Submit for "Parking spaces" with skoda/parking and a ready github Connector
- **THEN** issue #12 is created in skoda/parking, the App page lists Spec change 1 as Open with a link to #12, and the draft says there is nothing to submit

#### Scenario: Token missing
- **WHEN** the github Connector waits for the user's personal access token
- **THEN** Submit is unavailable with "Add your GitHub token on the Connectors page" and a link to that page

#### Scenario: Conversation running
- **WHEN** a Run of the App's Thread is running
- **THEN** Submit is unavailable until it ends, because the document may still change

### Requirement: Issue Content
The issue body SHALL be the Spec change in OpenSpec form, in this order: the caveats; the proposal with Why, What Changes and the capabilities it touches; the tasks as a checklist; and per capability a delta spec with ADDED, MODIFIED and REMOVED Requirements, each requirement as "### Requirement: <title>" with its statement and its scenarios as "#### Scenario:" with WHEN and THEN lines. A capability is a Chapter or section, named by its key. Requirements scoped out appear only in a section "Not to build". When the body stays under 60,000 characters, the whole specification after the change follows in a collapsed section. A body that would exceed 65,000 characters is split: the issue holds the first part and says how many parts follow, and each further part is added as an issue comment through the operation issues-create-comment, in order.

#### Scenario: Large first submission
- **WHEN** the first Spec change of an App with 140 requirements renders to 150,000 characters
- **THEN** the issue holds caveats, proposal, tasks and the first capabilities' deltas with "Part 1 of 3", and two comments hold the rest in order

### Requirement: Issue Tracking
The client SHALL read the issue of each Spec change that is not Done or Not planned with the operation issues-get, when the App's page opens (at most once per 5 minutes per App) and every 30 minutes while connected. It shows the status: Open; In progress when the issue has an assignee; Done when it is closed as completed; Not planned when it is closed for another reason; Reopened when it was closed and is open again. A Done or Not planned Spec change is read again when the user chooses Refresh. Text read from GitHub is untrusted content (client/policy-enforcement).

#### Scenario: Developer takes the issue
- **WHEN** a developer assigns issue #12 to themself
- **THEN** after the next check Spec change 1 shows In progress with the assignee's login

#### Scenario: Closed as completed
- **WHEN** issue #12 is closed as completed
- **THEN** Spec change 1 shows Done with the date, and its requirements are shown as built

### Requirement: Issue Notifications
A status change found by Issue Tracking SHALL be notified once with the App name, the Spec change and the new status, opening the App's page. New comments on the issue, read with the operation issues-list-comments, are listed under the Spec change with author, date and text shown as plain text, and the count of comments the user has not seen is shown on the App in the Apps view. Discuss on a comment sends it into the App's Thread as untrusted content with the issue as its source.

#### Scenario: Developer asks a question
- **WHEN** a developer comments "Does a manager see all bookings?" on issue #12
- **THEN** the Apps view shows one new comment on Parking spaces, the App page lists it under Spec change 1, and Discuss starts the agent on it in the App's Thread

### Requirement: Built And Waiting Requirements
The App page SHALL mark each App requirement in scope with its build state: built when the last Spec change that added or changed it is Done; waiting when that Spec change is submitted and not Done; not planned when it is Not planned; and unsubmitted when it changed after the last submission.

#### Scenario: Change not planned
- **WHEN** issue #13 of Spec change 2 is closed as not planned
- **THEN** the requirements Spec change 2 added are marked not planned, stay in the document, and the user can discuss or remove them

### Requirement: Specification Export
The App page SHALL export the specification as an OpenSpec folder the user picks, holding openspec/project.md with the App's name, description, answers, Overview text and caveats, openspec/specs/<capability>/spec.md per applicable Chapter and section with its text as Purpose and its requirements in scope, and openspec/changes/spec-change-<n>/ with proposal.md, tasks.md and delta specs for every submitted Spec change that is not Done. It SHALL also copy the same content as one Markdown document and say that it was copied. The export is the working document and says so when the draft is not empty.

#### Scenario: Export with unsubmitted changes
- **WHEN** the user exports while the draft has one added requirement
- **THEN** project.md starts by saying that the specification includes changes not yet submitted

### Requirement: Apps View
The client SHALL list Apps in the Apps view with name, description, repository, Chapters complete out of applicable, open questions, the draft Spec change sentence, the latest Spec change's status and new comments, and offer New app. An App opens its page at `#/apps/<id>` with the Chapter index, the selected Chapter's text, App requirements, App decisions and open questions, the Changes section with the draft, Submit and the submitted Spec changes, and a More menu with Edit details, Export, Copy as one document, Open Thread and Delete. Delete asks for confirmation, removes the App and its Spec changes from the client, keeps its Thread, and leaves the GitHub issues untouched.

#### Scenario: Delete
- **WHEN** the user deletes "Parking spaces" and confirms
- **THEN** it is gone from the Apps view, its Thread stays in the Inbox, and issue #12 is not changed

### Requirement: App Storage
Apps, their working documents, snapshots and Spec changes SHALL be stored in the encrypted local database (client/local-storage), and work while disconnected except for Runs, Submit and Issue Tracking, which say they need the connection.

#### Scenario: Offline
- **WHEN** the client is disconnected
- **THEN** the user can read Apps, confirm App decisions and export, and Submit says it needs the connection
