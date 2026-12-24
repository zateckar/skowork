# Design

## Context

The motivation is in proposal.md. Speech package 1 holds Parakeet-TDT-0.6B-v3 (int8), which writes all text for Dictation and meeting transcription, and Whisper small, which identifies the language and decodes again what Parakeet wrote in another language (improve-transcript-language D2). Speech with pauses under 1 second is decoded as one piece of up to 20 seconds (improve-transcript-language D1).

The int8 file in package 1 comes from an early conversion. Its quantisation damages 29 convolution layers of the encoder; the upstream project corrected this later in both the v3 and the Ultra conversions.

### Measurements (2026-12-24)

Public recordings only; no recordings of the user or of their meetings. Word error rate after lower-casing and removing punctuation, with diacritics kept; numbers written as digits count as errors. The interval is a 95% paired bootstrap against package 1. "Pauses" joins sentences with pauses of 0.6 to 0.98 s, as the client does; "noise" is spontaneous speech with three other speakers at 10 dB.

| Set | Package 1 | v3, corrected file | Parakeet Ultra | Fluid Speech Pro | Ultra against package 1 |
|---|---|---|---|---|---|
| Czech, read (FLEURS, 150 clips) | 23.3% | 13.5% | 12.3% | 10.2% | -11.0 [-13.1, -9.0] |
| Czech, spontaneous (VoxPopuli, 150 clips) | 19.3% | 9.9% | 9.0% | 9.3% | -10.3 [-13.6, -7.4] |
| Czech, noise (100 clips) | 16.5% | 11.2% | 10.1% | 10.8% | -6.4 [-7.7, -5.2] |
| Czech, pauses (61 pieces) | 30.0% | 15.5% | 11.7% | 11.4% | -18.3 [-22.4, -14.3] |
| German, read (FLEURS, 80 clips) | 6.8% | not run | 4.8% | 4.2% | -2.1 [-3.5, -0.7] |
| English, read (FLEURS, 80 clips) | 5.6% | not run | 3.5% | 4.1% | -2.1 [-4.3, -0.5] |
| Slovak, read (FLEURS, 80 clips) | 15.5% | not run | 5.9% | 6.7% | -9.5 [-11.6, -7.6] |
| Polish, read (FLEURS, 80 clips) | 11.9% | not run | 7.2% | 7.3% | -4.7 [-6.5, -2.7] |

- **Dropped speech:** in the "pauses" set, package 1 misses more than a fifth of the words in 24 of 61 pieces, Ultra in 2.
- **Vocabulary decoding (beam search, "pauses" set, without vocabulary terms):** package 1 35.6%, Ultra 11.4%, both on the shipped runtime 2.0.1.
- **Runtime:** Ultra gives 11.7% on runtime 2.0.1 and on 2.0.4.
- **Short phrases (the first 1.4 s of 300 Czech clips):** package 1 returns nothing for 77 clips and 66% of its words are in the sentence; Ultra returns nothing for 5, and 83% are.

## Decisions

### D1. Parakeet Ultra as the recognition model
- **Decision:** use Moondream's Parakeet Ultra, a further-trained Parakeet-TDT-0.6B-v3 (CC-BY-4.0), in the sherpa-onnx int8 conversion (`sherpa-onnx-nemo-parakeet-tdt-0.6b-ultra-int8`). Same architecture, tokenizer and file names; the model files grow by 1.1 MB, to 1.076 GB of models in the package. The four files match the hashes the publisher lists. The encoder must be the corrected conversion of 653,312,951 bytes, not the earlier one of 652,282,345 bytes.
- **Alternatives considered:**
  - Fluid Speech Pro (CC-BY-4.0). 2.1 points better on read Czech, 0.5 points worse on spontaneous Czech with and without noise. Rejected: its files are laid out differently (weights in separate files), so installed clients would refuse the package (D3), and the models would take 1.205 GB, just over the 1.2 GB budget of client/desktop-host. Reconsider if a smaller conversion with the current layout appears.
  - The corrected v3 file. Rejected: worse than Ultra on all four Czech sets at the same size.
  - Canary-1B-v2, which can be told the language. Rejected: 16.6% on the "pauses" set, five times slower, 2.8 GB of memory against the worker's 2 GB, and no word times.
  - Whisper large-v3-turbo, Qwen3-ASR 0.6B and Nemotron 3.5 streaming. Rejected on published Czech results or speed; not measured here to the end.
  - Czech fine-tunes of Whisper. Rejected: their licences forbid commercial use.

### D2. The runtime stays at sherpa-onnx 2.0.1
- **Decision:** no runtime upgrade. The accuracy is the same on 2.0.4, and Ultra's beam search does not lose speech on 2.0.1.
- **Alternatives considered:** upgrade to 2.0.4. Rejected: its configuration structures have a different layout, so a package with it would break every installed client, for no measured gain.

