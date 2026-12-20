# Keeping a take through edits

Digitakt II OS 1.17, Core 0.14.2 and Sketchbook 0.6.0, 18 December 2026. These tests used local changes over `760685424` on `sketchbook/project-residency`. The default module uses RAM. Saving takes with projects is still opt-in.

## [D] Pick another machine and play immediately

[Finding 193](193-sketchbook-composition.md) caught a silent track after switching ONESHOT to REPITCH. The track still knew the take, but its saved machine ID belonged to ONESHOT. Sound locks can temporarily produce the same mismatch.

The [chooser wrapper](../../runtime/platform/live-samples/src/cf/machine-choice.c) observes the explicit kit setter call at `0x40061830` in [the OS 1.17 machine chooser](150-machine-and-filter-setters.md). It runs the native setter once. Afterward it checks that the same active kit, assignment revision and track still own a supported source, that the selected machine is present and that the normal sample slot is zero. Only then does it update the machine used to play the take. The track keeps its trim, recording and file references. Parameter locks and sound locks stay native.

- **Live.** On RAM image SHA-256 prefix `f25f5f412d7b892e`, YES followed by a TRIG linked BUF1 to T2 through T5 before any machine changes. GRID, REPITCH, WERP and STRETCH played the first recording and then followed the next one. Both recordings had 28,236 frames per channel in different DSP buffers. STRETCH also played with Capicola on. Choosing sample 001 on GRID restored the stock source. The stock descriptor table stayed unchanged.
- **Saved.** On the [two-pattern card](193-sketchbook-composition.md) with image `efc165e4c5c20346`, T2 showed S1 both before and after changing ONESHOT to REPITCH. The test triggered T2 directly, then on A02 and again on A01. It compared both channels against the original recordings, checked both voice pointers and measured finite, nonzero stereo output. The three lengths were 14,118, 7,059 and 14,118 frames. The saved card reports matched before and after. That run did not save the new kit. It reused the card’s existing system package `99ec76a0ea93ba99` and tool `2adb96a3b5ed9268`.
- **Frozen.** On RAM image `c2a8dae774b005d6` with tool `547fabe33278684f`, SONG + TRIG 5 put the first recording on T5. Changing ONESHOT to STRETCH showed F1. T5 played that recording with stock stretch and Capicola. After replacing BUF1, it still played the first pair of 28,236-frame channels. The live buffer had a different generation and different addresses. No stall or underrun was recorded. Host checks extend to F16, refused and competing setters, stale pickers, default slots, locks, trim and reference counts.

Use `SB_MACHINE_CARRY=1` in the [RAM machine fixture](../../runtime/platform/live-samples/tests/buffer-machines.manual.device.test.ts) without the SRC picker or overlap flags. Add `SB_FROZEN=1 SB_MACHINES=stretch` for the frozen case. Use `SKETCHBOOK_SWITCH=1` on a separate second boot of the [composition fixture](../../runtime/platform/live-samples/tests/composition.ts) with its original card, overlay and captured PCM.

In the repeat RAM test on `427bc38226b3a05a` the fixture also checked the BUF1 pixels on all four screens after the temporary sequence-clear message disappeared. The independent project run on `b9e43a762c4d1fb8` with tool `a9698a49bcd60492` recorded three passes and kept two with SONG + TRIG and TRK + SONG. The 135,584-frame capture covered 19 step edges. With transport stopped, T16 showed S1 and played the original take directly after switching to REPITCH. Whole-pattern copy, an independent A02 edit, playback of the original A01 and native Save completed with two files. There were no watchdog stalls or audio underruns in either run.

## [D] Recheck before freeing RAM

The F-row hint and the shortcut now use the same checks. FUNC + LEFT and YES each refresh the current kit and check whether the recording still backs a live buffer or is on the clipboard. The Core still checks ownership and active readers. The [panel test](../../modules/tool/machine-lab/sketchbook/tests/panel.c) changes the last track, makes the kit unreadable and reconnects the live recording between the prompt and confirmation. All three stop the release.

**NO TRACK** covers only current kit defaults. Freeing RAM leaves saved files on the drive. An unsaved recording can be lost when release succeeds.

## [D] Which project owns the takes

The [ownership test](../../runtime/platform/live-samples/tests/project-ownership.ts) uses `SKETCHBOOK_OWNERSHIP=1` for a separate second boot of the composition card. It requires an empty slot 002 and checks actual saved sectors independently of the active kit. Only use a disposable copy. This test includes a native CLEAR.

On the previous project image `09fde7da`, **Save Project As** into slot 002 left slot 001 on stamp `351171EE`, copied the active stamp `56650DAA` to slot 002 and lost the current route with error −107. The original files remained. A rename to IMAGINARY left unused bytes from REMEDIAL CABLE after the terminator. CLEAR changed the listing to NEW PROJECT, retained the stamp and left the working project name in memory.

The [new handler](../../runtime/platform/live-samples/src/cf/resident-manage.inc) requires a native Save As from the open project to a verified empty destination, or a confirmed rename of the open slot. It validates the listing and working copy before queuing the [map transfer](../../runtime/platform/live-samples/src/cf/resident-save.inc). The worker checks all 128 destinations and copies only populated maps. The original project, audio and historical maps stay in place. The active owner and the queue for the next freeze both follow the new project. A name ends at its first zero byte, or at 16 bytes for a full-length name.

An initial test on `b9e43a762c4d1fb8` confirmed two new maps and the original two files on Save As. It failed a raw name comparison on rename. The saved slot ended in `IMAGINARY\0ABLE`, while the maps ended in `IMAGINARY\0` followed by zeros. The independent file review found both new maps under IMAGINARY. The revised guest and test reader compare the visible name. The slot and revision must still match.

