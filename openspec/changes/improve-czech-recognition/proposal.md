# Proposal

## Why

On 2026-12-24 the user reported that Czech speech recognition is not good enough and asked for a better model. Measured on public Czech recordings, the speech model in speech package 1 gets 19 to 30 of every 100 words wrong. When a speaker pauses briefly and continues, it drops more than a fifth of the words in 24 of 61 pieces.

A newer model of the same family, size and file format makes roughly half to a third of those errors, and also improves German and English (design D1).

## What Changes

- **Better speech model.** Speech package 2 replaces the main recognition model. Dictation and meeting transcription both use it. The runtime, the fallback model, and the voice-activity and diarization models stay as they are.
- **No client update needed.** Package 2 keeps the file layout of package 1, so clients already installed can use it, and a new client still works with package 1.
- **Measured before publishing.** A package that changes a recognition model is published only after its accuracy is measured in every supported language.
- **Attribution.** About and the package notice name the new model and both of its authors.

Out of scope:
- Upgrading the speech runtime (design D2).
- A model that can be told which language to use, and replacing the Whisper small fallback (design D1, D4).
- New transcript languages.
- Transcribing earlier meetings again.

## Capabilities

### New Capabilities
- None.

### Modified Capabilities
- `client/speech-models`: adds Recognition Accuracy and Model Replacement Without Client Update. The capability is introduced by improve-skowork-and-knowledge-control.
- `client/build-pipeline`: adds Speech Build Input Publication.
- `client/desktop-host`: Third-Party Notices names every author of the speech model.

## Impact

- Roadmap position 69 [Knowledge]. Depends on 13 add-meeting-capture and on improve-skowork-and-knowledge-control (speech package), pin-speech-build-assets (build inputs) and publish-pinned-packages-once (publishing).
- Changes the speech manifest and pins, the notices, and the name the engine reports for its model.
- Publishing needs two new releases (build inputs 2 and speech package 2). An administrator then points policy.speech.package.* at package 2. Until then nothing changes for users.
