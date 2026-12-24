## ADDED Requirements

### Requirement: Speech Build Input Publication
A new version of the speech build inputs SHALL be built and published only by its own workflow, from sources pinned by URL, byte length and SHA-256 in `client/tools/speech-sources.json`. Every model and runtime file SHALL match the speech manifest before publication. The release SHALL state the size and SHA-256 of the build inputs and of the speech package built from them. An existing release SHALL NOT be replaced.

#### Scenario: New version of the sources
- **WHEN** `client/tools/speech-sources.json` changes on main to a version that has no release
- **THEN** the workflow downloads and verifies the sources, checks every file against the manifest, and creates the release `speech-assets-v<version>` once

#### Scenario: A source or a file differs
- **WHEN** a source differs from its pin, or a collected file differs from the manifest
- **THEN** the workflow fails and publishes nothing

#### Scenario: Release already exists
- **WHEN** the release for that version already exists
- **THEN** the workflow stops without changing it
