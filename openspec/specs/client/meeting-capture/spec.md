# client/meeting-capture Specification

## Purpose

Local meeting audio capture and private on-device transcription in a bounded worker.

## Requirements

### Requirement: Local CPU Transcription
Transcription SHALL run entirely on the laptop's CPU in a worker process, with no audio sent to any service. It supports at least Czech, German, English, Slovak and Polish, with language detected automatically per meeting or set by the user.

#### Scenario: Czech meeting
- **WHEN** a captured meeting is held in Czech
- **THEN** a Czech transcript is produced locally, and no network request contains audio data

#### Scenario: Unsupported language
- **WHEN** the detected language is not supported
- **THEN** the client reports that transcription is unavailable for that language and keeps the encrypted audio only for the retention period set for pending audio

### Requirement: Meeting Summary Presentation
The meeting summary SHALL be presented with the meeting_summary Content template (client/work-inbox Content Templates): the meeting's key facts, the summary, the decisions, and the follow-ups as a task list with owner and due date where the meeting named them, in the meeting's language.

#### Scenario: Follow-ups with owners
- **WHEN** a meeting agreed that Klára checks the order balance by 2 December
- **THEN** the summary's follow-ups list that task with Klára as owner and 2 December as due date
