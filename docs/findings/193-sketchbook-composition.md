# Recording and editing a two-pattern sketch

Digitakt II OS 1.17, Core 0.14.2, Sketchbook 0.6.0, 18 December 2026. The project experiment uses the 128-take build on `sketchbook/project-residency` at `760685424` with local changes. The default module keeps takes in RAM.

## [D] Native pattern copy

On the previous project image `40d015ec8b7ed169`, copying A01 with FUNC + RECORD, selecting A02 and pressing FUNC + STOP copied the native machine. A02 gained REPITCH but no Sketchbook recording. Returning to A01 recovered the first link. A native project save left one pattern map on the card.

The new code follows the OS whole-pattern clipboard operations described in [finding 121](121-project-kit-storage-dt2-1-17.md). Only the kit-sized part of each transfer can capture or apply Sketchbook references. The saved source map, project session, current kit and destination must still agree. The storage worker replaces the destination map and shares existing audio. Editing the destination can then change its references independently. Temporary BUFs have no file to copy. The gesture leaves a RAM recording temporary.

## [D] From a live session to two saved patterns

On image `eec4dab899a82194` (SysEx SHA-256 prefix `2ab85ca8eab7027e`) with trial tool `2adb96a3b5ed9268`, a new project in slot 001 went through three MAIN recordings. **SONG + TRIG 2** kept the first. **TRK + SONG** kept the second on T9 with BUF 2 highlighted and BUF 1 linked to the track. T16 followed the third recording. The rolling check covered 135,584 stereo frames and 19 step edges during recording and both freezes. Pattern editing and project save were tested with transport stopped.

On T16 the test chose the first take from SRC, changed ONESHOT to REPITCH and explicitly chose the same take again on REPITCH. The OLED showed **A OFF** immediately after the machine change, then **S1** on reselection. The raw assignment still held 21. The [route check](../../runtime/platform/live-samples/src/cf/resident-routes.inc) also requires the current machine to match the one that owns the assignment. Rechecking both source channels, the playing voice addresses and nonzero output proved playback after reselection. [Finding 194](194-sketchbook-workflow.md) covers the later fix.

After the native paste, A02 T2 played the first take. Selecting the second take there changed only the copy. Back on A01, T2 played the complete first recording. **FUNC + SETTINGS**, then **YES**, saved the native project. The card contained exactly two Sketchbook audio files. Both pattern maps matched the project name and stamp `351171EE`. The complete A01 map was byte-identical before the A02 edit and after the project save.

| Pattern | T2 · ONESHOT | T9 · ONESHOT | T16 · REPITCH |
| --- | --- | --- | --- |
| A01 | Take 1 | Take 2 | Take 1 |
| A02 | Take 2 | Take 2 | Take 1 |

All six native sample slots were zero. The two recordings contained 14,118 and 7,059 frames per channel. The card check compares each saved reference's file ID, frame count, hash and full reference bytes, along with the machine in each native kit.

## [D] Reopening both patterns

Two separate guests used exactly the first guest's card and overlay. The first used the original image. The second used image `0a1bffc3cdf1e325` (SysEx SHA-256 prefix `d9fe58bb0c918171`) with the RAM contention change below. Both boots retained the original card's system package `99ec76a0ea93ba99` and tool. The separate [Capicola test](190-sketchbook-initial-load.md) exercises package `6aa54581c3025f95`.

With Sketchbook closed, each guest loaded slot 001 through the OS. All four BUFs were empty. Each guest restored exactly two takes in 90,112 bytes. The T2 SRC screen showed S1 on A01 and S2 on A02. The test compared every source frame on both channels, both playing voice pointers and finite nonzero stereo output for T2, T9 and T16 on each pattern, then T2 again on A01. All seven checks passed on both guests.

On a separate one-take card, native LOAD held the sample memory reservation at the instant the first Sketchbook read requested it. The older image returned −104 on the first attempt. The new [reader](../../runtime/platform/live-samples/src/cf/restore-stream.c) retains the same stream and yields while the allocator explicitly signals temporary contention, for at most 512 waits. Other errors still fail immediately. The same recording then restored all 14,118 frames in 57,344 bytes with no rejected native sample loads. The two-take card did not reproduce this timing conflict.

## [D] Ordinary Save after LOAD

On the one-take card, an ordinary Save after LOAD changed the project listing stamp from `351171EE` to the in-memory `56650DAA`. The active slot, name, project, kit and session remained the same. The track still worked in RAM. The next paste on image `0a1bffc3cdf1e325` reached the clipboard worker but failed with stale owner −107. This is a different failure from LOAD contention.

The [same-slot save handler](../../runtime/platform/live-samples/src/cf/resident-save.inc) observes a successful native save of an idle, identified project. It checks that the slot and full name still match, the project is still active and the new directory stamp equals the previously observed live stamp. The worker checks all 128 possible destinations for conflicts, then copies the populated pattern maps with their file references and ID counters. It changes the active owner only after all those writes succeed. Old maps and audio remain on disk. Switching to another project or encountering an existing destination can prevent the change.