A verified single-slot CLEAR requests a [hold](../../runtime/platform/live-samples/src/cf/resident-hold.inc) for that slot and stamp. A matching name alone can otherwise revive an old project. The serial worker adds one byte in `sketchbook/cleared/SSSSSSSS-II.hold`, with eight hexadecimal stamp digits and a two-digit zero-based slot. The in-memory block starts immediately and survives project changes. A failed write retries. A completed marker prevents reopening the same slot and stamp after reboot. An adjacent slot with that stamp or a fresh revision in the same slot remains eligible. These cases, including a failed write and a simulated reboot, were checked on the host. A power loss between native CLEAR and the completed marker can still lose that protection.

### Save As, rename and edit in the coupled emulator

On `fa0c3f4c037b154b`, saving to slot 002 preserved the reference bytes for both patterns. Renaming the open copy from REMEDIAL CABLE to IMAGINARY kept those references. Pasting A01 on A02 changed T2 in the copy to take 1. The original project's A02 still used take 2. Both of slot 001's maps and both audio files were unchanged. Both T2 voices read the 14,118-frame recording. The 13,120-frame stereo capture had finite, nonzero output on both channels. All these second-boot runs used the original card's tool and system package.

The final CLEAR assertion on this image failed. The OS listing showed NEW PROJECT, but route 2 remained active and no hold had been requested. The MANAGE command can use the vector path even when just one slot is selected. The [additional wrapper](../../runtime/platform/live-samples/src/cf/pattern-copy.c) observes the individual card write called through the operand at `0x400a139a`, after the OS refreshes the listing. It preserves the native return. The host test checks that a failed write or a listing that still contains a saved name cannot trigger this action.

### Retest CLEAR with a client and without one

The edited-card snapshot had a DigiKit selection counter of two after two short boots. This is the [safe mode threshold](../../runtime/core/sdk/src/gen_abi.rs). The [usual counter reset](../../runtime/core/src/rs/src/safe_mode.rs) follows 30 seconds of stable UI time. A rapid series of cold loads from early captures can therefore leave the recorder inactive. The selection still named Sketchbook. The test used the saved counters as found and inspected the actual route and client before drawing playback conclusions.

On a ColdFire-only clone, `fa0c3f4c037b154b` missed the vector CLEAR. Image `daade754865d66ec` saw it but left one marker pending. The [Core tick](../../runtime/platform/live-samples/src/cf/service.c) now processes a pending CLEAR even if the recorder has no client. Image `172c76194bebbea7` completed the marker without opening a session. A separate read of the resulting card found the slot 002 hold for `56650DAA`, four old maps covering both former names, two active maps on slot 001 and both original files. The directory warning remained. This ColdFire-only run had no active route or audio to verify.

The coupled emulator also started with no route on the counter-two card. It reproduced the missed command on `fa0c3f4c037b154b` and the pending marker on `daade754865d66ec`. In a separate coupled run of `172c76194bebbea7`, a fresh clone of the original two-pattern card started with a counter of one. The recorder was active and T2 used take 1. Confirming CLEAR on slot 001 changed the listing to NEW PROJECT, removed the active route and wrote `sketchbook/cleared/351171EE-00.hold`. The card still held both recordings and both original maps. The reader treated all six track references as historical and retained both files. The final counters showed no stalls, missing DSP blocks or audio underruns. This was a targeted CLEAR test. The whole sequence from Save As to CLEAR has not run on a single final build.

### Rename timing

The prior image `09fde7da04f40d75` recorded one main-loop stall between the Save As and Rename screenshots. The watchdog fired at one second and the loop resumed 391 ms later. The sampled instruction at `0x400cd574` is in stock code. A single sample cannot show what caused the gap. Both subsequent coupled project runs recorded one stall each and zero underruns. Their tests stopped at earlier assertions before the end-of-run event check, so the counters alone cannot assign their stalls to a particular command.

Unmodified 1.17 renamed the same slot on a clone of the two-project card without a stall in a ColdFire-only boot. In a coupled stock session the stock startup snapshot could not see those slots. Save As and Rename on a fresh disposable card also completed without a stall. The coupled stock and Sketchbook recordings used different starting states. This leaves the timing issue open and does not establish a connection to the separate [first-load DSP report](190-sketchbook-initial-load.md).

## [D] Review files across projects

Use the [offline review guide](../../runtime/platform/live-samples/tests/take-review.md) with the matching card and overlay from a stopped guest. The reader examines all native project slots, boot and working copies, kits, sounds, both store headers and the files in the managed directory. It has no write operation. It cannot see unsaved activity in a running sampler.

The six-card check included two saved projects with three different paths numbered 17. After an interrupted save, 128 files were linked and file 129 was reserved for a possible retry. After retry the link to 129 was present, and only the earlier A01 file 17 was flagged for manual review. A02 file 17 remained in use. The overlay digests and file metadata were unchanged by review.

Three of these snapshots had a filesystem warning. After native directory creation the new directory's inode field at +8 contained 4. The root listing identified it as directory 4 under root 2, and its own entries read `.` = 4 and `..` = 2. The existing reader warns about the parent field. The report includes that warning, identifies links and blocks cleanup suggestions until the discrepancy is resolved. No recording was deleted.

## Checks and limits

The final checks passed 280 host and SHARC tests across 22 files, 17 sanitizer cases and 14 Rust review tests. Preflight compared project image `172c76194bebbea7` and RAM image `66284e40f6ffa2b6` to stock OS 1.17 SHA-256 `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5`. Only MAIN OS and DSP changed. The bootstrap, version metadata, updater and boot data matched stock. Both simulated receiver checks completed all 118 pages.

The shorter transport check above does not establish uninterrupted playback through 128 consecutive panel freezes. Listening, physical DSP and SPI timing and the first-load reboot still need separate checks.
