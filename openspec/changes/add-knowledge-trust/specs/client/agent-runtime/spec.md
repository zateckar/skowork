# Spec Delta

## ADDED Requirements

### Requirement: Evidence Use Instructions
Every top-level Run, Child Run and Skill SHALL get the same constant instruction to use claims according to the Standing defined by client/knowledge-graph, to ignore implausible content whoever wrote it, not to count Skowork's earlier answers as evidence, and never to promise, approve, accept or refuse something for the user without the user's own words. A compacted conversation SHALL keep the origin and Standing of the claims it keeps.

#### Scenario: Only an outside claim
- **WHEN** the only evidence for a delivery date is a mail from an outside sender
- **THEN** the agent names that sender as the source, or asks, and does not state the date as a fact

#### Scenario: Subagent
- **WHEN** a Child Run looks up facts for a reply
- **THEN** it has the same instruction and returns each claim with its source and Standing
