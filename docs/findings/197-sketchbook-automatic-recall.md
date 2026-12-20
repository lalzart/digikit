# Recall a frozen take over the previous kit default

Digitakt II OS 1.17 · Core 0.14.2 · Sketchbook 0.6.0 project build · 19 December 2026

## [D] Reproduction

The [first single-file image](196-sketchbook-single-os.md) saved both takes and links correctly. The previous native project save had T2 empty and T9 on A9. During playback, link T9 to BUF 1, freeze the first pass to T2 with SONG + TRIG 2, record a shorter pass, then Quick Freeze T9 with TRK + SONG. Record again into BUF 1. Use the card at this point, before another Save Project.

Two fresh emulator processes loaded the same card on the old and new builds. The native project was opened with Sketchbook closed. Neither guest received PCM from the test harness. All four live buffers were empty. Both restored the two stereo recordings byte for byte. The playback checks used the active DSP voices and captured audio.

| Track | Original OS | Automatic recall OS |
| --- | --- | --- |
| T2 | S1, 14,118 frames | S1, 14,118 frames |
| T9 | A9, 7,680 frames | S2, 7,059 frames |

## [D] Change and boundaries

The project loader takes a 4 KiB snapshot of sample slots and machine types before scanning the links. A verified link can replace the older default once, on the first stable foreground selection of that kit. The UI uses the OS sample parameter setter for the default only. The stored project and file format stay unchanged.

The [route checks](../../runtime/platform/live-samples/src/cf/resident-routes.inc) reject stale project epochs, unsupported machines, changed defaults and routes edited since load. The frame producer still respects nonzero native sample locks. The host regression covers a lock equal to the old sample, a changed slot during preload, a changed machine, an unrelated track, H16, returning to the pattern and a project switch during parameter lookup.

The automatic recall build has SHA-256 `9022f8be80406a53398ccc0033ed0cb227b0a6047e4ed132d4ae4a974f5baba7`. The five embedded files match the originals. The stock OS 1.17 base is `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5`. Preflight and a second parse confirmed identical metadata, bootstrap, updater and boot data.

## [D] Regression checks

Three fresh ColdFire and SHARC emulator runs used the new OS with card snapshots from the original recording session. All three loaded both embedded modules, advanced both processors and reported zero missing audio blocks.

1. Reopen the project from immediately after recording over BUF 1. Both tracks play their frozen recordings as shown above, without another Save Project.
2. Reopen the same project, confirm regular sample 1 on T9 and switch from A01 to A02 and back. T9 plays sample 1. The stored link page drops only T9, T2 still plays S1 and both files remain unchanged.
3. Reopen the version saved after assigning S1 to REPITCH on T16 and editing A02. All seven playback checks passed across A01, A02 and the return to A01.

The seven focused host test files passed all 217 tests. The TypeScript check also passed.

## [O] Hardware

No device was flashed. Test the first trigger on a newly selected pattern during playback and check physical startup separately. Recall runs on the UI task and the host lock tests do not simulate hardware scheduling.
