# Project-wide frozen takes on Digitakt II

Research on OS 1.17 against Sketchbook 0.6.0 at `e461e8f46`. The experiments live in tests on `sketchbook/project-residency`. The regular and opt-in firmware builds remain unchanged.

## Recommendation

Give every frozen take an identity in the project. Keep its audio in the shared sample pool while it has a saved track reference. A pattern chooses up to 16 of those takes at a time. Prepare that choice in RAM, then publish it in one operation when the sequencer changes kits. Returning to A01 should work even if the drive is busy. Treat 1,024 as a design target. Available contiguous RAM determines how much audio will fit.

For example, A01 and A02 could share 15 sources. T16 plays take 16 in A01 and take 17 in A02. Switching between them changes one reference. Both recordings stay available. A note triggered before the switch should finish with its own audio and gain.

## [D] How much fits

The current arena in `runtime/platform/live-samples/src/cf/arena.c` shares 392 MiB with native samples. Stock growth is checked from the bottom and private audio is placed from the top. Each private stereo allocation is `roundUp(4 × frames + 96, 8192)` bytes. Capture reserves the requested length. Early stop can leave a larger allocation until reload.

| Stereo audio at 48 kHz | Allocation per take | Example |
| --- | ---: | --- |
| 1 second | 192 KiB | 1,024 use 192 MiB |
| 2 seconds, one bar at 120 BPM | 376 KiB | 1,024 use 376 MiB |
| 8 seconds | 1,504 KiB | 256 use 376 MiB |
| 30 seconds | 5,632 KiB | 71 use 390.5 MiB |

These examples exclude stock audio, live BUFs, replacements and ringing voices. Two 192 KiB gaps could not accommodate one 376 KiB request in the current arena. Check the largest usable span when arming a new recording. Keep the previous take if admission fails.

The combined Capicola-compatible Core `b69e4b8ca73581d2` served as the baseline. An offline size probe reserved an additional 80 KiB of CPU data and enlarged the three DSP tables below. It linked, passed preflight and preserved the system package byte for byte. The size probe contained no new playback logic.

| Region | Baseline bytes used | Probe bytes used | Region capacity | Remaining bytes |
| --- | ---: | ---: | ---: | ---: |
| CPU expansion | 582,456 | 664,376 | 1,396,736 | 732,360 |
| DSP L2 | 558,128 | 703,024 | 922,756 | 219,732 |

A ColdFire layout probe with 1,024 records of 64 bytes and 128 pattern records of 48 bytes used 70 KiB. A sorted allocation index for 1,056 extents adds 8,452 bytes. The DSP estimate uses 32,768 bytes for 1,024 frozen descriptors, 12,672 for 1,056 stereo gain records and 100,352 for a 16-bit owner per 8 KiB page. Net DSP growth is 144,896 bytes after replacing the old tables. This budget excludes new code, concurrent directory builds and any additional staging.

## [D] What the experiments actually exercise

- **Directory.** The saved-links host test uses the SBL2 reader and writer with an in-memory sector store. It scans 128 sectors once, indexes 1,024 distinct files and 2,048 assignments, then resolves 384 pattern choices with no further store calls. The test supplies readiness tokens. No sample files are read.
- **Audio ownership.** The arena host test uses the production allocator with a simulated project hold and synthetic sample data. Seventeen frozen allocations, four live buffers and one replacement occupy 8,470,528 bytes. It alternates two full kits 256 times, blocks partial and stale selections, preserves native overrides and waits for the correct release reply before reusing space. This checks metadata, plane markers and allocation lifetime. It uses simulated reader acknowledgements.
- **Scale.** The ordered extent model matches an independent bitmap across 20,000 randomized operations with a changing stock boundary. Expanding the current 32-entry array directly would retain a quadratic search and a full scan inside an interrupt mask. The new model keeps address order and can unlink an extent in constant time.
- **DSP.** Two isolated rigs substitute proposed routines in memory. One resolves all 1,024 frozen IDs and four BUFs, and rejects unpublished rows. The other uses a page owner and checks the exact left or right address before applying gain. It checks both halves of an owner word, the 32 lanes across 16 stereo tracks and incorrect or missing owners. Both rigs seed their tables. Neither implements the recording, restore and retirement writers.
- **Source codes.** A separate static check used 272 bounded traces from the OS 1.17 stock sample setup at `0x1c3329` with synthetic transport words. Codes through `0x804` survived the signed halfword load at `0x1c3338` and reached the private hook at `0x1c3f90`. The current hook ends at `0x414`. The proposed range is `0x405…0x804`. End-to-end transmission and first-trig timing remain open.

The branch contains targeted host cases in `arena.test.ts` and `saved-links.test.ts` under `runtime/platform/live-samples/tests`. The DSP cases are `project-index.rig.test.ts` there and `project-gain.rig.test.ts` under `runtime/platform/dsp-voice/tests`.

## Persistence and workflow

**[D] Existing files.** SBL2 permits separate A01 and A02 files with the same local number. It rejects both in the same destination map. A scratch migration kept the 512-byte layout and versioned the sector. A newer reader compared prefix, original pattern, original BUF and local number, then validated frame count and hash. Two distinct paths with ID 1 could coexist. A simulated failed close preserved the old sector. Conflicting metadata for the same path was refused. This was a memory-backed experiment only.

**[O] Proposed policy.** Validate the listing revision, slot and complete project name before indexing the 128 maps. Intern immutable file paths on open. Treat the compact RAM handle as temporary. Keep old maps readable, preserve the audio files and convert on an explicit edit only. Define downgrade behavior before real saves. Detect excess records without truncation. Removing a link must never delete an audio file.

Keep YES then TRIG as a live assignment. For FUNC + YES, hold the highlighted BUF's exact take while choosing the destination. Cancel releases the hold. Confirm stages a new project record and replaces the old binding only when ready. FUNC + UP freezes the active track's live source. Selecting an existing saved FRZ should reuse its file. Reselecting the current one should preserve its link. The present SRC confirmation can clear that link. Keep BUF left of A, scroll through a window of frozen entries and track the star by identity.

## [O] Implementation order

1. **Prove the 17th take through playback.** Keep the working 32-record allocator for the first experiment. Add a project hold independent of a DSP pin, widen the frame source ID and preserve native sample locks. Publish the incoming kit and trim together. Alternate A01 and A02 during playback, with different T16 transients on step 1. Compare the first stereo onset to steady playback and check the outgoing tail. Require zero file reads and no native slot changes at the switch.
2. **Scale audio ownership.** Make the same extent ledger authoritative for recording, stock growth and restore. Update the page owners before publishing and clear only after the DSP confirms the old readers have drained. Preserve quarantined ranges on timeout. Current capture can play dry when the gain table fills. The new path must reject incomplete publication. Replace 32-bit ownership masks and revise PIN, UNPIN, restore and readback together.
3. **Measure project opening.** Restore currently waits for an acknowledgement per 512 stereo frames and one for commit. A two-second take requires 189 replies, or 193,536 for 1,024 takes in the existing protocol. Measure actual throughput. Load the starting kit first and make readiness explicit. Never start an unprepared kit with old audio. Cross-project changes must drain outstanding work and old voices before returning space to stock.
