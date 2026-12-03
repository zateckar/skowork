# Proposal

## Why

On 2026-12-01 the user asked for an architecture review of the desktop client, aimed at long-term maintainability and extensibility: decomposition into components and modules, abstractions where they pay off, internal event routing and communication, a standard data model, and reasonable test coverage. Minor issues are to be fixed in this change. Major redesigns need the user's approval first and are listed in design.md as proposals.

Five review passes read the client (composition root and routing; native UI; agent core and tools; domain services and data model; foundations, tests and build). Besides duplication, they found real defects:

- An unexpected failure in any window or local API request, or in any background closure, ends the whole client process. Nothing catches exceptions at those boundaries.
- At quit, the scheduler, the Inbox service and related objects are destroyed while the background pool may still run work that uses them. A worker process can be freed while a call is still using it.
- Quit from the tray never asks for confirmation while Runs are active, although client/desktop-host Tray Presence requires it. The active-Run count is hard-wired to zero.
- A Remote task's `expires_at` with a UTC offset is read as UTC.
- A policy hook that rewrites tool arguments is checked against the resources of the original arguments.
- The tool registry keeps every replaced tool definition for as long as the client runs.
- An evaluation export refers to a Teams day item with a date where the message id belongs. Replay builds a mail's triage text differently from live triage. Messaging ignores database errors.

## What Changes

- **Failure containment.** A request or background closure that fails unexpectedly ends only that request or closure. The client answers with an error, logs the failure and keeps running. (client/desktop-host, new requirement.)
- **Orderly quit.** Objects that queued work uses are released only after the pools have drained. A worker in use is ended, and freed only when its caller is done with it. The periodic scheduler pass finishes before the scheduler goes away.
- **Tray Quit confirmation.** The tray counts the Runs that are executing, as Tray Presence already requires.
- **Correctness fixes found in the review:** the Remote task expiry offset; rewritten tool arguments re-checked against their own resources; replaced tool definitions released; the Teams day reference in evaluation exports; one triage text for live triage and replay; messaging database failures surfaced.
- **Internal structure, no behaviour change:** one path for host events to the window; shared RPC registration helpers and one exposure rule; one parse for worker roles; shared base helpers (strings, hex, time, encoding, JSON readers, source references, key–value state, RAII wrappers, sockets, job objects) in place of local copies; smaller and shared UI building blocks; a test-target helper in CMake, individually listed tests, shared test support, and new unit tests where the review found gaps.

Out of scope (each is proposed in design.md and needs the user's approval):
- Splitting the composition root into per-capability modules, and a typed event bus.
- A shared host–window contract for method and event names.
- Splitting the agent runtime, typed Run events, a separate tool API library, and one tool invocation pipeline for calls outside a Run.
- Page and view restructuring of the native UI, typed view models, and view tests without a window.
- A shared source item type, ports between domain services, per-module store and schema ownership, and splitting the knowledge store and service.
- Database-owned locking and a common HTTP test seam.

## Capabilities

### New Capabilities
- None.

### Modified Capabilities
- `client/desktop-host`: adds Failed Requests Do Not End The Client.

The other fixes restore behaviour that existing requirements already state (Tray Presence, Remote Task Acceptance, the evaluation export's source references, Event Triage), or they are internal. No requirement is modified or removed.

## Impact

- **Roadmap:** 65 [Hardening].
- **Depends on:** nothing in flight. Every capability touched is already merged under `openspec/specs/client/`.
- **Code:** client only. Mainly `client/src/host/`, `client/src/app/`, `client/src/base/`, `client/src/platform/`, `client/src/runtime/`, `client/src/shell/` and `client/src/ui/`, plus the domain modules named in design.md, `client/tests/` and the CMake files.
- **Data:** none. No stored format changes and no control-plane change.
- **Client:** the client survives unexpected request failures, and the tray asks before quitting with active Runs. Everything else looks and behaves as before.
