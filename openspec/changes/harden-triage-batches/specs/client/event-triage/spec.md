# Spec Delta

## ADDED Requirements

### Requirement: Batch Event Keys
Triage SHALL identify each event in a relevance request by a short key that is local to that request, and SHALL NOT send source identifiers or revisions to the model. The model's answer SHALL be valid only when it holds exactly one result for each key sent. The client SHALL attribute each result to the event and revision it sent under that key.

#### Scenario: Long source identifiers
- **WHEN** a batch holds 20 mails whose source identifiers are 150 characters long
- **THEN** the request names them by keys 1 to 20, and the answer's results are matched to the mails by those keys

#### Scenario: Unknown key
- **WHEN** an answer holds a result for a key that was not sent
- **THEN** the whole answer is an invalid response, and its events stay pending as Bounded Relevance Evaluation describes

### Requirement: Results Array Without Wrapper
Triage SHALL accept an answer that consists of the results array alone, without its enclosing object, as that array. Any other text around the answer SHALL keep it invalid.

#### Scenario: Bare array
- **WHEN** the model answers a batch of 20 events with a JSON array of 20 valid results and no enclosing object
- **THEN** the 20 results are used as if they had been wrapped

### Requirement: Short Triage Reasons
Triage SHALL ask the model for a reason of one short sentence of at most 20 words for each result.

#### Scenario: Reason length requested
- **WHEN** triage sends a relevance request
- **THEN** its instructions ask for a reason of at most 20 words

### Requirement: Triage Failure Kind
When a relevance request fails because the model call failed, triage SHALL log and report the failure with its kind: the model failure code, and the HTTP status when there is one. It SHALL NOT include the provider's message or any event content.

#### Scenario: Gateway timeout
- **WHEN** the model call for a batch times out
- **THEN** the events stay pending, and the log and the last error say that triage is unavailable because of a timeout
