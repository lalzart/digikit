# Recording and freezing alongside project playback

Digitakt II OS 1.17, opt-in Sketchbook 0.6.0 module, combined Core with Capicola STRETCH support. Only Sketchbook was selected. This extends [the two-pattern playback test](182-sketchbook-resident-playback.md) on `sketchbook/project-residency`. The regular build keeps project residency disabled.

## [D] What survived a fresh boot

The test loaded a saved project and opened Sketchbook on A01. Two patterns shared 17 distinct recordings. With the panel closed, both running switches A01 → A02 → A01 passed the first-hit and outgoing last-step checks. The test then recorded MAIN while the sequencer was running. It stopped the transport before making the assignments.

| Action | Observed result |
| --- | --- |
| Record four steps at 120 BPM into BUF 1 | 24,000 stereo frames at 48 kHz, including T16 and T15. Audio allocations rose from 253,952 to 352,256 bytes. |
| YES then TRIG 9 | T9 played the live buffer. Its previous A01 link was removed. |
| FUNC + YES then TRIG 2 | T2 played F1 using the same block. Both tracks had stock slot zero. Freezing used no additional audio allocation. |
| Inspect the saved card | One additional file, `Sketchbook/<prefix>-A01-BUF1-00000011`. All 96,000 PCM bytes matched the capture. The original filenames remained present. Only T2 and T9 changed in the A01 track list. The A02 map was byte-identical. |
| Load the saved card in an independent boot and open Sketchbook | 18 distinct takes, all four BUFs empty, no session freezes and no A01 T9 binding. The restored T2 audio matched both original PCM planes byte for byte. A02 still referenced the earlier T2 and T9 files. |

A01 T2 and A02 T16 both used file number 17. After reboot, T2 played the new 24,000-frame take (375 and 562.5 Hz), while A02 T16 played its own 9,600-frame take (937.5 and 1,312.5 Hz). The loader keys files by path and checks size and hash. The numbers alone cannot identify a file across patterns.

## [D] Ownership and resource limits

The experimental Core reserves the first 16 DSP descriptors for session freezes and the next 32 for project playback. The two cached maps accept live and frozen edits once preload completes. The storage worker keeps its original destination across a switch. It defers a split cursor and rechecks the saved project before writing. New edits on the other kit wait for that work to finish. The frame producer selects the playback route without waiting for storage.

A separate host regression froze the same BUF into A02 while a different file there already held number 17. This initially produced a conflict. The writer now reserves number 18 in A02 and preserves both original files. The test covers switches before reservation, during export, during link publication and before its callback, plus a changed saved project revision.

The audio pool remains 392 MiB. These host cases used the C allocator, 1,024 synthetic native sample records, 17 project holds and simulated DSP replies. They also passed with address and undefined-behavior sanitizers.

| Case | Result |
| --- | --- |
| 380 MiB of native samples and two separated eight-second gaps | A 16-second replacement failed safely. It succeeded once a contiguous block was available. |
| 128 steps at 64 BPM, 30 seconds of stereo | The allocator refused a replacement one 8 KiB page short. Releasing that page allowed the full 5,767,168-byte allocation. The previous frozen take survived. |
| 17 restored takes, 11 different new freezes and four different live recordings | All 32 recording records were occupied. A new capture returned the session limit with 91,906,048 bytes free. The previous buffer survived. |

The 32 recording records and matching DSP gain entries are shared across these uses. A live buffer and a freeze of that same recording can share one record. Additional playback descriptors alone do not increase the record count. The DSP rig checked capture with 31 project holds, readback of F1 and F16, and retirement while only the last project descriptor still held the block.

| Linked region | Regular Core | Experimental Core | Increase | Capacity |
| --- | ---: | ---: | ---: | ---: |
| ColdFire expansion, bytes | 582,456 | 586,952 | 4,496 | 1,396,736 |
| DSP L2, bytes | 558,128 | 559,232 | 1,104 | 922,756 |

These are linked sizes. They exclude audio and say nothing about real-time CPU use. The regular Core image and system package reproduced byte for byte.

## [D] Reproduction and coverage

Use the saved project, trial module and offline build procedure from [finding 182](182-sketchbook-resident-playback.md). With `SB_PROJECT_RESIDENCY` enabled on both processors, the address difference between `_sb_pinned` and `_sb_pins` is now 1,536 bytes. Use a fresh directory per run. Keep the first run's card, overlay, JSON and PCM planes together. Only the card and overlay enter the second guest.

With the environment from finding 182, run the following from the repository root.

```sh
run_resident_test() {
  pnpm exec vitest run --config tests/regression/vitest.config.ts --project runtime solo-start.manual.device.test.ts
}
export SKETCHBOOK_RUN="$write_run" SKETCHBOOK_RESIDENT_WRITE=1
unset SKETCHBOOK_RESIDENT_REOPEN
run_resident_test
unset SKETCHBOOK_RESIDENT_WRITE
export SKETCHBOOK_RUN="$reopen_run" SKETCHBOOK_RESIDENT_REOPEN=1
export SKETCHBOOK_RESTORE_CARD="$write_run/timing/resident-saved-card/card.img"
run_resident_test
```

The two capture and save runs took 413 and 419 seconds. The separate cold boot used the first run's saved card and took 292 seconds. These are host wall times. The emulator runs preceded the last cross-pattern number reservation fix in `c48d93fa8`. The final fix passed the host regression and combined Core preflight. The focused suites passed 115 host tests and 10 DSP rig tests.

## [O] Next boundary

The trial covers A01 and A02 and still needs the panel opened to preload. It retains restored blocks through the session even after their last track link changes. Test project close and reload with active voices and a pending save before recycling those blocks. Then integrate the larger directory and gain lookup from [finding 181](181-sketchbook-project-residency.md). Verify that another recording can start above 32 distinct takes without a full scan in the audio path.

Long captures near full RAM have allocator coverage only. Hardware timing, the earlier first-load DSP stop and simultaneous Capicola playback remain open.