### D3. Package 2 keeps the file layout of package 1
- **Decision:** the manifest version becomes 2 and the Ultra files take the paths of the files they replace (`parakeet-tdt-0.6b-v3-int8/`). The folder name is a fixed slot, not the model's identity; the notices and hashes identify the model. The engine reports `parakeet-tdt-0.6b` for either package, because it cannot tell them apart by path.
- **Alternatives considered:** a new folder name. Rejected: installed clients require the current paths and would refuse the package, and a new client would refuse package 1 until the user downloads 1 GB again.

### D4. Whisper small stays the fallback
- **Decision:** unchanged. It is still needed to identify the language, and it is used only for segments in the wrong language or script.
- **Alternatives considered:** drop the second decoding. Rejected: Ultra still wrote 2 of 300 very short Czech clips in Cyrillic.

### D5. Publishing
- **Decision:** new releases only, following pin-speech-build-assets and publish-pinned-packages-once: build inputs 2 (`speech-assets-v2`), then `speech-package-v2`. Releases of version 1 stay. Publishing, and changing the policy that points clients to a package, need the user's approval.

### D6. Build inputs are published by GitHub Actions
- **Decision:** a `speech-assets` workflow collects the files from pinned public sources: package 1 for the unchanged models, and the publisher's archives for Ultra and the recordings. It checks them against the manifest and publishes build inputs 2 with the size and SHA-256 of both archives. The pins are then committed, and the `speech-package` workflow builds package 2 again from the build inputs and publishes it only if it matches.
- **Reason:** the release `speech-assets-v1` is no longer available, so its files cannot be reused, and an archive built and uploaded by hand cannot be reproduced. The publisher replaced an archive before (pin-speech-build-assets), so the sources are used once, and later builds use only this repository's release.
- **Alternatives considered:** upload an archive built on a developer's computer. Rejected: it needs that person's credentials, and PowerShell 7 for the same bytes.

## Risks / Trade-offs

- [Ultra uses more memory: about 1.8 GB against 1.5 GB in the measuring program, and the worker's limit is 2 GB] -> Measured in the real worker, which decodes smaller batches: 1.46 GB at most on a 60-minute meeting (Acceptance).
- [Public recordings differ from real meetings and from the user's own voice] -> Spontaneous, noisy and paused speech are measured separately; task 4.2 is a check by the user.
- [Ultra writes more numbers as digits ("3 kola")] -> Accepted: readable, and counted as errors above, so the gain is not overstated.
- [Slovak and Polish are named by add-meeting-capture as languages to support but the client does not accept them yet] -> Measured for information only.

## Acceptance

Results are recorded here as tasks complete.

- **Real worker, Czech (2026-12-24):** the 61 pieces of the "pauses" set, 2 seconds apart, as one 18-minute track through the stt worker (voice activity, language detection, joining, second decoding).

  | | Package 1 | Package 2 |
  |---|---|---|
  | Language detected, no vocabulary | 24.7% | 13.6% |
  | Czech set, vocabulary of 24 names and products | 24.0% | 13.6% |

  No vocabulary term was inserted where it was not said. Of 8 names in the vocabulary, 4 were spelled right with each package.
- **60-minute meeting on two tracks (2026-12-24):** package 2 took 363 s (real-time factor 0.10) with a peak of 1,455 MB private memory. Package 1 took 472 s with a peak of 1,451 MB, on a busier machine, so the times are not a speed comparison.
- **Dictation (2026-12-24):** the Czech, German and English dictation tests pass in the real worker, and the built package 2 is imported, verified and started by the real installer.
- **Both packages (2026-12-24):** the sherpa engine tests pass with the models of package 1 and of package 2.
- **Publishing (2026-12-24):** `speech-assets-v2` has 1,098,832,401 bytes. The `speech-package` workflow fetched it into an empty checkout, built package 2 again with the same size and SHA-256 as the `speech-assets` workflow had, and published `speech-package-v2` (1,097,324,469 bytes, SHA-256 651339e5a2b85b1c61e11cd6e4aad4ba7fb54ac6b011400f0a25b7a0d6b1c82f). The published archive was downloaded again: size, SHA-256 and all 13 files match, the real installer accepts it, and the real worker writes a Czech, a German and an English recording from it.
- **Not run:** `MeetingSherpa.VocabularyHotwordsAndRespelling`, because its Czech recording is not on this machine; the vocabulary row above stands in for it. The checks of `dev/scripts/test-fetch-stt-models.py`, because PowerShell 7 is not installed here.
