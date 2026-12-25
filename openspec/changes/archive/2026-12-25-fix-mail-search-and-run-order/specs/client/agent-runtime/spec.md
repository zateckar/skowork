# agent-runtime Delta

## ADDED Requirements

### Requirement: Order Of Waiting Runs
When a slot of Background Execution becomes free, the runtime SHALL give it first to a Run that continues after its Action items are resolved, then to a queued attended Run, then to a queued Unattended run, each group in its own order. A Run that continues after the user's answer SHALL NOT wait for the Unattended limit of client/scheduler.

#### Scenario: User's Run before background work
- **WHEN** an Unattended run is queued, the user then sends a message in another Thread, and a slot becomes free
- **THEN** the user's Run starts first

#### Scenario: Answered Run while background work holds the Unattended slots
- **WHEN** the user answers the question of an Unattended run while the maximum number of Unattended runs is executing and another slot is free
- **THEN** the answered Run continues at once
