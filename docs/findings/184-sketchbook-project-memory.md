# Sketchbook RAM reuse and native project changes

Digitakt II OS 1.17, DigiKit Core 0.14.2, Sketchbook 0.6.0, 2026-12-18. The combined Core includes Capicola STRETCH support. Only Sketchbook was selected. These are opt-in experiments on `sketchbook/project-residency` after `760685424`. For earlier results see [the 32-record limit](183-sketchbook-resident-recording.md) and [the project design and memory budget](181-sketchbook-project-residency.md).

## [D] Returning unlinked audio to the recorder

A restored file used to retain its allocation for the project lifetime. The writer now counts saved links separately from playback routes. After the storage worker commits the last removal, the original restore token and zero-based DSP row identify the block to release. Reusing a file directory entry cannot release a later take. A failed commit, another route, a pending reader or a missing acknowledgement keeps the block reserved.

The DSP checks the project epoch, token, address interval and both channel pointers before clearing that one descriptor. The existing voice and gain checks require two quiet scans. The CPU validates the matching reply after the worker lets go of its page. Project close can supersede a pending unlink with a new request serial. No saved audio is deleted.

The coupled emulator booted a 33-take project. Two runs used the native SRC picker to confirm OFF or assigned empty BUF 1 from Sketchbook. Both gave the following results.

| Event | Blocks | Bytes held | Observation |
| --- | ---: | ---: | --- |
| Load A01 and remove the T1 link | 33 | 475,136 | A02 still referenced the same stereo descriptor. |
| Trigger T2 and remove its last link | 33 | 475,136 | Both stereo lanes were active and advancing after commit. The release was pending. |
| Finish T2 | 32 | 376,832 | The outgoing fourth step was present at 1,875 and 2,250 Hz. One gain and 98,304 bytes were returned. |
| Record four steps again | 33 | 475,136 | Both plane addresses were reused, token 2 became 34, and the old playback row remained empty. |

The pre-change control repeated the same BUF assignments. Both saved links were gone and both voices had stopped, yet all 33 allocations and 475,136 bytes stayed held through the six-second emulated wait. The release assertion failed as expected.

The original file compared byte for byte. Only the first two links and revision changed in the saved A01 map. A02 and H16 were unchanged. The SRC run never opened Sketchbook before capture. The initial DOWN/YES probe landed on an empty native sample slot and left the link intact. The captured OLED shows 000 OFF and 001 ---. Confirmation of a populated stock sample remains a separate case for this card.

## [D] Projects with overlapping file numbers

The native LOAD list contained REMEDIAL CABLE and SILVER REED. Both used the same saved listing stamp and 31 shared files. A01 T2 and H16 T15 used matching local numbers but different stereo audio. The test checks both complete channel planes and measures the T2 pitches. It opens neither project's Sketchbook panel.

| Native LOAD | Epoch | T2 token | Equal-length case | Longer B case |
| --- | ---: | ---: | ---: | ---: |
| A | 3 | 2 | 475,136 bytes | 475,136 bytes |
| B | 4 | 35 | 475,136 bytes | 761,856 bytes |
| A again | 5 | 68 | 475,136 bytes | 475,136 bytes |

The equal-length run used the pre-change image. T2 reused the same addresses on all three visits. The updated image used a 96,000-frame B take. Both B lanes advanced from phase 560 to 8,240 and the last 1,024 frames contained 750 and 1,125 Hz immediately before confirming LOAD. By the time A was ready, both outgoing pointers and active flags were zero. The returning A audio matched both original planes. This test samples the native confirmation dialog. It does not establish which DSP readers were busy at the later allocator clear hook. The host suite separately covers a pending save, delayed callbacks and overlapping clears.

## [D] Replacing a take at capacity

The integrated profile has 48 saved file identities, 64 recording identities and a shared 392 MiB pool. Restoring 48 files from 128 maps took 249 reader steps for this small fixture. Both 512-frame H16 channels matched at the last restored descriptor. A four-step MAIN recording used identity 49. Assigning it live to T9 and freezing it to T2 shared the new allocation. Its 96,000 PCM bytes matched the saved file. A01 advanced from file ID 17 to 18. All three other maps and the earlier files survived.

