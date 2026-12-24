# Spec Delta

## MODIFIED Requirements

### Requirement: Third-Party Notices
The client SHALL list, in the UI's About view, every third-party component and model it ships. Each entry gives the name, version, licence, and any attribution the licence requires. Components of the optional speech-to-text package are listed as part of that package.

#### Scenario: Speech model attribution
- **WHEN** the user opens About
- **THEN** the Parakeet speech model is listed with its CC-BY-4.0 licence and its attribution to NVIDIA and to Moondream, as part of the speech-to-text package
