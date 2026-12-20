# Sketchbook at 128 saved takes

Digitakt II OS 1.17, DigiKit Core 0.14.2, Sketchbook 0.6.0, branch `sketchbook/project-residency`, base `760685424` plus local changes. The combined build includes Capicola support. Only Sketchbook was selected.

## [D] Bank size and memory

The opt-in build holds **128 distinct saved takes across the project**. All 128 patterns can reference them across 16 tracks each. Sharing the same file costs one entry. Recordings use private selectors and share the 392 MiB sample pool with native audio. Long takes, fragmentation or active readers can exhaust RAM before the bank fills. The ordinary build, stock sample banks and SBL2 file format are unchanged. A visible bank of 128 entries in the SRC picker remains separate UI work.

There are 160 internal recording identities. In addition to the 128 restored files, there is space for four live buffers, sixteen session freezes and twelve additional holds such as retiring voices. This reserves metadata only. Compared with the [64-take profile](185-sketchbook-practical-capacity.md), linked MAIN expansion rose from 611,096 to 619,624 bytes and DSP L2 from 662,664 to 665,480 bytes. The 128 saved sources occupy private values 21–148 (selectors `0x415`–`0x494`). The separate 1,024-selector experiment stays disabled.

All 2,048 host pattern and track combinations were exercised. On an isolated SHARC run with 128 short stereo sources, a lookup took 19 instructions, the tested wet gain path at most 252, a restore page at most 10,314 and a close event at most 7,854. Closing all 128 including two quiet scans per release took 1,858,624 instructions. These counts do not predict physical LOAD times.

## [D] Pressure and project ownership on the host

- With simulated native allocations the allocator agreed with a separate page bitmap on 8,192 requests, including 3,110 refusals. A 30-second stereo recording needed 5,767,168 contiguous bytes. Two gaps totaling 6,160,384 bytes could not hold it. After the intervening reader and worker released the audio, a 6,356,992-byte gap admitted the same request.
- A separate test filled all 160 identities and kept 158 in place through 65,374 maximum-length replacements. Stale replies could not release a reused stereo extent. All 160 identities drained. The boot-wide transport token still stops at 65,534. Captures and restores both spend tokens. With 127 tokens left, restoring 128 files failed at the last file, published no routes and released the partial bank on project clear. A fresh boot is needed after exhaustion.
- The directory rejected a 129th distinct saved file before allocating audio. Replacing a sole reference or sharing a file remained legal. Two tests switched between full projects 16 times each, first after the verified export receipt and separately with the link write queued. Both kept the previous link and filename reservation. A completed file can remain unreferenced. These use simulated storage and DSP replies.

## [D] Coupled emulator

The mixed-RAM test loaded 33 saved takes alongside a four-second stereo native sample shared by slots 1 and 2. Selecting OFF on T2 left the ringing audio protected. An eight-step capture skipped its released 98,304-byte gap. A four-step capture then reused both addresses with token 35 in place of 2. Both native references, the 770,048-byte allocation and all 768,000 PCM bytes survived. The remaining contiguous free space was 409,600,000 bytes. Near-exhaustion was exercised separately on the host.

The full-bank card used nine link sectors across A01–A08 and H16, with 118,976 stereo frames. Most files contained only 512 frames. Two runs stopped at the original six-second test boundary. The switch run had committed 126 files with no error and no published route. The revised test has a bounded wait for 64 completed files and a second bounded wait for the restored state and published A01 route. A project change separately checks outgoing releases. Each stage retains a six-second emulated limit, with the test runner's outer guard scaled for two halves. Firmware timeouts and watchdogs are unchanged.

With the panel closed, the first observation after returning from the native menu and selecting SRC already showed 29 commits. The 64th was observed 3,240 DSP blocks later. A01 became playable after 9,300 blocks (6.20 emulated seconds from that observation, 20 ms polling). This excludes the earlier part of loading. At 64 the route was still closed. The completed bank used 489 reader steps and held 1,253,376 bytes. These are emulator observations on a short-file fixture.

A four-step MAIN capture used live identity 129 and raised usage to 1,351,680 bytes. T9 followed the live buffer. Freezing to T2 replaced its exclusive link to file 17 with file 18. All 96,000 PCM bytes matched the recording, only A01 changed and the old allocation retired, returning usage to 1,253,376 bytes.

A new emulator boot restored all 128 files with 128 unique tokens and 256 distinct channel addresses. Every stereo plane matched, including both 48,000-byte T2 channels from the previous run. The RAM-only T9 link was gone. The inspected native slots remained zero. The panel stayed closed.

PLAY ran A01 → A02 → A01 uninterrupted. At each switch the first T16 attack and the next repeat were at the same offset on each channel (−32 left and −48 right in sample frames relative to the grid anchored to the first attack). T15 continued across the downbeats. The project reader counters, allocation count and bytes held were unchanged. The separate stopped T2 and A02 T16 triggers also read the intended stereo addresses. This checks a playing pattern change within one ready project. Loading a different project has a separate drain and restore interval.