Seven [host cases](../../runtime/platform/live-samples/tests/resident-slot-save-host.inc) cover A01, A02 and H16, a project with all 128 patterns populated, two kinds of destination conflict, retry after a partial write, a competing edit during retry and a change of owner. The tests compare all original sectors and check that only two audio files exist. The in-memory retry record is lost on restart. Power loss during this sequence can leave only part of the new set on disk.

On the same unmodified two-pattern card, both the control and the revised image completed native LOAD and a second Save. The control saved the new stamp but left both maps attached only to the old one. Image `428053b8e98af7b5` checked 128 destinations, wrote the two populated maps under the new stamp and reported success once. Both old sectors remained byte-identical. The new maps retained all track references and counters. The next native paste copied A01 to A02. Only the new A02 map changed. T2 played take 1 with the correct 14,118 frames and both stereo voices. The two filenames and their content hashes remained unchanged. This test ended after the paste. It did not boot a third time.

## [D] Protecting the last successful save

A conflicting freeze could queue a deletion before rejecting the replacement. The host test saves a take in A01, starts a different edit in A02 and tries to keep the A01 recording on A02 T2 while the edit writes. The new guard refuses the conflict up front. A late rejection cannot remove T2's prior file. The test drains the worker and checks the whole prior track entry.

A short or mismatched audio receipt leaves the immutable take available to **FUNC + RIGHT** under a fresh filename. If the audio has already verified, a recoverable write failure retries only the link. A conflict with a newer project map requires a fresh read.

In the full-bank emulator trial on `40d015ec8b7ed169`, a test-only storage switch stopped link writes after the new file reservation. The complete 24,000-frame capture reached the drive. The panel state was RETRYABLE with write error −57. The on-disk A01 T2 still used file 17. All nine pattern maps matched their previous contents except for the reservation counter and map revision. After **FUNC + RIGHT**, T2 used file 129, one additional audio file existed and the stereo samples matched the recording. This replaced one exclusive reference in a full 128-take project. The file ID can exceed the number of linked takes.

Starting a separate guest from the card captured **before** retry restored all 128 linked takes without opening Sketchbook. T2 played the prior file 17. Both decoded channels matched all 24,000 frames and both voices pointed to those channels. File 129 was still on disk and unattached. Pending retries are held in RAM, so restarting does not finish a pending replacement.

## [D] Reproduction

Use the [combined profile](../../runtime/platform/live-samples/README.md#combined-stretch-profile), a fresh scratch card and the [native gesture test](../../modules/tool/machine-lab/sketchbook/README.md#two-boot-persistence-trial). The tests use `solo-start.manual.device.test.ts`. Keep the 128-take project Core paired with its project tool. The first boot creates a named project in slot 001. Never use a real card.

- For the two-pattern test set `SKETCHBOOK_GESTURES=1`, `SKETCHBOOK_HANDOFF=1`, `SKETCHBOOK_ROLLING=1`, `SKETCHBOOK_COMPOSITION=1`. For the second guest keep composition on, unset the gesture and rolling flags, set `SKETCHBOOK_RESIDENT_AUTO=1` and use the first guest's `timing/composition-card/card.img` as `SKETCHBOOK_RESTORE_CARD`. Retain its neighboring overlay and comparison files.
- Run the second guest again with `SKETCHBOOK_RESAVE=1` on another fresh copy of the original card. This performs a native Save, reads both revisions of both pattern maps and pastes A01 onto A02 again. It compares the untouched A01 map and plays the pasted T2.
- To test a failed link, add `SKETCHBOOK_SAVE_CUT=link` to the [full project recording trial](186-sketchbook-bank-128.md). To test a restart before retry, set `SKETCHBOOK_RESIDENT_FULL=reopen`, `SKETCHBOOK_SAVE_CUT=reopen` and supply the first guest's `timing/before-retry/card.img`. The interrupted save uses the test harness's existing store failure simulation. The recording and retry use panel inputs.

## [D] Build checks

The same-slot Save build is image `428053b8e98af7b5` (SysEx SHA-256 prefix `09fde7da04f40d75`). Its RAM-only counterpart is `87a20a6df99ff359` (`99603d93845283a6`). Both passed verification and preflight against Digitakt II OS 1.17, stock SHA-256 `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5`. Only sections 3 and 7 changed. The bootstrap, updater, metadata and boot data were identical to stock. Both linked receiver checks covered 118 pages and eight rejected transfers. The focused host and DSP suite passed 269 checks across 22 files. The two TypeScript checks and the machine routing sweep passed.

## [O] Scope

This is emulator and host evidence. A simulated failed write and a cold boot from its captured card do not establish behavior at every possible instant of physical power loss. Unreferenced files are retained. See [finding 190](190-sketchbook-initial-load.md) for the separate startup investigation.