The allocator went from 48 blocks (598,016 bytes) to 49 (696,320 bytes) and back to 48 (598,016 bytes) after replacing the exclusive link. A new emulator process restored the resulting 48 files without opening Sketchbook. T2 matched both captured channels byte for byte. T9's live link was gone, as intended. The 49th simultaneous recording was temporary. Adding a 49th distinct saved path without replacing one remains disallowed.

## [D] Progress toward 1,024 saved takes

The isolated `SB_PROJECT_WIDE_ROUTES` profile widens ColdFire track sources to 16 bits. The SHARC lookup fixture consumed 2,048 selectors from the C frame producer across 128 kits. All 1,024 private rows followed four BUFs and sixteen session freezes, using codes `0x415` through `0x814`. Each direct lookup completed within 32 rig instructions. A separate stock 1.17 caller trace checked those 2,048 values and 272 boundary cases. Descriptors were seeded and transport was modeled. The loader rejects a 1,024-file configuration with only 64 recording identities at compile time.

The focused host and DSP suites passed 157 tests in 22 files. Sanitized allocator tests exercised 1,024 occupied native sample records with no spare page, plus separate cases with all 32 or 64 recording identities occupied. They refused capture until the matching retirement proof, then reused the exact extent. These are distinct limits. None of those host tests loads 1,024 Sketchbook recordings in the coupled emulator.

## Reproduction

Use the disposable saved project and offline build in [finding 182](182-sketchbook-resident-playback.md) and the writer procedure in [finding 183](183-sketchbook-resident-recording.md). Enable `SB_PROJECT_RESIDENCY` and `SB_PROJECT_CAPACITY` in the scratch ColdFire build and both live-samples DSP sources. Also enable `SB_PROJECT_CAPACITY` in the DSP voice build. Leave the wide lookup flag absent. Set `SKETCHBOOK_CAPACITY_TRIAL=1` for every run. Use a fresh `SKETCHBOOK_RUN` each time.

The writer starts with 32 distinct files. For subsequent boots unset the write flag, set `SKETCHBOOK_RESIDENT_REOPEN=1` and `SKETCHBOOK_RESIDENT_AUTO=1`, and point `SKETCHBOOK_RESTORE_CARD` to the writer's `timing/resident-saved-card/card.img`. Preserve the overlay, native project JSON and recorded planes alongside it. Use the same `solo-start.manual.device.test.ts` command with only the additional switches for one row.

| Case | Additional environment |
| --- | --- |
| Native OFF or BUF reassignment | `SKETCHBOOK_RESIDENT_RECLAIM=off` or `SKETCHBOOK_RESIDENT_RECLAIM=1` |
| Two native projects | `SKETCHBOOK_RESIDENT_RELOAD=1 SKETCHBOOK_RESIDENT_ABA=1` |
| Long voice during LOAD | Both project flags above plus `SKETCHBOOK_RESIDENT_TAIL=1` |
| Restore 48, record and replace | `SKETCHBOOK_RESIDENT_FULL=1` |
| Cold restart after replacement | `SKETCHBOOK_RESIDENT_FULL=reopen` using the preceding run's saved card |

| Image | SHA-256 |
| --- | --- |
| Stock 1.17 | `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5` |
| Expanded, prior to reclamation | `14adc68f06ab845295aec07a1246d7475c23f977e867918869dc161d9416ccd2` |
| Expanded, with reclamation | `e4a1f2bc20e8d772d44dda574673d61bf75cc35ae73c4a76945bcc0046c118f3` |
| Default control, reproduced byte for byte | `1a0bd42fa4ea516ecc20ba94e396bec3942f20641cbde2ae4d5db9889a65bd34` |

Preflight found only MAIN OS and DSP changed. Bootstrap, updater, metadata and boot data matched stock. No hardware transfer or listening test was performed.

## [O] Next checks

- Interrupt an in-flight file or link commit with a native project switch. Verify the destination, the old saved map and the next available extent in the guest.
- Repeat long captures against fragmented native sample RAM in the emulator. Measure the largest allocatable extent as well as total free bytes.
- Widen generation ownership, restore, gain and retirement together. Exercise the proposed 1,056 recording identities and measure restore throughput, first-hit timing and DSP load before increasing the integrated limit. Audio duration and native samples still constrain capacity.
- Keep the prior physical first-load DSP stop and simultaneous Capicola playback open.
