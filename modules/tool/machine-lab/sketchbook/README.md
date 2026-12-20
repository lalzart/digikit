# Sketchbook 0.7.0 development build

For the current project build, see [Build and install](../../../../README.md#build-and-install).

The experimental [single OS build](../../../../docs/findings/196-sketchbook-single-os.md) includes DigiKit, the project-enabled version of Sketchbook and Capicola for STRETCH. It needs no separate module uploads. A fresh DigiKit card starts with both enabled. On an existing setup, check your saved module selection. Use a disposable project for testing. The RAM-only instructions below describe the standalone module.

In the [automatic recall build](../../../../docs/findings/197-sketchbook-automatic-recall.md), create or open a named project first. Once a freeze finishes saving, the track can recall that take even if the last saved kit still has a regular sample there. You can keep recording into the same BUF. Save Project is still needed for other kit and pattern edits. A later confirmed sample choice replaces the track link, and individual step locks still play their own samples.

Use the matching 0.7.0 recorder and DSP together on OS 1.17. In the **standalone RAM-only module**, live and frozen takes are lost on restart. In the **single OS build**, live buffers are temporary and completed freezes are saved to the project.

| Machine | Follow BUF 1–4 | Play a frozen or saved take |
| --- | --- | --- |
| ONESHOT, GRID, REPITCH, WERP, STRETCH | Yes | Yes |
| SLICE, MIDI | No | No |

On **WERP** and **STRETCH**, use **YES**, then the destination **TRIG**, just as on GRID. A note already playing keeps its recording. Trigger again after the new recording completes to hear the new pass. Use **SONG + TRIG** when you want future triggers to keep the current take too.

On the combined build, **STRETCH** keeps its usual controls. Set **C** to OFF for stock stretch or ON for Capicola. **D** chooses the source and **G** sets BARS. You can switch the renderer while keeping the track linked to a live buffer.

**Turn the monitors down and start with default levels.** On assignment the Core checks the track’s default trigger velocity and trims extra gain above 100. It uses the standard velocity curve as its reference. It leaves your knobs and sequencer intact. Custom velocity curves, locking, filters, accents, sends, effects and nonstandard levels can still change the sound or clip.

## Mono and stereo storage

**MONO** is the default. Encoder **C** also offers **L**, **R** and **L R**. MONO combines both inputs at equal weight. Select L or R to keep one input at its original level, or L R to retain stereo.

Starting with 0.7.0, MONO, L and R use one 16-bit channel in memory and in the saved file. Both outputs play the same audio before track processing. L R stores two channels. A two-second recording at 48 kHz uses 192,000 bytes of mono audio or 384,000 bytes of stereo audio. Each saved file adds 80 bytes. Buffer allocations round up to 8 KiB, and a take ended early keeps its original reservation until released.

Earlier Sketchbook files still load as stereo. The recorder leaves those files untouched. The project bank still holds 128 takes. Keep backups before trying a new build. Older versions cannot reload new single-channel takes.

## Hear the recording directly

With the sequencer stopped, open Sketchbook and tap **RIGHT** on a READY buffer or a frozen take in the RAM list. Tap RIGHT again or STOP to cut it. One stereo pass goes directly to the output, bypassing the destination track and a second pass through the master processing. It mixes with any audio still ringing out, so stop twice for a clean comparison. Audition leaves assignments and RAM copies alone.

## Record an external instrument

In **SONG**, turn **B** one step left from **MAIN** to **EXT**. This selects the physical input pair directly. Use **C** for **MONO** (the default, averaging left and right), **L**, **R** or **L R** stereo. For one cable in the left jack, select **L** to keep the full input level. Each buffer remembers its own choices. Sketch leaves input monitoring and USB routing alone.

For an immediate take, set **F** to **NOW** and press **FUNC + SONG**. **KEY** still waits for a played TRIG, even with an external source.

## First loop

1. Tap **SONG**. Encoder A chooses BUF 1–4. Each buffer starts with MAIN, MONO and 16 steps on the recorder build. Set F to NOW.
2. Play something through MAIN and press **FUNC + SONG**. While Sketchbook is open, **SAMPLING** blinks red when armed and stays red during capture. The display highlights REC and shows the recording progress. READY means you can play the take.
3. Press **YES** and release it. The two rows match TRIG 1–16. White keys show available tracks, green keys and highlighted numbers show existing links to this buffer, and a dash marks an unsupported track. Tap a destination **TRIG** to assign immediately or **NO** to back out. Assignment replaces the track’s sample selection, so choose an expendable track.
4. Stop the pattern, leave Sketchbook with **SRC**, and trigger the destination to hear the take alone. Select the destination with **TRK + TRIG**. The SAMP box shows the live source, for example **BUF1**.
5. Another recording into the same buffer replaces what live tracks hear on their next trigger. Stopping or canceling an unfinished replacement preserves the previous completed take.

## Choose a buffer from SRC

On the SRC page with **SAMP**, turn encoder **D**. Move to bank **A**, then press **LEFT** once more. The bank strip highlights **BUF**. Use encoder D or **UP** and **DOWN** to highlight a recording. **YES** assigns it, **NO** cancels, and **RIGHT** returns to A.

On GRID, use the first SRC page. All five supported machines show BUF 1–4 first, including empty buffers. Frozen and saved takes follow them.

On a linked track, the OFF row shows a hint such as **000 OFF < BUF 1 \***. A star marks the assigned source as you scroll. Confirming OFF still removes the link. If a frozen row changes while you browse, reopen the picker to select the new take.

In the saved-project trial, keep scrolling past the four BUFs and any temporary freezes to see saved takes from across the project. **A01-B1-00000001** means the first take recorded from BUF 1 on A01. Press **YES** to use it on this track. That saves a reference to the same audio. Selecting the current take again leaves the link alone. Older projects can have two different files with the same number. If that would put conflicting entries on one pattern, the previous assignment stays in place.

After you close the picker, read **SAMP** to see what the track uses.

| SAMP | What plays |
| --- | --- |
| **BUF1**–**BUF4** | The latest completed recording in that live buffer. |
| **F1**–**F16** | A frozen take in RAM. In the project trial the label can change to S when the save finishes. |
| **S1**–**S128** | A saved take in the open project. This is its current bank position. Reopen BUF for the starred filename, which stays with the recording even if its position changes. |

The BUF list uses no regular sample slots. All eight banks A–H remain available. Holding a step in grid recording mode leaves the regular sample picker in control. Release it to see the track’s usual source again. See the [machine tests](../../../../docs/findings/191-sketchbook-machines.md) and [live WERP and STRETCH tests](../../../../docs/findings/192-sketchbook-live-grains.md) for emulator coverage.

To try a different sound, keep the track selected, press **FUNC + SRC** and confirm ONESHOT, GRID, REPITCH, WERP or STRETCH. The [new Core build](../../../../docs/findings/194-sketchbook-workflow.md) keeps the track’s Sketchbook source. You can play it immediately. A live BUF still follows the next recording. A frozen or saved take stays on the original performance. Selecting a regular sample or confirming OFF on SRC still removes the link.

## Keep a take

| Goal | Gesture | What changes |
| --- | --- | --- |
| Follow a buffer | **YES**, then a **TRIG** | The destination follows the highlighted buffer, even when it starts empty. |
| Freeze to Track | Inside Sketchbook, hold **SONG** and tap a **TRIG** | The destination keeps the recording selected when you pressed SONG. Tap more trigs during the same hold to share it. Release the keys in either order. Sketchbook stays open. |
| Quick Freeze | On the normal track screen, hold **TRK** and tap **SONG** | The active track keeps the take it follows, even if Sketchbook highlights another buffer. Its gate stays as you set it. Sketchbook stays closed. |
| Use an existing take | **DOWN**, navigate with **UP/DOWN**, then **YES** and a **TRIG** | Routes the chosen live or frozen entry to another track. No new freeze is needed. |
| Keep a take without assigning | Hold **SONG** alone, then release | The RAM snapshot happens on release, so taking time to choose a destination creates no extra snapshot. |
| Copy and paste | **FUNC + RECORD**, then **FUNC + STOP** | Copies a frozen take and assigns it to the active track. |

For example, link T9 and T16 to BUF 1. Select T9, then use **TRK + SONG**. Record into BUF 1 again. T9 keeps the first performance and T16 follows the new one. To put the new performance on T2, open Sketchbook, select BUF 1 and press **SONG + TRIG 2**.

In the saved-project trial, both freeze gestures save automatically after placement. Wait for **SAVING TAKE** to clear and check **SAVED** on the linked track in Sketchbook before powering off. **RAM ONLY THIS PROJECT** or **RETRY SAVE** means the take still needs attention. Live links and retakes create no files. The regular module keeps freezes in RAM only. The earlier **FUNC + YES**, then **TRIG** and **FUNC + UP** shortcuts still work in the panel.

In the [stabilization build](../../../../docs/findings/199-sketchbook-project-guard.md), selecting a project while a freeze is saving opens **SAVING TAKE**. Close the notice with **YES** or **NO**. Wait for the save to finish and select the project again. Nothing switches automatically. If you see **TAKE NOT SAVED**, dismiss the notice and back out with **NO**. Open Sketchbook and press **FUNC + RIGHT** if **RETRY SAVE** appears. Leaving with a failed save can lose the replacement take.

Each successful handoff keeps the track playing the same audio. The temporary F position can then be reused once the original BUF has changed and any other users have let go. You can build a project of up to **128 distinct saved takes**, subject to available sample RAM. Each pattern can link 16 tracks. A recording with no remaining project links can still exist on disk. Removing a link does not delete its file.

Press **NO** to cancel a pending placement. Leaving the panel cancels an unfinished panel placement. Quick Freeze checks the track, binding, project, operation and take again before changing the track. Four live buffers and up to sixteen distinct frozen takes can be in RAM at once, subject to free sample memory.

## See which tracks use a take

Press **DOWN** in Sketchbook. The RAM list shows each track's default link in the current kit.

- **BUF1 READY T2 T9** means both tracks follow BUF 1. Re-recording it changes what those tracks hear next.
- **BUF2 EMPTY T3** means T3 will play the next recording into BUF 2.
- **F1 FROM BUF1 T16** means T16 keeps the frozen audio even when BUF 1 changes.
- **T1 +3** means T1 and three other tracks use that row.
- **NO TRACK** means no track in the current kit points to that row. The take stays in RAM. Temporary locks and other kits are outside this view.

The older Core shows the original list without assignment labels. There is no deletion or disk cleanup in this view.

## Recording controls

On a valid BAR or STEP cue, the footer counts down the remaining steps. The SAMPLING light follows the recorder while Sketchbook has focus. RECORD is still for the sequencer. Native grid, track and playhead indications take priority over suggested destinations. Reopen the chooser with YES to see the current links, then use NO to leave them alone.

| Control | Action |
| --- | --- |
| A | Select BUF 1–4. Each remembers its own preferences. |
| B | Select EXT, MAIN or one track from T1 to T16. This sets what goes into the recording, independently of the destination. |
| C | Choose L R (stereo), L, R or MONO. MONO averages left and right. MONO, L and R each store one channel. |
| D | Select 1–128 sixteenth notes in powers of two, up to 30 seconds at the current tempo. |
| F | Select BAR, NOW, STEP or KEY. |
| G | In STEP mode choose the cue. Hold FUNC while turning to move 16 steps. |
| FUNC + SONG | Start recording, disarm a pending cue or finish a running take early. |
| NO or bare STOP | Cancel the current recording. STOP also reaches the regular transport. |

For **KEY**, set the length with **D**, press **FUNC + SONG**, then release both buttons. At **PLAY TRIG**, play a TRIG. That first note plays and starts recording, even with the sequencer stopped. Keep playing. Sketch stays open with the progress bar and SAMPLING light until the take reaches the selected length. **READY** means you can preview it with **RIGHT**. **NO** cancels and exits. A TRIG pressed after the take ends leaves Sketch as usual.

Any plain TRIG starts the take. To record just T3, choose T3 with **B** and play T3. **TRK + TRIG** selects a track without starting the take. A TRIG pressed while **FUNC** is still held also leaves the recorder waiting.

While a project changes, **WAIT** identifies a temporary hold. The sample loader and the live buffers share RAM. Wait for the previous project’s readers to finish and the new project’s takes to load, then press **FUNC + SONG**. A button press during loading does not queue a recording.

The dotted box above E shows a button shortcut. It changes from FUNC + SONG to PLAY / TRIG when waiting for a key, END / FUNC + SONG during recording and LINK / YES when ready. E itself stays unassigned. The header shows the active track and recording status. LINKS shows which tracks follow the selected buffer. In STEP mode, multiple links are shown as a count. The RAM list offers assignment and direct audition. +Drive export is still in development. See the [development queue](ROADMAP.md) for the save and restore plan.

For STEP, open **FUNC + PAGE** outside Sketchbook, choose PER PATTERN at 1× and start playback. Return with SONG, set F to STEP, choose the target on G and arm with FUNC + SONG. The cue fires once on the next occurrence of the target. The footer identifies the armed buffer and step. Changing the highlighted buffer or its settings does not move an existing cue. An unsupported pattern geometry displays `--`. BAR requires a 16-step pattern at 1× while the transport is running.

For ONESHOT, assigning a completed take updates the destination’s default TRIG LEN for the recorded duration. Freezing the sound already linked to that track preserves its gate. GRID, REPITCH, WERP and STRETCH keep their own gate settings. Assigning an empty buffer leaves the previous gate in place. Step locks, pitch and amp settings still affect playback. MAIN includes the original pattern, so leaving it running while replaying its recording can double the mix.

## Developer checks

From the DigiKit root, run the panel tests with the host configuration.

```sh
node_modules/.bin/vitest run --config vitest.host.config.ts sketchbook.test.ts
```

These tests exercise the controller against stubbed services. A matching emulator build is required to verify device events, recording and playback. Providers advertising the earlier preview and export features use the legacy controls.

### Emulator trials

Use the combined Core and select only Sketchbook on a disposable emulator card. The manual `solo-start` test accepts the following trials with the assignment fixture. Run one at a time.

- `SKETCHBOOK_PANEL_LIGHTS=1` checks the OLED and LED stream across T9 assignment, cancel, recording, early finish, exit and stock grid recording. For the project-enabled build use the native Save As fixture below, with `SKETCHBOOK_HANDOFF=1` and `SKETCHBOOK_CAPACITY_TRIAL=128`. See the [panel and startup checks](../../../../docs/findings/195-sketchbook-panel-and-startup.md).
- `SKETCHBOOK_SRC_TRIAL=1` exercises the native list on the normal development build. It checks the OLED, visits H and cancels, edits a held step, confirms OFF and returns to a regular sample. Set `LV_SRC_BANK_EXPERIMENT` to zero in the Core to compile out the extra page for comparisons.
- `SKETCHBOOK_SRC_TRIAL=lock` uses the same RAM build and a fresh disposable pattern. It checks T9 on BUF1, locks stock sample 001 on step 1, then compares both DSP voices on steps 1 and 3 and reopens the lock.
- `SKETCHBOOK_FREEZE_EXPORT_TRIAL=1` requires a module compiled with the matching definition set to 1 in `src/panel.c`. It saves only after a successful Freeze to Track or Quick Freeze. The proof uses an exclusive `Sketchbook/Proof-<token>` file, with no durable ID or restart handling. Keep this variant on a fresh emulator card. The normal module leaves this definition at zero.

The Core accepts a private export only for an exact frozen token and epoch under the Sketchbook folder. The writer checks the output hash, including the +Drive trailer, and drains the DSP reader before releasing the take. The save policy and queue have focused host tests in `freeze-save.test.ts`.

### Two-boot persistence trial

Leave `SKETCHBOOK_RESTORE_TRIAL=0` in regular builds. For the trial on a disposable emulator card, build the tool with `SKETCHBOOK_RESTORE_TRIAL=1` in `src/panel.h`. Keep the Core's `SB_EMULATOR_PROJECT` at zero. Select only Sketchbook in the combined OS 1.17 fixture. The test uses the stock project menus and clears factory sample 1 from T2 before saving. It replaces slot 001 on the test card. Never point it at a real project or hardware.

1. Use the assignment fixture with `SKETCHBOOK_RESTORE_TRIAL=1`, `SKETCHBOOK_NATIVE_PROJECT=1` and `SKETCHBOOK_RESTORE_SIZE` set to the packed module’s image plus BSS size. Leave `SKETCHBOOK_RESTORE_CARD` unset. A short MAIN capture is linked live to T9, then frozen to T2. The fixture compares the committed audio with the original channels and inspects the track map.
2. Start a separate emulator process in a fresh run directory. Point `SKETCHBOOK_RESTORE_CARD` at the first run’s `timing/restore-card/card.img`. Keep its overlay and comparison files alongside the original run. The test loads the saved project when necessary, opens Sketchbook, checks the reloaded channels and triggers T2. It then selects a regular sample and checks the saved file and map again.

For a single-session gesture check, add `SKETCHBOOK_GESTURES=1` to step 1 and skip step 2. Use `SKETCHBOOK_CAPACITY_TRIAL=128` and `SKETCHBOOK_HANDOFF=1` with the new 128-take Core. Leave the pattern and RAM trials off. The test links BUF 1 to T9, freezes it to T2 with **SONG + TRIG 2**, adds T16 as a live link, then records a shorter pass. With BUF 2 highlighted it returns to the track screen and uses **TRK + SONG** on T9. A third recording tests which performance T2, T9 and T16 play. The test compares the saved stereo data and project links on the disposable card. Add `SKETCHBOOK_ROLLING=1` to run the sequencer throughout all three recordings and both saves, then reuse the first saved take from SRC.

In this earlier two-boot trial, opening Sketchbook starts the reader. Slots, stamps, full project names and pattern-owned kits must agree. The trial reader leaves an occupied destination alone. A missing file skips the affected track and lets other takes load. The module reports the first affected track and shows +MORE when necessary.

| Trial display | Action |
| --- | --- |
| RETRY SAVE FUNC+RIGHT | Fix the storage problem and press **FUNC + RIGHT** in the main Sketchbook panel. Keep the machine powered on. The Core uses the pending take even if another buffer is selected. |
| T2 FILE MISSING | Check the original take in the Sketchbook folder. Other tracks can still restore. |
| T2 TRACK CHANGED | The destination no longer matches. Its current source stays in place. |
| RAM ONLY THIS PROJECT | The reader could not identify a saved project. Freezes remain temporary. |

An audio write failure keeps the frozen take in RAM. A link failure after a verified write keeps the file and retries only the link. Replacing all pending destinations removes an unstarted export. The retry queue does not survive a power loss.

If the file saved but the track link failed, use **FUNC + RIGHT** before powering down. In the [full-bank recovery test](../../../../docs/findings/193-sketchbook-composition.md), retry reused that file. Restarting before retry brought back the previous track assignment and left the new file in the Sketchbook folder.

A clean session can discover a newly named project after **Save Project As**. Reopen Sketchbook to check the new destination. Once a take has been recorded or restored, or a Sketchbook link edited, automatic discovery stops at a project change. This keeps the current session’s audio out of another project. A new name or save stamp gets an independent map. The previous audio and map remain on the card. The current SBL2 reader ignores SBL1 experimental maps because they have no full project name.

### Changing patterns in the save trial

In the 128-take project build, wait for saves to finish and stop playback. On the track screen copy A01 with **FUNC + RECORD**, select A02 with **PTN + TRIG 2**, then paste with **FUNC + STOP**. The patterns share the saved audio. Change the source on A02 to make a variation. A01 keeps its own assignment. This works within the same project. A temporary BUF stays temporary. Save the native project to keep the machine and kit edits.

The [two-pattern session](../../../../docs/findings/193-sketchbook-composition.md) uses `SKETCHBOOK_COMPOSITION=1` with the rolling gesture trial. Its second boot loads the captured project with Sketchbook closed. It checks both tracks using ONESHOT and the track using REPITCH on each pattern.

Wait for the save to finish before editing or changing patterns. An ordinary Save after LOAD can update the project's saved ID. The project build carries the saved links forward only after the OS confirms that change.

Use **Save Project As** to an empty slot to make an independent copy of the patterns. The two projects share the recordings. Rename the open copy in **Manage Projects**. A rename keeps the filenames created when you recorded. Clearing a slot can leave its old ID intact. The trial records a small marker to keep that slot from picking up its former links. Use a different empty slot to start a new sketch if the old ID is still present. Clearing a slot does not delete the audio.

Run each second-boot check separately on a fresh copy of the two-pattern card. Use `SKETCHBOOK_RESAVE=1` for ordinary Save, `SKETCHBOOK_SWITCH=1` for switching machines and `SKETCHBOOK_OWNERSHIP=1` for Save As, rename, edit and clear. The last test clears slot 002 on the disposable emulator copy. See [the test results and limits](../../../../docs/findings/194-sketchbook-workflow.md).

### Review saved files

Use the [read-only review tool](../../../../runtime/platform/live-samples/tests/take-review.md) on a stopped emulator snapshot. It lists which project, pattern and track refer to each file and flags possible interrupted saves. **NO TRACK** in the RAM list cannot tell you whether another pattern or project uses a file. A file marked **REVIEW** still needs a manual check.

### Earlier single-pattern reader trial

Open Sketchbook once in a named project. Wait for the save to finish before switching patterns. For example, assign BUF 1 to T9 and freeze it to T2 in A01. Go to A02 and back with Sketchbook closed. T2 should recover its saved take. T9’s live assignment is temporary. BUF 1 itself stays available until you replace it. Freezing that same BUF on A02 creates an independent saved reference for A02.

The Core checks the project and incoming kit, reuses an exact matching take in RAM when possible and reads other saved audio from the Sketchbook folder. Each pattern can reference up to sixteen tracks. An F number is temporary and can change. A saved source in the SRC picker can appear as **A01-B1-00000001** with a star on the current source. An occupied native destination keeps its sample.

These checks cover stopped pattern changes within a saved project. Loading starts after the change. A long take may miss the first trig. Switching projects or interrupting a save can close the session. Use a fresh boot for a different project.

### Reusing frozen RAM in the save trial

Press **DOWN** in Sketchbook to see how many of the sixteen frozen positions are occupied. The four live buffers are separate. A freeze of the current BUF shares that recording until you record another take. A new recording needs room for both takes while it is in progress.

- **Automatic release** applies to a verified save only after its last track link is removed and the original take is no longer live. A track assignment, clipboard, audition, outstanding write or pending retry can keep it in RAM. Sketchbook keeps the audio file.
- **Manual release** lets you discard an unassigned RAM-only take. Highlight its F row, press **FUNC + LEFT**, then **YES** to confirm or **NO** to cancel. An unsaved take is lost. If the take still backs a live BUF, finish a replacement recording first. The panel rechecks the current kit when you open the prompt and again when you confirm. A new assignment or an unreadable kit blocks release.
- An F number can be reused once the DSP confirms release. Other rows keep their numbers. The audio block stays reserved until any ringing voices let go. A missing acknowledgement can leave a position unavailable until restart. The display then shows **?/16**.

To exercise reuse in the native project fixture, add `SKETCHBOOK_RAM_TRIAL=1` to the first boot only. The test opens Sketchbook before Save As, saves F1, reassigns T2 to BUF 1, records again, waits for the original block to be returned, then saves the second recording in F1. It checks the first file against the original PCM and the new track link against the second file ID.

Add `SKETCHBOOK_PATTERN_TRIAL=1` to both native boots to check A01 → A02 → A01 with the tool closed. Keep `SKETCHBOOK_RAM_TRIAL=1` on the first boot only. The first pass retains BUF 1. The second waits for A01’s audio to leave RAM on A02, then compares both reloaded channels to the original recording and triggers T2. The test captures the source picker before replacing T2 with a regular sample.

For the older fixed-identity test only, omit `SKETCHBOOK_NATIVE_PROJECT` and build the Core with `SB_EMULATOR_PROJECT=1` in `runtime/platform/live-samples/src/cf/persistence.h`. This deliberately bypasses native ownership and permits replacing T2 sample 1. Restrict it to an empty test card.
