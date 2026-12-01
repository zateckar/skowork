## Why
Quitting Skowork often looks broken: after Quit the process stays for one to several minutes, and a second Quit seems to be ignored. On 1 December 2026 a Quit on the user's real data took 161 seconds before the client logged "stopped", and an earlier one 60 seconds. Thread stacks taken during the wait show the cause. The quit waits for the knowledge indexer to finish an extraction request to the model, which has no way to be cancelled. Triage, Agenda detection and the daily report make their background model requests the same way. The desktop-host spec says that Quit stops all Runs and worker processes and exits, but it sets no time limit, and nothing ends background requests.

## What Changes
- Quit ends every model request in flight and every wait before a retry, including requests a background service made without a cancel token. After that the model client sends nothing more.
- A background request cancelled by quitting is not a failure. Triage keeps the events pending, and Agenda keeps its items, without recording an error, a failed attempt or a quality counter. The work is done after the next start.
- Quitting logs "quitting" when it begins, and logs each shutdown step that takes a second or longer by name. A slow quit can then be traced from the log.

## Capabilities

### New Capabilities

### Modified Capabilities
- `client/desktop-host`: Quit finishes promptly and does not wait for background requests.

## Impact
- Client: `model::ModelClient::close()`, `App::shutdown`, the triage classifier and step, Agenda detection.
- Roadmap position 61. Builds on harden-triage-batches (the classifier's failure kinds) and add-evaluation-export (quality counters).
- Out of scope:
  - HTTP requests other than model requests, such as Teams and Graph sync. They were not seen holding up a quit; mail sync already has a cancel token.
  - A hang after "stopped" that was reported earlier but not reproduced (design D4).