The full A → B test confirmed native LOAD during an eight-step T2 save, after 33,280 bytes had been written. The old export ended with `DK_IO_E_CANCELLED`, no live job and no change to the audio listing. A01 kept its old T2 file 17. Only the reservation and revision advanced (17 → 18 and 5 → 6). The other 17 link sectors were unchanged.

After the menu returned, 84 outgoing allocations still held 892,928 bytes. At 64 the allocator held 729,088 bytes. At zero all bindings had cleared. Playback remained disabled at those observations. The interval after menu return was **13.84 emulated seconds** on this fixture, split into 5.22 for the remaining drain (7,830 blocks) and 8.62 for discovery and restoration (12,930 blocks). This excludes time in the menu and does not establish hardware latency. All 256 channels matched B's expected sources. B restored at the original 1,253,376 bytes. T2 reused both addresses with token 131 instead of 2 and played B's distinct audio.

B immediately reused both addresses from the cancelled recording with token 258 in place of 129. It independently reserved file 18. The only new file was `Sketchbook/SILVERREED-A01-BUF1-00000012`. All 192,000 PCM bytes matched B's recording. Only B's A01 link changed during that save. Its old T2 allocation retired. The count returned to 128, holding 1,351,680 bytes because the new recording was twice as long.

An intentionally overfull project added a single extra file in A03. The last H16 reference then exceeded the directory limit. The guest scanned 128 maps and returned `DK_LIVE_E_IDENTITIES` (−102) with zero opens, reader steps, allocations or published routes. Loading a valid project in the same boot advanced the epoch from 3 to 4, restored 33 files in 475,136 bytes and played its own T2 stereo recording. The panel stayed closed.

## Reproduction and checks

Use the 33-take writer card, overlay, native identity and comparison planes from [finding 184](184-sketchbook-project-memory.md). Follow the automatic reopen setup in [finding 185](185-sketchbook-practical-capacity.md). Define `SB_PROJECT_CAPACITY=1` and `SB_PROJECT_128_TAKES=1` for live samples, hooks, readback and DSP voice. Also define `SB_PROJECT_RESIDENCY=1` for live samples, hooks and readback. Leave `SB_PROJECT_64_TAKES` and `SB_PROJECT_WIDE_ROUTES` undefined.

Run `solo-start.manual.device.test.ts` with `SKETCHBOOK_CAPACITY_TRIAL=128` and separate disposable output directories. Start each case with its listed switches only, in addition to the automatic reopen setup.

| Case | Additional environment |
| --- | --- |
| Mixed native RAM | `SKETCHBOOK_RESIDENT_RECLAIM=off SKETCHBOOK_RESIDENT_GAPS=1 SKETCHBOOK_RESIDENT_STOCK=1` |
| Record and replace at capacity | `SKETCHBOOK_RESIDENT_FULL=1` |
| Cold boot from the preceding saved card and PLAY | `SKETCHBOOK_RESIDENT_FULL=reopen` with `SKETCHBOOK_RESIDENT_RELOAD` unset |
| Refuse an overfull project and load a valid one | `SKETCHBOOK_RESIDENT_FULL=overflow SKETCHBOOK_RESIDENT_RELOAD=1 SKETCHBOOK_RESIDENT_ABA=1` |
| Interrupt a save during LOAD and save in B | `SKETCHBOOK_RESIDENT_FULL=pair SKETCHBOOK_RESIDENT_RELOAD=1 SKETCHBOOK_RESIDENT_ABA=1 SKETCHBOOK_RESIDENT_INTERRUPT=resume` |

The 22 focused host and DSP files passed 217 tests. The five successful emulator runs took 5.5 minutes for mixed RAM, 8.6 for recording, 8.6 for cold playback, 7.3 for overflow recovery and 19.6 for the interrupted save (host wall time, overlapping). Two independent 128 builds produced identical images. The ordinary control and earlier 32, 48 and 64 profiles each reproduced their previous images. The stock bootstrap, updater, boot data and metadata matched stored and decoded. Only MAIN OS and DSP differed from stock.

| Image | SHA-256 |
| --- | --- |
| Stock OS 1.17 | `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5` |
| 128-take experiment | `9ada4fb5d2562c942666915d2b4e8e654a182a8cb2b865d39d5b71fa3312a958` |

## [O] Next checks

- Measure project readiness with longer takes and little contiguous sample RAM left. Verify safe refusal and recovery after a native release.
- In the guest, interrupt a completed export before link publication. Check the prior track and account for any unlinked audio. Power loss during commit remains untested.
- The physical first-load DSP stop remains unresolved. No transfer, hardware qualification, simultaneous Capicola playback or listening test was performed.
