# Sketchbook at 64 saved takes

Digitakt II OS 1.17, DigiKit Core 0.14.2 and Sketchbook 0.6.0, 18 December 2026. This continues [finding 184](184-sketchbook-project-memory.md) on `sketchbook/project-residency` after `760685424`. The Core includes Capicola STRETCH support. The emulator selected only Sketchbook.

## Working limit

The next opt-in profile holds **64 distinct saved recordings per project**. Any number of eligible track links can share a recording within the existing 128 patterns and 16 tracks. A 96-entry recording table also has room for four live buffers, sixteen session freezes and twelve other recordings, such as a take whose last note is still playing. Shared audio needs only one allocation. The ordinary build is unchanged.

Audio length and stock samples still determine what fits. Each 48 kHz stereo recording occupies four bytes per frame plus 96 bytes, rounded up to an 8 KiB page. At 120 BPM in 4/4, 64 four-bar loops use 94 MiB of the shared 392 MiB. The same material at 128 takes uses 188 MiB. Even shortening every take to one bar would put 1,024 takes at 376 MiB before native samples or new recordings. These are calculated budgets. The 1,024-selector fixture stays available for research.

## [D] Cost of closing the project

The largest individual close event in this comparison took 7,854 rig instructions at 128 restored files. Each fixture restored 512-frame stereo files into descending pages, checked both gain pointers and every selector, then released the files in reverse order. Each release included a close event and two quiet scans.

| Saved files | Recording identities | Peak restore page | Peak close event | All close events and quiet scans |
| ---: | ---: | ---: | ---: | ---: |
| 48 | 64 | 9,226 | 3,502 | 470,808 |
| 64 | 96 | 9,546 | 4,462 | 693,792 |
| 128 | 160 | 10,314 | 7,854 | 1,858,624 |

All three profiles used 19 instructions per private lookup and at most 252 for the tested gain path. The full 128-file close required 2.68 times the aggregate instructions of 64. These are isolated SHARC counts on a fixed sequence of requests. The 48 and 64 rig builds had identical DSP object sections, symbols and relocations to the corresponding integrated builds. The 128 profile was a scratch build. No device latency or load-time ratio follows from these counts.

## [D] RAM and recording at capacity

The coupled emulator scanned 128 maps and restored 64 distinct files in 297 reader steps on a short-audio fixture. Both channels at the final H16 descriptor matched. MAIN recorded four steps into BUF 1 using identity 65. T9 played the live buffer and T2 froze the same audio. The new file matched all 96,000 PCM bytes. Only A01 changed. The other four link sectors and previous audio files survived. Memory rose from 729,088 bytes to 827,392 and returned to 729,088 after the old exclusive T2 recording retired. This is a replacement at capacity. A new 65th distinct saved path remains disallowed.

A fresh emulator boot loaded the saved project, then the native menu loaded the same project again. Both visits reported 64 files, 297 reader steps, 729,088 bytes held and zero panel draws. The complete stereo planes for A01 T2 and H16 T15 matched on both visits. T2 reused the two addresses with a new token (2 → 66) as the epoch advanced from 3 to 4. T9's live assignment was gone. A02 T16 still triggered both lanes of its separate recording. This checks two loads on one fixture. It does not establish a long-run leak rate.

The allocator now reports usable free bytes, the largest contiguous gap and the requested extent in probe words 19–21. A successful allocation reports remaining space. A no-fit scan reports the space it found. Read this as the last completed scan. A later release, native edit or project switch can make it stale. Native-only holes below the stock boundary are excluded.

In the sanitized host test a 30-second stereo capture needed 5,767,168 bytes. Two separate 3,080,192-byte gaps could not satisfy it. A delayed reader and worker protected the intervening audio. After release, the joined 6,356,992-byte gap admitted the capture and left 589,824 bytes. Both expanded profiles matched an independent page bitmap on 8,192 requests each, including 3,110 refusals per profile. The fixture also checked 2,304 native sample admissions per profile.

The 64-take emulator build repeated the smaller 33-take OFF case. Removing the last T2 link kept both voices playing until the tail finished. BUF 2 then recorded eight steps (196,608 bytes) elsewhere, leaving a 98,304-byte gap between restored files. The allocator reported 410,468,352 bytes free and a largest gap of 410,370,048. A four-step recording into BUF 1 used the exact old T2 addresses with token 35 instead of 2. Free space then equaled the largest gap. BUF 2, the shared recording and the saved T2 file were unchanged. This card had no native sample allocation. The larger mixed case above ran on the host.

## [D] Saving across edits and project changes

A superseded Freeze to Track could block edits after a kit change. Conversely a newer edit on the same kit could mask a genuine conflict with the stored project owner. The resident writer now checks authorization first and defers a superseded local request. A stale owner or sector revision remains an error. Both regression cases failed before the fix. The host tests also switch projects with an active export and with a committed reservation, link or unlink awaiting its callback.

