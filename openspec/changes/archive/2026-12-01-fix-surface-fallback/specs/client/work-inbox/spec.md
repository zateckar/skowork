# Spec Delta

## MODIFIED Requirements

### Requirement: Generated Surface Fallback
The Thread feed SHALL keep surrounding answer text readable and provide a readable fallback for an incomplete, invalid, oversized or unsupported generated surface. Such a surface MUST NOT expose active generated controls. A finished block that is JSON but cannot be shown as a surface SHALL be shown as readable text, never as its JSON.

#### Scenario: Interrupted stream
- **WHEN** a response stops before a generated surface is complete
- **THEN** its text remains available as fallback and no controls from the incomplete surface can be activated

#### Scenario: Open a Thread after downgrade
- **WHEN** a user opens previously stored Threads with an older client after generated surfaces have been used
- **THEN** the older client can open the existing local data and display the original answer as readable text or code

#### Scenario: Block with a field the client does not know
- **WHEN** a Daily report's block has tasks with a field this client does not accept
- **THEN** the feed shows each component's label as a heading and its tasks as a list with title, due date and detail, and no JSON
