# Spec Delta

## ADDED Requirements

### Requirement: Recognition Accuracy
A speech package that changes a recognition model SHALL be published only when, on the same public recordings and compared with the package it replaces, its word error rate is not higher in Czech, German or English. In Czech the word error rate MUST be at most 15% on read speech, on spontaneous speech, and on speech with pauses shorter than 1 second.

#### Scenario: Czech speech with short pauses
- **WHEN** Czech sentences separated by pauses shorter than 1 second are recognised as one piece
- **THEN** at most 15% of the words are wrong, missing or added

#### Scenario: Better in one language, worse in another
- **WHEN** a candidate model lowers the Czech word error rate and raises the German one
- **THEN** the package is not published

### Requirement: Model Replacement Without Client Update
A speech package that replaces only model files SHALL work with every client that accepts the package it replaces, and a newer client SHALL keep working with the replaced package until the user installs the new one.

#### Scenario: New package on an installed client
- **WHEN** the administrator publishes a package with a replaced recognition model and the user of an already installed client downloads it
- **THEN** the package is verified, activated and used without a client update

#### Scenario: New client with the earlier package
- **WHEN** a client is updated while the earlier speech package is active
- **THEN** Dictation and meeting transcription keep working with the earlier package
