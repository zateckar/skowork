# Proposal

## Why

On 2026-12-05 the product owner asked for two things:

- **Rename.** The view where the agent's small web applications live is called "Apps". It should be called "Local apps", which is already the glossary term.
- **Apps.** Employees who need an application built should be able to write its specification with Skowork, hand it to the people who build it as a GitHub issue, and follow that issue until the work is done. Writing the specification is separated from coding, which happens elsewhere. Skowork guides the user through creating the specification and, later, through changing it.

The template to follow is Specman (github.com/zateckar/specman). Specman interviews a non-technical colleague chapter by chapter, writes the design document for them, stores requirements in `SHALL` and `WHEN`/`THEN` form but shows them as plain sentences, records who made each decision, reviews changes as "requirements added, changed, removed", and writes a build-ready OpenSpec-like bundle for developers. This change brings that model into Skowork with as few departures as the desktop client allows. The departures are listed in design.md, D1.

## What Changes

- **Rename (user-facing).** The navigation entry, page title, texts and route of the Local apps view say "Local apps" (`#/local-apps`). The `apps.*` tool ids, the `apps.*` UI methods, `policy.apps` and the app folders are kept, as with the Connectors rename.
- **Apps view.** A new navigation entry "Apps" (`#/apps`) lists the user's Apps: applications whose specification the user writes with Skowork. Each App has a page with its chapter index, the selected chapter, its requirements and decisions, and its Spec changes with their GitHub issue status.
- **Creating an App.** The user gives a name, a short description, the GitHub repository where it will be built, and answers three questions (how far it reaches, whether it holds personal data, whether it is critical). The answers decide which chapters of the built-in Chapter template apply. Chapters that do not apply are set aside, never deleted.
- **Guided interview.** Each App has one Thread. The agent interviews the user there about one Chapter at a time, in plain language, one question at a time, offering answers where a small set makes sense. It writes the chapter text, raises App requirements with scenarios, records App decisions with who made them, and keeps open questions, through new `specs.*` tools. The client, not the model, decides when a Chapter is complete and assigns requirement references.
- **Draft everything.** The user can ask the agent to draft every applicable Chapter at once. Every choice in a draft is recorded as an App decision of the assistant, waiting for confirmation.
- **Changing an App.** After a submission, the user keeps talking in the same Thread. Everything changed since the last submission is the draft Spec change, shown as "3 requirements added, 1 changed, 1 removed".
- **Submitting.** "Submit" shows the issue that will be created and, once the user confirms, creates one GitHub issue in the App's repository. The issue body is the Spec change in OpenSpec form: caveats, proposal, tasks and delta specs per capability, plus the whole specification when it fits. GitHub is reached through an API connector (client/api-connectors) in user-pat mode, so each user's own GitHub token is used and kept by the control plane.
- **Tracking.** The client checks each submitted Spec change's issue: when the App's page opens and every 30 minutes. It shows Open, In progress, Done, Not planned or Reopened, and new comments from the people building it. A status change is notified. A comment can be taken into the App's Thread to discuss.
- **Export.** The App's specification can be saved as an OpenSpec folder or copied as one document.
- **Policy.** `policy.app_specs.mode` turns the feature off or on, default on. `policy.app_specs.connector` names the GitHub API connector, default `github`.

Out of scope:
- Specman's architecture diagram, mock-up, management overview, model verification pass, company standards, administrator-edited Chapter templates, several people editing one App, and the formal proofs. Design.md, D11, says why.
- Writing files into the GitHub repository, opening or tracking pull requests, and labels or milestones on the issue.
- Coding the application. That happens elsewhere.
- Sharing an App with colleagues.
- Importing an existing OpenSpec repository as an App.

## Capabilities

### New Capabilities
- `client/app-specs`: Apps, their Chapters, App requirements and App decisions, the guided interview tools, Spec changes, GitHub issue creation and tracking, export, and `policy.app_specs`.

### Modified Capabilities
- `client/local-apps`: Apps View is renamed Local Apps View and uses the name "Local apps".

## Impact

- **Roadmap:** 67, after restructure-client-composition. Depends on add-local-apps (the view being renamed), add-work-inbox (Threads, Questions, notifications), add-agent-runtime (tools, `find_tools`, preambles), add-api-connectors (API connectors in user-pat mode), add-native-ui (views and dialogs) and bound-tool-call-size (long chapter text written in parts).
- **Code:** a new client module for Apps (store, document model, delta, OpenSpec rendering, issue tracking, `specs.*` tools, `specs.*` UI methods), the Apps view and App page in client/src/shell, the route rename, strings in en, cs and de, schema migration 3000, and the policy key schema of the control plane (`app_specs.mode`, `app_specs.connector`).
- **Deployment:** a sample OpenAPI document for the GitHub issue operations the feature uses, to be uploaded as an API connector in user-pat mode.
- **Glossary:** App, Chapter, App requirement, App decision and Spec change are added; `specs.*` joins the tool ids and `app_specs` the Policy bundle keys.