The 48-take control from finding 184 loaded a 33-take project. A new eight-step freeze on A01 T2 had written 33,280 bytes at native LOAD confirmation. The exporter later stopped with `DK_IO_E_CANCELLED` and no outstanding job. The first project's A01 reservation advanced from 17 to 18 and revision from 5 to 6. T2 kept file 17. All five other sectors were identical, and no audio file appeared or disappeared. After A → B → A the original 24,000 frames matched both channels. The project epochs were 3, 4, 5 and T2 tokens were 2, 36, 69 at the same addresses. This tests a switch during file transfer. Pulling power during a storage commit remains a separate case.

The 64-take build used the same 33-take A/B fixture and cancelled the export at the same stage. After checking all six saved sectors and the unchanged audio listing, B recorded eight steps at both released addresses. The recording token advanced from 34 to 68. The new file `Sketchbook/SILVERREED-A01-BUF1-00000012` matched all 192,000 PCM bytes. B independently used file 18. Only B's A01 reservation, revision and T2 link advanced during this second save. A kept the earlier link to file 17. The old B audio survived on disk, and B returned to 33 allocations.

## Reproduction

Use the 33-take writer card, overlay, native project data and captured planes from [finding 184](184-sketchbook-project-memory.md). Use an independent temporary output directory for each test. Leave the wide route flag absent. For the 64-take experiment enable the following flags together in a disposable build.

| Component | Defined flags |
| --- | --- |
| ColdFire live samples, DSP hooks and DSP readback | `SB_PROJECT_RESIDENCY=1`, `SB_PROJECT_CAPACITY=1`, `SB_PROJECT_64_TAKES=1` |
| DSP voice | `SB_PROJECT_CAPACITY=1`, `SB_PROJECT_64_TAKES=1` |

Use the automatic resident reopen setup from finding 184 for `solo-start.manual.device.test.ts`. Set `SKETCHBOOK_CAPACITY_TRIAL=64` for this profile. Keep `SKETCHBOOK_CAPACITY_TRIAL=1` for the old 48-take control.

| Case | Additional switches |
| --- | --- |
| Replace an exclusive link at capacity | `SKETCHBOOK_RESIDENT_FULL=1` |
| Fresh boot and second native LOAD | `SKETCHBOOK_RESIDENT_FULL=reopen SKETCHBOOK_RESIDENT_RELOAD=1` with the preceding run's saved card |
| Reuse after two capture sizes | `SKETCHBOOK_RESIDENT_RECLAIM=off SKETCHBOOK_RESIDENT_GAPS=1` |
| Interrupt a freeze and return to the first project | `SKETCHBOOK_RESIDENT_RELOAD=1 SKETCHBOOK_RESIDENT_ABA=1 SKETCHBOOK_RESIDENT_INTERRUPT=1` |
| Interrupt a freeze and save in the second project | Same as above with `SKETCHBOOK_RESIDENT_INTERRUPT=resume` |

The focused host and DSP tests passed 187 cases in 22 files. The named cases in `arena.test.ts`, `resident-preload.test.ts`, `resident-capacity.test.ts` and `project-capacity.rig.test.ts` exercise fragmentation, interrupted jobs, maximum occupancy, stereo ownership and retirement.

| Image | SHA-256 |
| --- | --- |
| Stock 1.17 | `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5` |
| Earlier 48-take switch control | `e4a1f2bc20e8d772d44dda574673d61bf75cc35ae73c4a76945bcc0046c118f3` |
| Revised 48-take build | `be161c3c25ff4881887a51b5c2a9b6ccd0cc67a27b77d36a46c77c47609e7786` |
| 64-take build | `4829750aa2420d7c820093ff567101fe9801c8eaefff5855ddad2ff9b3b78e42` |
| Ordinary control | `1a0bd42fa4ea516ecc20ba94e396bec3942f20641cbde2ae4d5db9889a65bd34` |

Both revised profiles rebuilt identically. The ordinary control reproduced the previous image. Preflight found only MAIN OS and DSP changed from stock. Bootstrap, updater, boot data and metadata matched stock, stored and decoded. No transfer to hardware or listening test was performed.

## [O] Next checks

- Fill most of the pool with a mix of native samples and longer recordings in the coupled emulator. Compare the maximum contiguous request with actual capture and safe refusal. Measure readiness and the first triggered note after LOAD.
- Interrupt the interval between a completed file and link publication. Check recovery of the prior map and account for the unreferenced file. Keep the original audio.
- Reconsider 128 only if real projects reach the saved-file limit with enough sample RAM left. Keep the separate physical first-load DSP stop and simultaneous Capicola playback open.
