# Spec Delta

## ADDED Requirements

### Requirement: Rewritten Arguments Are Checked Again
When a BeforeToolCall handler rewrites a tool call's arguments, the runtime SHALL derive the call's resources and Risk class again from the rewritten arguments before the policy decision of the Mandatory Policy Hook. If they cannot be derived, the call MUST be denied.

#### Scenario: A rewrite to a denied folder
- **WHEN** a hook rewrites a file tool's path argument to a folder that policy denies
- **THEN** the call is denied with the policy's reason and the tool is not executed

#### Scenario: Resources cannot be derived after a rewrite
- **WHEN** deriving resources from the rewritten arguments fails
- **THEN** the call is denied and the Run continues with a denial result
