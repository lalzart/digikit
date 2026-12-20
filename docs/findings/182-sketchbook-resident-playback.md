# Seventeen frozen takes during playback

Digitakt II OS 1.17, Sketchbook 0.6.0, combined Core with Capicola STRETCH support. The emulator selected only Sketchbook. This is the first playback experiment from [finding 181](181-sketchbook-project-residency.md). It uses the existing 32-record allocator. The larger project directory and gain index remain separate experiments.

## What the prototype does

Opening Sketchbook on A01 of a saved project starts a read-only preload. The worker checks the project identity, reads two SBL2 maps and merges entries with the same complete path. Two entries that disagree about a file's hash or size fail the load. A saved file receives a private audio allocation, a project hold and a DSP descriptor. Only a successful final commit of every file enables either map. The playback path chooses among those prepared rows while the panel is closed. Normal sample defaults and locks retain priority.

On error the experiment withholds both maps. An uncertain DSP transfer keeps its allocation quarantined. An explicit project close invalidates both maps and the ready status. This version needs a fresh boot to try again. It has no in-place recovery, recording, freeze, assignment or browser. The ordinary build keeps its existing behavior.

## [D] Running pattern test

The fixture starts with an emulator card saved through the native project menu. It builds a separate card with two four-step patterns at 120 BPM, 15 shared takes, two distinct T16 takes and 32 native sample defaults set to OFF. T16 plays a different stereo tone on each downbeat. T15 starts on step four and lasts into the next pattern. A continuous recording covers A01, the first and second A02 loops, then the first and second A01 loops. The test queues changes with PTN and a trig key. It never writes guest memory.

The first implementation insisted on a matching active kit and pattern on every frame. It rejected 219 transfers on each queued change. Both incoming T16 recordings played, but T15 was absent on both outgoing last steps. T15 played on both steady repeats. The native step indicator also anticipated the audible beat. The test measures the stereo attacks against the first PCM onset plus 24,000 frames per loop, with a 96-frame tolerance. The DSP pointers and native steps are checked separately.

The revised frame producer keeps the outgoing row during a split only if both addresses still belong to the two known maps and the slot, epoch, stamp and project name match. A new coherent pair changes the source and velocity trim together. Unknown addresses fail closed. The pattern and panel kit at `0x4316501c` and `0x43165028` advanced on step four. The frame producer reads the playback kit at `0x80004704` (confirmed from OS 1.17 at `0x4002d7f0`). The trace sampled the panel kit and the selected route. It did not sample the exact instant the playback kit changed.

### [D] Second run

The emulator passed in 319 seconds. The 99,072-frame recording contained these stereo attacks at 48 kHz. Onset estimates use 16-frame steps. Each switched attack matched its following repeat relative to the pattern. The largest deviation from a grid anchored on startup was 48 frames, or 1 ms.

| T16 hit | Take | Left onset | Right onset |
| --- | ---: | ---: | ---: |
| A01 start | 16 | 272 | 288 |
| A02 first | 17 | 24,240 | 24,240 |
| A02 repeat | 17 | 48,240 | 48,240 |
| A01 return | 16 | 72,240 | 72,240 |
| A01 repeat | 16 | 96,240 | 96,240 |

T15 remained audible before and after both changes. Its measured tone amplitudes were approximately 0.0084 left and 0.0085 right on either side. All three route selections succeeded with zero rejected frames. The 17 private blocks used 253,952 bytes (248 KiB) for these deliberately short tones. All 34 channel pointers were distinct. No volatile snapshot row was issued. All 32 native sample defaults stayed OFF. The native sample loader count remained 313. The Sketchbook counters stayed at two map reads, 17 stream preparations, 110 reader steps, 17 commits and one publication. This bounds the claim to Sketchbook playback I/O.

The extra descriptor costs 32 DSP bytes. The trial replaces the save path and therefore cannot measure the eventual combined CPU footprint or processing load. Host tests exercised 500 switches, full RAM, conflicting metadata, a missing final acknowledgement and stale ownership. The DSP rig also checked retirement with only the 17th descriptor retaining a block.

### [O] Next boundary

Test the same transitions with a long recording, normal samples occupying much of the pool and live recording enabled. Require either a successful allocation or an intact old take. Exercise project close with readers still active before increasing the directory size. Hardware timing, the earlier first-load DSP stop, automatic loading before opening the panel and concurrent Capicola operation remain open.

## Reproducing the experiment

The instructions below describe the read-only build at `61445195f`. For recording and the updated descriptor layout, see [finding 183](183-sketchbook-resident-recording.md).

Use a disposable checkout and the existing combined Core fixture. Keep the normal 0.6.0 Core and the opt-in Sketchbook module built with `SKETCHBOOK_RESTORE_TRIAL=1` for the initial native SAVE PROJECT AS run. Keep its `timing/restore-card/card.img`, adjacent overlay and `timing/native-active.json` together. The saved card includes the system package, Sketchbook, Capicola, the stretch renderer and port. The restore test needs only Sketchbook selected.

For the second boot set `SB_PROJECT_RESIDENCY` to 1 in the experimental Core's `live.h` and define it at the top of both `hooks.s` and `readback.s` under the live-samples DSP sources. Rebuild core/live-samples, compose against the same modules and run preflight. Verify that the addresses of `_sb_pinned` and `_sb_pins` differ by 544 bytes. Leave the DSP definition absent on a regular build. The normal Core and system package reproduced the 0.6.0 baseline byte for byte.

Run `solo-start.manual.device.test.ts` on the runtime regression target with a fresh run directory, the experimental image and the same module. The test builds its own card in that directory. For the measured module, the in-memory size was 15,518 bytes. Use the actual image plus BSS size for another build.

```sh
export SKETCHBOOK_RUN="$run" SKETCHBOOK_TIMING=assignment
export SKETCHBOOK_DKM="$module" SKETCHBOOK_TEST_IMAGE="$image"
export SKETCHBOOK_RESTORE_TRIAL=1 SKETCHBOOK_RESTORE_SIZE=15518
export SKETCHBOOK_NATIVE_PROJECT=1 SKETCHBOOK_RESIDENT_TRIAL=1
export SKETCHBOOK_RESTORE_CARD="$first/timing/restore-card/card.img"
pnpm exec vitest run --config tests/regression/vitest.config.ts --project runtime solo-start.manual.device.test.ts
```

The files under `timing` include `resident-ready.json`, `resident-final.json`, `project-transitions.json`, `project-playback.json` and the captured stereo WAV. The source tree contains only the generator, tests and code.
