# client/daily-report Specification

## Purpose

Tells the user once each working day what they should know: today's meetings, what arrived that matters, and what they have to act on.

## Requirements

### Requirement: Daily Report Presentation
The Daily report SHALL use the daily_report Content template (client/work-inbox Content Templates). Today's events are a timeline. What the user should know is one section with one point per topic and its Citations. Agenda and triage items are task lists with dates. Each section appears only when it has content. Each Agenda item links to that item, and each triage item to its Thread. A triage item's reason is its detail, and a due date holds only the date.

#### Scenario: Morning report
- **WHEN** the Daily report runs on a day with two meetings and one overdue Agenda item
- **THEN** the Thread shows a timeline with the two meetings and a task list with the overdue item marked overdue

#### Scenario: Triage item with its reason
- **WHEN** the Daily report lists a triage item for information with the reason why it matters
- **THEN** the task shows the reason under its title and the date as its due date, and the report is shown with its template, not as JSON

#### Scenario: Agenda item link
- **WHEN** the report lists an overdue Agenda item under "To act on"
- **THEN** its row links to `#/agenda/<item id>`

### Requirement: Daily Report Language
The Daily report SHALL be written in the window's language, whatever the languages of the mail and messages it summarises. Subjects and names are quoted as they are.

#### Scenario: Czech window, English mail
- **WHEN** the window's language is Czech and most of the day's mail is in English
- **THEN** the report's prose, headings and reasons are in Czech, and the mail subjects stay as written

### Requirement: Daily Report Is One Answer
The Daily report SHALL be one assistant answer. Its instructions SHALL ask the model to write nothing before the report, also when it uses tools first.

#### Scenario: Report after a tool call
- **WHEN** the model reads a mail with mail.read before it writes the report
- **THEN** the instructions it received ask it not to announce that step, and the Thread's answer is the report
