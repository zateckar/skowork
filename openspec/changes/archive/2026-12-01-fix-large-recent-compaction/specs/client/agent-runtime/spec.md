# Spec Delta

## ADDED Requirements

### Requirement: Compaction Of Large Recent Messages
When the recent messages that compaction keeps, with the system instructions, tool definitions and room for the summary, exceed the compaction target, the runtime SHALL keep fewer of them. It SHALL move the boundary later until they fit or only the latest user message and unanswered tool calls remain. Automatic and manual compaction SHALL use the same rule.

#### Scenario: Large answer among the recent messages
- **WHEN** a Run's final answer is larger than the compaction target and brings the Thread above the compaction trigger
- **THEN** the Thread is compacted before the Run ends, the answer is part of the summary, the latest user message stays in view, the Thread's context usage is below the trigger, and the next Run is sent

#### Scenario: Manual compaction of a short Thread with a large message
- **WHEN** the user chooses "Compact Thread" on a Thread with no running Run, whose few messages include one larger than the compaction target
- **THEN** compaction succeeds, the context usage drops below the trigger, and the full history stays stored

#### Scenario: Recent messages that fit
- **WHEN** the recent messages compaction keeps fit within the compaction target
- **THEN** compaction keeps them as before
