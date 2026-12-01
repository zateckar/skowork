## Why
On 1 December 2026 the user reviewed the first working Daily report and found problems that were plain on screen.
- The "To act on" items could not be clicked.
- Rows of one list were spaced differently from rows of the next.
- The space before and after component headings was uneven.
- The content repeated "Daily report" and the date, which the Thread title already says.

Every chat content type was then rendered offscreen with realistic content: the five Content templates, every generated component, a rich Markdown answer, tool cards, the Run plan, and the Question and Approval cards. Each render was reviewed as the user would see it. The review found the same kinds of problems throughout: clutter, misleading affordances, unreadable charts, inconsistent spacing and missing information (design Context).

## What Changes
- Generated surfaces:
  - They no longer repeat their template name and title above the content.
  - Spacing between the prose, the components, the headings and the rows follows one rhythm.
  - A task row with a link is itself the link, and a task without a state shows no checkbox-like ring.
  - Long lists show their first entries and "Show N more".
- Generated tables:
  - The header lines up with the cells.
  - The filter appears only for long tables.
  - Numeric columns are right-aligned.
- Charts and diagrams:
  - Charts label their bars and points.
  - Charts and diagrams no longer repeat their data as a visible list under the picture; the list stays for screen readers.
- Single-choice fields are radio buttons, not checkboxes.
- Whole numbers on sliders show without ".0".
- A text field does not repeat its label as a placeholder.
- Markdown:
  - Lists are tighter.
  - Task-list boxes use the accent colour.
  - Column alignment from the table syntax is honoured.
- The Thread feed:
  - It offers Show details only when a Run has reasoning or tool calls.
  - The Activity rail opens by itself only when the Thread has delegated work.
- The Approval card:
  - It lists mail arguments in mail order (To, Cc, Subject, Body) with readable names.
  - It states the policy reason as a sentence, with the rule in the tooltip.
- The Daily report:
  - It is written in the window's language.
  - It links each Agenda item to that item.
  - It puts what is worth knowing in one section, one point per topic.
  - It writes dates as d.m.yyyy.
- Every Content template asks for European dates and 24-hour times.

## Capabilities

### New Capabilities

### Modified Capabilities
- `client/work-inbox`: presentation of generated surfaces, Markdown, the feed's work details, the Activity rail, the Approval card and Agenda item links.
- `client/daily-report`: language, Agenda links, structure and date format of the report.

## Impact
- Client: `ui/generated_*` views, `ui/markdown`, `shell/views_feed`, `shell/views_thread`, `shell/views_agenda`, `shell/routes`, the Content template instructions and `report/report_core`.
- Roadmap position 62. Builds on add-content-templates (archived 1.12.2026), add-assistant-feedback-patterns (Run plan, Markdown streaming) and fix-feed-live-updates (Work Details Visibility). Their deltas are not restated: this change adds requirements next to them.
- Out of scope:
  - The look of the user and assistant message bubbles and the composer.
  - Inbox and Agenda list rows.
  - Settings.
  - Streaming behaviour.
  - Generated images.
