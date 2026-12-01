## Why
On 1.12.2026 the user opened a prepared mail request whose answer cites eight sources. Only one citation opened anything: a Thread. The cited mails did nothing when clicked.

A citation opens a Thread, a web address or an indexed file. A mail, calendar event or Teams message from the local Outlook and Teams copies has the reference `mail:<id>`, `calendar:<id>` or `teams:<conversation>`. Those references went to `knowledge.open`, which knows only files. It refused them, and the refusal was only announced to screen readers. The Agenda's Open source button has the same gap.

The citations were also shown as tall separate rows, one per source. Several had the same title (messages of one mail conversation), so they could not be told apart.

## What Changes
- One host action, `sources.open`, opens a cited source wherever one is shown (generated surfaces, the sources under an answer, the Agenda's Open source):
  - a mail or calendar event opens in Outlook;
  - a Teams message opens its conversation in Teams;
  - an indexed file opens as before.
- A source that cannot be opened says so on screen.
- The citations of a component are one wrapping row of compact links. Each link shows the source's date when it has one.

## Capabilities

### New Capabilities

### Modified Capabilities
- `client/work-inbox`: opening cited sources and how citation links look.

## Impact
- Client:
  - the `sources.open` RPC in `app/`;
  - `ui/generated_citations.cpp`;
  - the citation resolver and sources list in `shell/views_feed.cpp`;
  - Open source in `shell/views_agenda.cpp`.
- Roadmap position 64. Builds on add-local-outlook-and-teams (local references), add-content-templates (component citations) and fix-feed-live-updates (Cited Sources In The Feed).
- Out of scope:
  - Opening mail through Microsoft Graph without the local Outlook backend. Graph items carry a web link, which opens in the browser as before.
  - Teams channels: Teams opens the conversation, not the channel post.
