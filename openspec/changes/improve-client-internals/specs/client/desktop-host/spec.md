# Spec Delta

## ADDED Requirements

### Requirement: Failed Requests Do Not End The Client
A request from the window or the local API, or a piece of background work, that fails unexpectedly SHALL end only that request or work. The client SHALL keep running, SHALL answer the request with an error, and SHALL log the failure without content. Later requests and later background work SHALL run as before.

#### Scenario: A request with a malformed parameter
- **WHEN** a local API request carries a parameter of the wrong type and its handler fails on it
- **THEN** the caller receives an error reply, the failure is logged, and the next request is answered normally

#### Scenario: A failing scheduler pass
- **WHEN** one periodic scheduler pass fails unexpectedly
- **THEN** the client keeps running and the next pass runs on time
