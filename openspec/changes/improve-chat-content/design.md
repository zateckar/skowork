## Context

The user's screenshot of the Daily report (1.12.2026) and an offscreen render of every chat content type, reviewed one by one, found these problems.

**Daily report**
- The "To act on" rows have no link, while the rows of "Action required" each have an "Open" button. The button makes those rows about 38 DIP high against 25 DIP for the others, so the two lists have different rhythm.
- The surface starts with the template name "Daily report" and a heading "Tuesday 1 December", which repeat the Thread title "Daily report – 2026-12-01".
- Dates appear in three formats ("24 Nov 2026", "19. 10. 2026", "2 December"), none of them the window's d.m.yyyy.
- Each topic of what is worth knowing became a heading of its own, at the same level as "Today" and "To act on". The report's structure is lost.
- The report language follows "the language the user mostly uses in this data": Czech one day, English the next.
- "Action required" listed 45 entries in one block.

**Generated components**
- The prose answer and the first component have no space between them. Components are 8 DIP apart, while a heading is 4 DIP from its content.
- An open ring is drawn for every task, including entries that have no state ("Still to supply", "Action required"), so they look like checkboxes the user could tick.
- Tables:
  - A three-row table has a "Filter table" field.
  - The column headers are subtle buttons with padding, so they sit about 12 DIP to the right of the cells under them.
  - Numbers are left-aligned.
- Bar and line charts have no labels, so the picture cannot be read alone. Their values are repeated as a visible list under the chart.
- The line chart clips its last point.
- The diagram puts node labels in the top-left corner of the boxes, leaves empty space, and repeats nodes and edges as a visible list.
- Controls:
  - A single-choice `select` is drawn as checkboxes.
  - A slider shows "20.0".
  - A text field repeats its label as the placeholder.
- A draft body's blank lines render as full paragraph gaps.

**Markdown**
- List items are spaced like paragraphs.
- Task-list boxes are purple, not the accent colour.
- `---:` column alignment is ignored.

**Feed**
- "Show details" follows every finished Run, even when there is nothing to show but token counts.
- The Activity rail opens in every Thread, showing "No delegated work in this thread yet."

**Approval card**
- Mail arguments are listed alphabetically by their internal names (body, subject, to).
- The policy reason is shown as written for the log, in lower case and with the rule in brackets ("untrusted content in context", "… (floor, from policy)").

## Decisions

### D1 No visible template header
A Content template no longer shows its icon, name and title above the content. The surface group's accessible name becomes "<template name>, <title>: <summary>", so a screen reader still hears it.

**Why:** in every producer the Thread title already names the thing (Daily report – date, the meeting, the request), and the prose summary sits directly above. The header only repeated them.

**Alternative:** show the title only when it differs from the Thread title. Rejected: "Tuesday 1 December" and "Daily report – 2026-12-01" differ as text but carry the same fact.

### D2 One vertical rhythm
All values are in DIP.
- The prose and the surface below it are 12 apart.
- Components are 16 apart.
- A component heading is 6 above its content.
- List entries are 4 apart, and every single-line row is 28 high, whether or not it has a link.
- Section bodies use the same values.

### D3 Task rows
- **A row with a link is the link.**
  - The whole row takes the pointer, Enter and Space, and shows hover.
  - A chevron at the end marks it, and the "Open" button is gone.
  - Its UI Automation role is link, with the name "<title>, <state>, …".
- **The mark:**
  - overdue: warning;
  - done: check;
  - open: ring;
  - no state: no mark, and the text starts at the same indent as marked rows.
- **Inside the row:**
  - the title;
  - the detail as secondary text;
  - the owner as secondary text;
  - the due date as a badge, warning-coloured when overdue.

### D4 Long lists
A timeline, tasks or facts component with more than 10 entries shows the first 8 and a "Show N more" button that shows the rest in place. The button's state is local view state, like table sorting.

### D5 Tables
- The filter field appears only for tables with more than 10 rows.
- Header cells and body cells share one horizontal inset: 12 DIP, the header buttons' own padding. Each header cell spans its column like the cells under it.
- A column whose non-empty cells all parse as numbers (with spaces, commas, dots, % or a currency sign) is right-aligned, including its header.
- Rows are separated by a 1 DIP border line, as in Markdown tables.

### D6 Charts and diagrams
- **Bar charts** draw each value above its bar and each category label under it, trimmed to the bar width.
- **Line charts** draw the category labels under the points and the value next to each point, and inset the plot so the first and last points are whole.
- **Diagrams** centre node labels in their boxes and size the plot to its rows.
- **Data lists:** the per-point and per-node lists stay as UI Automation nodes but are not drawn. Points or nodes that carry citations keep visible citation links in a row under the picture.

### D7 Fields
- A `select` is a group of radio buttons; `multiselect` stays checkboxes.
- Slider values that are whole numbers show without decimals.
- A text field's placeholder is empty: its label is above it.

### D8 Markdown
- Items of one list are 4 DIP apart.
- Paragraphs, headings and other blocks are 8 apart.
- The task-list box uses the accent colour.
- A cell's alignment follows the delimiter row (`:--`, `:-:`, `--:`).

### D9 Feed
- **Show details** is offered only for a Run that has reasoning or at least one tool call. Token usage alone is not a detail worth a button. It stays visible when the setting is on.
- **The Activity rail** opens on its own only for a Thread with at least one subagent Run. Ctrl+B and the toolbar button still open it in any Thread, and that choice holds until the user closes it again.

### D10 Approval card
- **Argument order:**
  - mail-shaped keys first, in the order to, cc, bcc, subject, body;
  - then the other keys in alphabetical order (argument objects do not keep the schema's order).
- **Argument names** are shown with the first letter capitalised and `_` replaced by a space.
- **The reason** is the part before a trailing " (…)", with its first letter capitalised. The bracketed rule goes in the tooltip.

### D11 Daily report
- **Language:** the report is written in the window's language (`ui.language`).
- **Agenda items:** each one links to `#/agenda/<item id>`. That route opens the Agenda view with the item scrolled into view and focused; an item no longer there opens the Agenda view.
- **Worth knowing:** what is worth knowing is one markdown component "Worth knowing", one bullet per topic with its citations. The title is left out.
- **Content templates:** every template asks for dates as d.m.yyyy (d.m. within the current year where the template allows) and times as 24-hour HH:MM. The examples follow this.

## Risks
- **Rows as links:** a row that is a link is a larger click target, and a user may open a Thread by accident. This is accepted: opening is harmless and Back returns.
- **Hidden data lists:** a picture without the visible value list depends on the drawn labels. When labels do not fit, they are trimmed, so the values stay readable on the bars and points.
- **Model compliance:** the report language and date format are instructions to the model; a model can still deviate. The validator does not check date formats.
