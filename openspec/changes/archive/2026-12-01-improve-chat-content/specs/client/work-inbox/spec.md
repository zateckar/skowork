# Spec Delta

## MODIFIED Requirements

### Requirement: Content Templates
A generated surface MAY name a Content template and a title. The Thread SHALL NOT show a header for them above the content, because the Thread title and the prose summary already name it; the surface's accessible name SHALL include the template's name in the user's interface language and the title. The Content templates are daily_report, meeting_summary, briefing, action_prep and meeting_prep. Their instructions SHALL ask for dates as d.m.yyyy and times as 24-hour HH:MM.

#### Scenario: Daily report header
- **WHEN** the Daily report answer contains a valid surface with template daily_report and title "Tuesday 1 December"
- **THEN** the Thread shows the prose and then the report's first component, with no "Daily report" label and no title heading, and a screen reader names the surface "Daily report, Tuesday 1 December" with its summary

#### Scenario: Dates in templates
- **WHEN** a producer asks for any Content template
- **THEN** its instructions and example write dates like "24.11.2026" and times like "14:30"

### Requirement: Activity Rail
The Activity rail SHALL list the subagent Runs of the open Thread. Each entry shows its Run state as defined by client/agent-runtime (queued, running, interrupted, succeeded, failed or cancelled), its title and its duration. Parallel subagent Runs are grouped, and each transcript is loaded only when the user expands that entry. The rail SHALL open on its own only for a Thread with at least one subagent Run; the user can still open it in any Thread.

#### Scenario: Parallel delegations
- **WHEN** the agent starts three subagents in parallel
- **THEN** the rail shows one group containing three separate entries, each with its own status

#### Scenario: Thread without delegated work
- **WHEN** the user opens a Thread whose Runs started no subagent and has not opened the rail there
- **THEN** the rail is closed, and the toolbar's rail button opens it

### Requirement: Approval Card
For each pending Approval, the feed SHALL show an Approval card. The card offers:
- Approve;
- Edit arguments, then approve;
- Reject;
- Respond instead, where the user's text is used in place of the tool result.

The card also shows the tool, the risk class, the arguments, the agent's stated rationale, the policy reason and the provenance of any untrusted inputs that led to the call.

#### Scenario: Approval with provenance
- **WHEN** the agent requests mail.send after reading a web page
- **THEN** the Approval card shows the agent's rationale and lists that web page as an untrusted input behind the request

#### Scenario: Edit then approve
- **WHEN** the user edits the arguments of a pending call and approves
- **THEN** the Run resumes with the edited arguments, and the feed shows that the arguments were changed by the user

#### Scenario: Mail arguments in mail order
- **WHEN** an Approval card shows mail.send with the arguments body, subject and to
- **THEN** they are listed as To, Subject and Body, in that order

#### Scenario: Policy reason as a sentence
- **WHEN** the policy reason is "untrusted content in context (floor, from policy)"
- **THEN** the card shows "Untrusted content in context", and the rule is in the tooltip

## ADDED Requirements

### Requirement: Generated Surface Rhythm
Generated surfaces SHALL use one vertical rhythm. The prose and the surface below it are 12 DIP apart. Components are 16 DIP apart. A component heading is 6 DIP above its content. The entries of a list are 4 DIP apart, and every one-line entry has the same height, whether or not it has a link.

#### Scenario: Two task lists
- **WHEN** a surface shows a task list without links and then a task list whose items have links
- **THEN** the one-line rows of both lists have the same height and spacing, and both headings have the same space above and below

### Requirement: Linked Task Rows
A task with a link SHALL be a link as a whole row, opened by click, Enter or Space and marked by a chevron, with no separate Open button. A task SHALL show a mark only for its state: warning when overdue, a check when done, a ring when open, and none without a state. A task's detail is shown under its title.

#### Scenario: Open an Agenda item from the report
- **WHEN** the user clicks the row of an item under "To act on" in a Daily report
- **THEN** the Agenda view opens with that item in view and focused

#### Scenario: Entry without a state
- **WHEN** a task list's entries have no state
- **THEN** no ring or other mark is drawn before them

### Requirement: Long Lists In Surfaces
A timeline, tasks or facts component with more than 10 entries SHALL show its first 8 entries and a "Show N more" button that shows the rest in place.

#### Scenario: Many threads need action
- **WHEN** a Daily report lists 45 Threads under "Action required"
- **THEN** 8 are shown with "Show 37 more", and choosing it shows all 45

### Requirement: Readable Generated Tables
A generated table SHALL align its column headers with its cells. It SHALL right-align a column whose cells are all numbers. It SHALL separate its rows with lines, as a Markdown table does. It SHALL offer the filter field only when it has more than 10 rows.

#### Scenario: Short numeric table
- **WHEN** a surface has a three-row table with a column of hours
- **THEN** no filter field is shown, the header labels start where their cells start, and the hours are right-aligned under a right-aligned header

### Requirement: Labelled Charts And Diagrams
A bar or line chart SHALL draw each point's category label and value, and SHALL show the first and last points whole. A diagram SHALL centre its node labels. Charts and diagrams SHALL NOT repeat their points, nodes or edges as visible text under the picture; those stay available to screen readers.

#### Scenario: Bar chart
- **WHEN** a surface shows a bar chart of hours for Atlas, Beta and Gamma
- **THEN** each bar has its project under it and its hours above it, and no list of "Atlas: 24 hours" lines follows the chart

### Requirement: Generated Field Presentation
A single-choice field SHALL be a group of radio buttons. A slider SHALL show a whole-number value without decimals. A text field SHALL NOT repeat its label as a placeholder.

#### Scenario: Period choice
- **WHEN** a surface has a select "Period" with Week and Month
- **THEN** the user sees two radio buttons, exactly one of them chosen

### Requirement: Markdown Layout
Markdown in the Thread feed SHALL space the items of one list 4 DIP apart and separate blocks by 8 DIP. It SHALL draw task-list boxes in the accent colour. It SHALL align table cells as the delimiter row says.

#### Scenario: Right-aligned column
- **WHEN** model output has a table whose delimiter row is `|---|---:|`
- **THEN** the second column's header and cells are right-aligned

### Requirement: Show Details Only When There Are Details
A finished Run SHALL offer Show details only when it has reasoning or at least one tool call. When Show work details is on, its token usage stays visible.

#### Scenario: Plain answer
- **WHEN** a Run answers without reasoning and without tool calls, with Show work details off
- **THEN** no Show details is offered below its answer

### Requirement: Agenda Item Route
The window SHALL open `#/agenda/<item id>` as the Agenda view with that item scrolled into view and focused. A route to an item that no longer exists SHALL open the Agenda view.

#### Scenario: Item removed
- **WHEN** the user opens a link to an Agenda item that was dismissed and removed
- **THEN** the Agenda view opens without an error
