## Why
On 1.12.2026 the user opened a Daily report in the installed 0.2.0 and saw its whole content as raw JSON. A test build had written the report. Its "Action required" tasks carry a `detail`, a field that 0.2.0's validator does not know, so 0.2.0 rejected the whole block. The fallback shows a rejected block as a JSON code block. The spec asks for a readable fallback, but JSON is not readable for a person.

The same report started with a separate assistant message, "I'll check the source details so the report can cite the relevant message accurately." That message is the model's interim text before a tool call, and it is clutter in a report.

## What Changes
- A `skowork-ui` block that is complete JSON but cannot be shown as a surface is shown as readable text instead of JSON. A block can fail because it is invalid, comes from a newer format, or has controls while generated surfaces are off. The readable text has:
  - each component's label as a heading;
  - its items as a list, each with its time, title, value, due date and detail;
  - its tables as Markdown tables;
  - its chart points and diagram edges as lists;
  - its draft as a quote.
- The Daily report's instructions ask the model to write nothing before the report.

## Capabilities

### New Capabilities

### Modified Capabilities
- `client/work-inbox`: the readable fallback of Generated Surface Fallback.
- `client/daily-report`: the report is one answer.

## Impact
- Client:
  - `ui::generated_surface_readable` in `ui/generated_surface.cpp`;
  - the feed's fallback path in `shell/views_feed.cpp`;
  - `report::instructions`.
- Roadmap position 63. Builds on add-content-templates and improve-chat-content.
- Out of scope:
  - 0.2.0 itself. It stays as released, and its reports from newer builds keep showing JSON until the user updates.
  - Previews and search, which already leave invalid blocks out (Surface Text In Previews).
