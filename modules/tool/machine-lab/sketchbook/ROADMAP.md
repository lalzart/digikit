# Sketchbook development queue

**Current priority.** Continue the [architecture and ownership checks](../../../../docs/findings/202-sketchbook-layout-and-ownership.md).
Keep the [first recording investigation](../../../../docs/findings/201-sketchbook-first-buffer.md)
and first-load reboot parked unless new evidence appears.

**Stabilization branch.** See the [current recovery checks and open reliability work](../../../../docs/findings/198-sketchbook-stabilization.md). The following project-residency notes describe the development baseline.

Build a song by recording into the same four buffers, keeping the performances you like on tracks and immediately recording again. No naming screen, sample-slot choice or manual memory management. The default 0.6.0 module on `sketchbook/next` is RAM only. The opt-in project build is the persistence experiment. Earlier rounds below are historical.

## Before the hardware trial

1. **Check the panel under playback.** Keep the existing gestures. Verify the SAMPLING lamp, recording progress, T9 assignment and cancel, then check the playhead, grid record and stock sampler after exit. Check the actual brightness and color on a device during the trial.
2. **Capture a physical first-load reboot if it recurs.** The [four cold starts](../../../../docs/findings/196-sketchbook-single-os.md) and live activation all passed in emulation. Keep the first fault record, module selection, boot count and both heartbeats. Keep the OS upgrade guard and DSP safe mode enabled.
3. **One local OS file built.** The [verified OS 1.17 image](../../../../docs/findings/196-sketchbook-single-os.md#rebuild-and-check) includes DigiKit, the matched system package, Sketchbook, Capicola, STRETCH renderer service and port. It passed fresh-card, disabled, obsolete duplicate, safe-mode and saved-selection checks.
4. **Rehearse the complete install in the emulator.** Start with a blank card and an existing project. Exercise the native SRC page, a live recording, Freeze, a replacement, playback and a cold reload. Confirm the previous take still plays after reloading. Compare boot behavior with the separate-file build. Verify the bootstrap, updater, boot data and version metadata against stock again before considering a physical trial.

Keep project rename latency and the long 128-gesture playback run off this critical path.

## Playing a sketch

The [two-pattern session](../../../../docs/findings/193-sketchbook-composition.md) covers recording, keeping two performances, reusing a take on REPITCH, native whole-pattern copy and an independent edit on A02. Both patterns played correctly after a cold LOAD with Sketchbook closed. Wait for saves before copying. The [machine change test](../../../../docs/findings/194-sketchbook-workflow.md) now keeps the source through a confirmed change without a second trip to SRC.

1. Start a new idea. Link BUF 1 to T9 and T16. Record several passes without creating files. Audition the current take. Cancel a replacement and hear the previous pass again.
2. Keep T16 with Quick Freeze while a different BUF is highlighted. Record again. T9 should follow the new pass while T16 plays the original. Use Freeze to Track to keep a different pass elsewhere. A cancelled placement must leave the destination and drive alone.
3. **Bank creation.** [The automatic handoff](../../../../docs/findings/188-sketchbook-handoff.md) takes the recorder from an empty project through freeze 17 and on to 128 in the host test. The SHARC rig exercises the same transfer independently. The remaining long check is a single coupled emulator run with 128 real gesture placements and continuous playback. Keep the shorter session for routine gesture testing.
4. Repeat A01 → A02 → A01 with real pattern changes during playback. The stopped copy check saved both native kits, shared two files and kept the complete A01 map unchanged.
5. Throughout, show which track follows a live BUF, which take is kept, what is still saving and how to retry. A restored track must be identifiable even after its session F number changes. A failed save must leave the old saved link intact and the new audio recoverable while in RAM.

**Priority.** Complete the record, keep, reuse and recall sequence first. Keep RAM and project checks focused on protecting that sequence. Defer LOAD speed, larger banks, automatic mute or Swap, and a standalone browser. MAIN still includes the original mix. Assignment alone adds no trigs and changes no mutes. Use the BUF page left of A without taking over a native bank.

## What each gesture should do

| Gesture | Source | Result | Save policy |
| --- | --- | --- | --- |
| YES, then TRIG | Highlighted BUF | The destination follows future recordings into that buffer. | RAM only. Ten recordings create zero files. |
| SONG + TRIG in Sketchbook | BUF selected on SONG down, even if the target uses another one | Freeze to Track. Additional trigs during the same hold share that take. | Save automatically after successful placement. |
| TRK + SONG on the track screen | The active track's own live link | Quick Freeze in place. Preserve the gate and stay on the track screen. | Same save path as Freeze to Track. |
| Hold SONG alone and release, or copy | Highlighted BUF | Keep an immutable take for this session. | RAM only. |
| Assign another sample | Destination track | Remove that track's Sketchbook link. | Leave the saved audio intact. |

The normal module is RAM only. The emulator trial writes frozen takes into a Sketchbook folder on the existing +Drive. Ordinary sample slots and banks A–H remain available. A cancelled placement or failed assignment must never start a save.

## First parallel round

- [x] **Track usage.** Show the active kit's default assignments in the existing RAM list. Distinguish an empty linked buffer, a ready buffer and a frozen take. Show NO TRACK only when the Core can report usage.
- [x] **BUF picker model.** Offer four live buffers and available frozen takes to the left of A on all five supported machines. Retain the original take identity until confirmation and preserve all 1,024 stock selector values.
- [x] **Read frozen audio on the host.** Read a frozen stereo take across multiple packets after its live row changes. Reject stale projects, missing pins and invalid memory. The normal module keeps automatic writing disabled.

The 0.5.2 emulator run played BUF 1 on T9 on all four triggers. After Freeze to Track, the RAM list showed T9 on BUF 1 and T2 on F1. This run used Sketchbook alone on the combined Core.

## Second parallel round

- [x] **Native SRC selection.** In the emulator, LEFT from A opened four live rows and F1. NO retained T9’s original link to BUF 1. YES assigned BUF 2 and then F1 to T9 with sample slot zero throughout. A second run on T1 moved from sample 7 to 8, entered BUF, returned to A and cancelled back to 7. It then switched from sample 7 to BUF 1 and back to sample 1, clearing the link. The native bank strip still points to A. The closed field can still show OFF. Other machines and held-step behavior need device checks.
- [x] **Frozen audio through the DSP.** The isolated DSP test matched 6,140 stereo bytes across three requests. The host test checked that cancellation retains the reader until the DSP confirms CLOSE. The emulator then saved a 14,118-frame MAIN recording during a second recording into BUF 1. Every one of the 56,472 PCM bytes matched the first take.
- [x] **Save and restore policy.** A simulated drive covered repeated freezes, full storage, conflicting names, failed writes, changed destinations and reopening a project. Two tracks sharing a take used one file. The simulated project links are still separate from the emulator file writer.

The SRC trial used Core `18b6f110374bf85a` with the normal 0.5.2 module. The export test used Core `555e018684d527f4`, a disposable card, a test-only filename and a separate module build. Both Cores included Capicola support. Only Sketchbook was selected in these runs. A successful file write proves that audio can be recovered from the DSP. A playable project also needs persistent links and a way to reload the audio into private RAM.

## Third parallel round

- [x] **Save on placement.** On a fresh simulated OS 1.17 card, assigning BUF 1 to T9 left the saved track map empty. Freeze to Track wrote `Sketchbook/EMULATOR-A01-BUF1-00000001` and only T2 acquired a saved link. A 512-byte map in the DigiKit store holds the next ID boundary and up to 16 destinations. It commits the reference after the writer verifies the take.
- [x] **Reopen in private RAM.** A second emulator process started with the first card and its writes. Opening Sketchbook restored F1 to T2, with the normal sample selector at zero. Both channels matched all 14,118 frames (56,472 PCM bytes). The trigger used both restored channel addresses and produced stereo output. BUF 1 was empty and T9 had no live link. The byte comparison covers stored and restored PCM, before the track and master processing.
- [x] **Release a link.** Selecting sample 1 on T2 cleared its RAM binding and saved reference. The map retained the last issued ID and the complete audio file was byte-identical after replacement.

The initial save and restart used combined Core `7d635e87706d6fed`. A second restart with `b337ad114fadf55f` repeated the playback test and checked reassignment. Both used the same experimental module with only Sketchbook selected. The ordinary build, Core `141876deab2b5139`, passed preflight with Capicola support. Its 0.5.2 module is unchanged.

**Scope of the result.** The factory card has no trusted user project. The fixture substitutes a fixed identity and reserves T2. The normal project reader was tested separately with simulated records. It checks the slot, listing stamp, matching names and active pattern and kit. It rejects unknown or cleared projects. A new stamp can leave old links behind. The trial supports one project and pattern per runtime session and starts on opening Sketchbook. Use the [two-boot instructions](README.md#two-boot-persistence-trial) only with disposable emulator data.

## Native project and retry work

- [x] **Use the native project identity.** The guest saved a named project in slot 001 through Save Project As with T2 set to OFF. After a fresh boot the machine started on the factory preset. Load Project restored the named project and opening Sketchbook found its T2 take. The first probe used the previous map format and no project override. Its 14,118 restored stereo frames matched the capture byte for byte.
- [x] **Detect reuse of a slot and stamp.** In that run, the factory preset and the newly named project had the same live stamp, `351171EE`. Loading the saved project generated a different live stamp. The SBL2 reader uses the card's listing stamp, project slot, active pattern and kit, plus the full 16-byte project name. The short audio prefix is for browsing. It cannot authorize playback. Earlier test maps have no stored name and are left untouched.
- [x] **Retry pending writes.** After a recoverable storage error, use FUNC + RIGHT in the panel. A failed audio write retains the pin and requests a fresh file ID. A failed metadata write reuses the verified audio. The host tests cover a full drive, failed reservations, shared destinations and replacement before retry. Power loss ends the retry opportunity.
- [x] **Restore tracks independently.** A missing or corrupt file, a changed destination or an occupied sample slot leaves that track alone. A later valid take can still load. The panel shows the first skipped track and reason. The host tests check two tracks sharing one restored take and confirm that no failed read changes the stored map.

The final native test used Core `170273dcae0de69a` and the opt-in module on both boots. It wrote a single SBL2 record with the exact project name, restored both 14,118-frame channels without a differing byte and played T2 with the sample selector at zero. T9's ordinary assignment was absent. Changing T2 to sample 1 then removed the stored reference and preserved the whole file. The DSP continued running. These two emulator runs took 4.5 minutes each. All 67 focused host cases and the normal combined Core preflight passed. The regular 0.5.2 module remains unchanged. Capicola support was included and only Sketchbook was selected.

### Limits on identity

A slot, stamp and matching name cannot prove lineage after every copy or clear. The [current project trial](../../../../docs/findings/194-sketchbook-workflow.md) follows confirmed Save As into an empty slot and rename of an open project. It preserves old files and records observed clears by slot and stamp. A project recreated with every identifier identical can still be ambiguous after an unobserved clear or power loss before the marker commits. Keep persistence opt-in. Never infer a move from the short prefix or a matching stamp alone.

## RAM reuse, project changes and SRC in 0.5.2

- [x] **Reclaim frozen rows.** The save trial counts occupied F rows and supports **FUNC + LEFT** with confirmation. Only verified takes with no remaining links are eligible for automatic cleanup. A live buffer, clipboard, audition, assignment or pending save protects the original take. RAM cleanup never deletes the file.
- [x] **Separate row reuse from audio reuse.** The DSP must confirm the old identity and extent before an F number becomes available. The allocator waits separately for the last voice to release the audio. An absent reply leaves the allocation reserved. This build supported eight simultaneous frozen positions. A replacement recording needs contiguous free space while the original is playing.
- [x] **Exercise a nearly full pool.** A host test left 72 KiB free above simulated stock samples. Across 128 replacements, F2 stayed assigned, F1 was reused, and each completed retirement returned usage from three 24 KiB blocks to two. The test alternated reusing F1 before and after the confirmation for its old audio. Storage and DSP replies were simulated.
- [x] **Recognize clean project changes.** The reader watches the active slot, pattern, kit, stamp and full name. Host checks cover a clean Save As, rename, revision change and project switch. Once the session has had audio or a Sketchbook assignment change, a different owner requires a fresh session. Automatic link migration remains open.
- [x] **Identify the selected source.** On the emulator, the A00 OFF row showed the link and a left arrow hint. F1 kept its star while the cursor moved to BUF 4. Returning to A and cancelling retained F1. A separate stock selection cancelled back to sample 7. Stale frozen identities are unavailable for confirmation.

The combined Core `402dd67e83b1f5ef` passed preflight. The regular 0.5.2 module stayed byte-identical for the SRC run. The save trial used the same Core with its opt-in panel. Both runs selected Sketchbook alone and included Capicola support.

On a disposable OS 1.17 emulator card, the factory project opened in RAM-only mode. Save Project As changed the full name while the slot, live stamp and active pointers stayed the same. Reopening Sketchbook enabled saving. T9 followed BUF 1. T2 kept the first freeze as F1 with file ID 1. Moving T2 back to BUF 1 removed its saved link. Recording again returned 56 KiB to the shared pool, reducing private audio from 112 KiB to 56 KiB. Freezing the new take to T2 reused F1 with file ID 2. Both sample selectors stayed at zero. All 56,472 PCM bytes of file 1 still matched the first capture.

## 0.6.0 work in progress

- **Shared RAM.** Four live buffers and sixteen frozen positions use a pool of 32 take records. Audio is allocated by length. A replacement, a pending write or an old voice can require extra memory. The full-kit host check holds all twenty sources, records a replacement, refuses an allocation when full and recovers space after the old reader exits.
- **Pattern transitions.** The persistence trial follows the active pattern within a confirmed saved project. Saved audio is matched by path, origin, frame count, checksum and resident identity. A pattern change invalidates pending UI actions. Project replacement, ambiguous ownership and interrupted writes remain separate cases.
- **Source picker.** The page left of A can display F1 through F16 and show a saved take’s pattern, original buffer and file ID. The native bank strip and the closed field still use their stock labels.
- **Playback.** The DSP can address all sixteen pins and check gain across 32 stereo source records. Isolated tests cover the upper entries, a ringing voice and release. Hardware timing and live pattern changes remain open.

### 0.6.0 checks on the combined Core

Both variants passed preflight with Core `b69e4b8ca73581d2` on OS 1.17. Capicola STRETCH support was included. The guest selected only Sketchbook. The standard module passed SRC selection and cancellation, including the active F1 marker while highlighting BUF 4.

With the save trial, the native Save As test opened the factory project first. The first version could rediscover the new owner while the OS was still saving. Limiting closed-panel queries to pending actions let the next open discover the named project. On A01, T9 followed BUF 1 and T2 kept F1. With the transport stopped and panel closed, A02 retained its native slots 5 and 13. Returning to A01 restored only T2 and left the map unchanged. The two channels matched all 14,118 original stereo frames. After replacing BUF 1, the pool returned 56 KiB and F1 was reused for file ID 2. File 1 still matched the original recording.

After a fresh guest boot with that saved card, T2 restored from file 1 with all live buffers empty. A02 released the frozen row and the last audio block. A01 then reloaded file 1 with a fresh token, matched both channels byte for byte and played through both voices. The picker showed **A01-B1-00000001 \***. Selecting a regular sample on T2 cleared the saved link and preserved the complete file. This was a stopped pattern switch with a short recording. Timing during live playback still needs measurement.

The simulated storage test restored sixteen distinct files on H16, moved to an empty A01 and returned before idle cleanup. All sixteen tracks reused their original audio without another read. That test models a full kit on the host.

## Additional workflow and safety checks

| Priority | Task | Done when |
| --- | --- | --- |
| 1 | Follow confirmed native project changes | See [project edits and ownership](../../../../docs/findings/194-sketchbook-workflow.md). Check a real power interruption between native CLEAR and its marker, overwriting an occupied project, offline changes to other slots and pattern changes during playback. |
| 1 | Recover after power loss | A failed link write, retry and separate restart before retry passed on a full bank. File 129 stayed unlinked on that restart and T2 played file 17. Test interruptions during the actual writes before claiming physical power-loss recovery. |
| 1 | Exercise failure prompts in the guest | Fill a test card, free space, retry from the panel and check for duplicate files. Reopen a project with one missing take and another intact take. |
| 2 | Check SRC on hardware | Verify both SRC layouts and held-step sample locks on a disposable kit with the [machine controls](README.md#choose-a-buffer-from-src). |
| 3 | Investigate first-load DSP STOP | [Finding 190](../../../../docs/findings/190-sketchbook-initial-load.md) shows all 118 Capicola pages loading in the emulator. Capture the physical first-boot reason and last heartbeat to investigate the separate reboot. |
| 1 | Check RAM release during playback | Keep the tail of a long frozen take audible through reassignment, then confirm its block returns after the voice finishes. Exercise manual release and a near-full mixed stock project on a disposable system. |
| 2 | Check held notes across edits | Hold the last WERP or STRETCH note across unlink and project exit, then check RAM release. SLICE needs separate marker support. |

## Project playback experiment

- [x] Select a recording through the native SRC picker on GRID, REPITCH, WERP and STRETCH. Check the OLED, both playback channels and the effect of replacing BUF 1. [Finding 191](../../../../docs/findings/191-sketchbook-machines.md) covers the combined Capicola build. [Finding 192](../../../../docs/findings/192-sketchbook-live-grains.md) adds live WERP and STRETCH.

- [x] Show **BUF** on the bank strip and the linked recording in **SAMP** on ONESHOT. Check bank H, held-step editing, cancellation and explicit OFF. [Finding 189](../../../../docs/findings/189-sketchbook-src-display.md) supersedes the earlier A and OFF display limitations.

- [x] Keep 17 different frozen takes in RAM across A01 and A02. Verify both first downbeats and the outgoing last note while playing with the panel closed. [Finding 182](../../../../docs/findings/182-sketchbook-resident-playback.md) covers the read-only emulator build on `sketchbook/project-residency`.
- [x] Combine playback with MAIN recording and Freeze to Track. Restore 18 takes on a fresh emulator boot and verify the recorded audio byte for byte. Test fragmented and nearly full sample RAM on the host. [Finding 183](../../../../docs/findings/183-sketchbook-resident-recording.md) covers the opt-in build. The ordinary 0.6.0 build remains unchanged.
- [x] Release restored audio when the last link commits and the last voice finishes. Confirm that a shared take survives, the saved file is intact and the next recording reuses both addresses with a fresh token. See [finding 184](../../../../docs/findings/184-sketchbook-project-memory.md).
- [x] Load A → B → A with the panel closed. Check colliding local IDs, H16 and a live B voice at LOAD confirmation. Repeat a same-project LOAD separately.
- [x] Restore 48 distinct takes, record a 49th into a live BUF, replace an exclusive frozen link and cold-load the resulting 48 on the expanded 64-record build.
- [x] Exercise native LOAD during a freeze export and verify A → B → A on the 48-take control. On the 64-take build save immediately in B using the released addresses. Cover late reservation, link and unlink callbacks on the host.
- [x] Restore 64 saved takes with 96 recording identities, record a live 65th and replace one exclusive link. Check a fresh boot and a second native LOAD with matching stereo audio and RAM usage. See [finding 185](../../../../docs/findings/185-sketchbook-practical-capacity.md).
- [x] Measure total free and largest contiguous space. Show that a longer recording skips an interior gap and a shorter one reuses it.
- [x] Load 128 saved takes with 160 internal identities. Record live take 129, replace an exclusive T2 link and recover the old allocation. See [finding 186](../../../../docs/findings/186-sketchbook-bank-128.md).
- [x] Keep a shared native sample intact through two differently sized captures and reuse of a private RAM gap. Exercise two full projects on the host after file completion and before link publication.
- [x] Cold-load the 128-take save and compare all 256 channels. Check the first downbeats and ringing tails on A01 → A02 → A01 with no further reader activity.
- [x] Refuse a project with 129 saved files before opening audio. Load and play a valid 33-take project on the same boot.
- [x] Switch between full projects during an active export. Preserve A's saved T2 link, drain every allocation and save B's recording at the released addresses.
- [ ] Preserve correct playback after LOAD, including the first trigger. Keep checks against partial publication, stale owners and stuck DSP transfers.
- [ ] Run long captures with fragmented native sample RAM in the guest. Verify safe refusal, reuse after the last reader and first-note timing after LOAD.
- [ ] Interrupt the interval between a completed file and link publication in the guest. Check the old link and account for any orphaned audio.

The target is **128 distinct saved recordings per project**, subject to shared sample RAM. The BUF page in SRC now includes project recordings. Track assignments can reuse a take across patterns. The 64-take build remains a comparison. The isolated 1,024-selector experiment is separate from this capacity change.

## Before enabling automatic saves by default

- [x] Check automatically generated names on disk. Each filename records the original project prefix, bank, pattern, BUF and an ID allocated within the saved map. Existing audio files are never overwritten.
- [x] Open Sketchbook after loading a saved project on a fresh emulator boot and restore the frozen link without allocating a stock sample slot. Missing-file isolation passed on the host. The project-residency trial also restored before opening Sketchbook.
- [ ] Separate current-kit usage from saved-project references. List unreferenced takes for review only after project, pattern and kit changes are accounted for. Never delete a file just because the current kit says NO TRACK.
- [ ] Validate the full loop in the emulator, then on a disposable hardware project. Freeze BUF 1 to T16, record another pass, restart, confirm T16 kept the original, then change T16 and verify the saved take survives.

## Separate reliability work

- [x] Count confirmed renderer pages toward the live loader's progress deadline. Verify a genuine stall still fails safely. Keep the audio watchdog active.
- [ ] For a retired Sketchbook recorder, show that a restart is needed before attempting to reopen it. Retain the current boot reason and last changing heartbeat during any spontaneous reset.

These are independent of the RAM list and the save prototype. The real hardware reset remains unexplained. A dedicated browser, swap gestures and automatic muting of the original MAIN mix can wait.
