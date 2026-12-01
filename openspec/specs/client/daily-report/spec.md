# client/daily-report Specification

## Purpose

Tells the user once each working day what they should know: today's meetings, what arrived that matters, and what they have to act on.

## Requirements

### Requirement: Daily Report Presentation
The Daily report SHALL be presented with the daily_report Content template (client/work-inbox Content Templates): today's events as a timeline, what the user should know grouped by topic with Citations, and Agenda and triage items as task lists with due dates and links to their Threads, each section only when it has content. A triage item SHALL show its reason as the task's detail, and a task's due date SHALL hold only the date.

#### Scenario: Morning report
- **WHEN** the Daily report runs on a day with two meetings and one overdue Agenda item
- **THEN** the Thread shows a timeline with the two meetings and a task list with the overdue item marked overdue

#### Scenario: Triage item with its reason
- **WHEN** the Daily report lists a triage item for information with the reason why it matters
- **THEN** the task shows the reason under its title and the date as its due date, and the report is shown with its template, not as JSON
