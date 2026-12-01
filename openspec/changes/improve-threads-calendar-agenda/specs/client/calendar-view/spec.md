# Spec Delta

## ADDED Requirements

### Requirement: Calendar Time Grid
The day and work-week modes of the Calendar page SHALL show a time grid: one column per day under its date, an hour scale beside the columns, and each timed event as a block placed at its start time and sized by its length. Overlapping events SHALL be placed side by side within their day, and all-day events in a band above the grid. The grid SHALL cover the working hours (08:00 to 18:00), extended by whole hours to fit all shown events. The 14-day agenda list mode stays a list.

#### Scenario: One-hour and half-hour meetings
- **WHEN** Friday holds a meeting from 13:00 to 14:20 and one from 14:00 to 15:00
- **THEN** the work week shows both in Friday's column, the first block about 1.3 times the height of an hour, the second starting at the 14:00 line, and the two side by side because they overlap

#### Scenario: All-day event
- **WHEN** Monday holds an all-day event
- **THEN** it is shown in the band above Monday's column and not in the hour grid

#### Scenario: Today
- **WHEN** the shown days include today
- **THEN** today's column is marked and shows a line at the current time

#### Scenario: Early meeting
- **WHEN** the work week holds a meeting from 07:30 to 08:00
- **THEN** the grid starts at 07:00

#### Scenario: Block content
- **WHEN** the user looks at a block or chooses it
- **THEN** it shows the start time and the subject as far as its size allows, keeps the privacy of Calendar Privacy, and opens the event's details when chosen

#### Scenario: Screen reader
- **WHEN** a screen reader reads a block
- **THEN** its UI Automation name includes its day, time and subject
