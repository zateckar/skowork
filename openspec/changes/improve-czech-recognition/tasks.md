# Tasks

## 1. Validation spikes

- [x] 1.1 Measure the candidate models on public Czech, German and English recordings against package 1. Verify: design.md Measurements has the word error rates with intervals, and Recognition Accuracy holds for the chosen model.
- [x] 1.2 Transcribe the 60-minute test meeting with Ultra in the real stt worker. Verify: it finishes within the worker's 2 GB limit and the real-time factor of Transcription Resource Budget; record time and peak memory, with package 1 for comparison, in design.md Acceptance.

## 2. Package and client

- [x] 2.1 Set manifest version 2 with the Ultra files' sizes and hashes (D1, D3), and update the hash inventory and the package notice. Verify: `client/tools/package-speech.ps1` builds a package from the files, which checks every size and hash.
- [x] 2.2 Report the model as `parakeet-tdt-0.6b` and attribute it to NVIDIA and Moondream in About. Verify: the shell test for the notices and the sherpa engine test pass.
- [x] 2.3 Run the sherpa engine tests with both packages' models. Verify: all pass with each (Model Replacement Without Client Update).

## 3. Publishing (needs the user's approval)

- [x] 3.1 Publish build inputs 2 with the `speech-assets` workflow (D6) and update their pin. Verify: `dev/scripts/fetch-stt-models.ps1` fetches the published bundle into an empty copy.
- [x] 3.2 Update the speech package pin to version 2 and publish it. Verify: the published archive has the pinned size and SHA-256.

## 4. Acceptance

- [ ] 4.1 Run the client tests and `openspec validate --all --strict`. Verify: both pass.
- [ ] 4.2 The user dictates in Czech and records a Czech meeting with package 2. Verify: the user's judgement is recorded in design.md Acceptance.
