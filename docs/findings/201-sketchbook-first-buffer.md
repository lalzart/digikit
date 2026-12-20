# First MAIN recording on BUF 1

20 December 2026 · Digitakt II OS 1.17 · Core 0.14.2 · bundled Sketchbook and Capicola

## Report and test [D]

On hardware with Sketchbook 0.6.0 the first MAIN recording can be silent on both the assigned track and RIGHT preview. Returning from BUF 2, possibly after recording there, makes the original audible. The report identifies the version, not the exact installed image. The reboot question is separate.

The [emulator scenario](../../runtime/platform/live-samples/tests/first-buffer.ts) starts with fresh guest memory. It uses the native Save As operation on the factory fixture or LOAD on a disposable two-take card. Neither operation duplicates an untouched hardware startup. MAIN, BUF 1 and assignment before listening come from the report. For a reproducible signal the fixture uses stopped transport, NOW, two steps at 102 BPM, TRIG 1 immediately after capture starts and a one-shot track on T9. It never triggers a warm-up note.

1. Record BUF 1. Save the source planes before assignment. Press YES and TRIG 9 to assign, trigger T9, then use RIGHT on BUF 1.
2. Select BUF 2 and return to BUF 1 without recording. Trigger T9 and preview again.
3. Record BUF 2 and return to BUF 1. Repeat both checks without reassigning T9.

T9 and RIGHT share the recorded samples. The track uses the kit route and voice pointers. RIGHT uses the private DSP cue. Encoder A changes the selected row and clears the panel error. It does not explicitly republish a recording. The test saves the first state before changing the selector. It compares the original samples, descriptor, generation, gain, binding and voice pointers, and checks the cue ID, frame count and acknowledgement. It looks for the complete stereo preview in the output with float zero signs normalized. The track has its own gain and processing, so its check uses the active voice addresses, frame counts and nonzero channel peaks.

## Results [D]

The archived [0.6.0 bundle](196-sketchbook-single-os.md) has image ID `2407c2cfa4c27a6a`. The [0.7.0 development bundle](199-sketchbook-project-guard.md) has image ID `bf525dd6facdfcce`. Both used stock base `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5`.

Each run captured 14,118 frames at 48 kHz. The columns below give left and right peaks relative to full scale, rounded to six decimals. T9 was measured over the first 273 ms. RIGHT was checked over the entire take.

| Build and native operation | Default | First T9 peak | First RIGHT peak | Local run |
| --- | --- | --- | --- | --- |
| 0.6.0 Save As | Stereo | 0.058009 / 0.054421 | 0.056519 / 0.054169 | `buf-06-saveas-1` |
| 0.6.0 LOAD | Stereo | 0.058009 / 0.054421 | 0.056519 / 0.054169 | `buf-06-named-1` |
| 0.7.0 Save As | Mono | 0.043015 / 0.043015 | 0.039093 / 0.039093 | `buf-saveas-1` |
| 0.7.0 LOAD | Mono | 0.043015 / 0.043015 | 0.039093 / 0.039093 | `buf-named-2` |

All four trials passed. Across all three stages per run the BUF 1 sample bytes, generation, descriptor and gain were unchanged. Each of the twelve preview WAVs contained the complete take starting at frame 64, and each cue received its own acknowledgement. Every T9 voice pair referenced the two expected addresses and reported 14,118 frames. No missing blocks or underruns were reported. Both switching alone and recording into BUF 2 left the peaks unchanged to six decimals.

The difference in channel mode means these peaks cannot establish a gain change between versions. After Save As, BUF 1 occupied generation 1. After LOAD, it occupied generation 3. The first T9 trigger and cue both worked in either case. The run folders are local to `sketchbook-stabilization-baseline/lab/runs/`.

A separate factory-card probe on the 0.7.0 project build, with no Save As or LOAD, returned −104 (reserved) in the RAM-only project state. Both generation numbers stayed zero. The project build checks that it has an editable project before admitting a recording. That refusal cannot explain a stored take becoming audible later. The final playback test requires a named project so a refused recording is never counted as silent playback.

The initial 0.7.0 LOAD test waited on the file preview service. The WAV already contained every frame of the BUF. The corrected test observes the private cue ID, position and acknowledgement directly. The first 0.7.0 Save As capture was also compared offline against the original mono samples on both channels.

## Reproduce

Use the local emulator environment and an already preflighted combined package. Set `PACKAGE` to its absolute path, `QUALITY_WAV` to a fixture WAV for the assignment card and `SKETCHBOOK_RUN` to a fresh absolute output directory. Set `SKETCHBOOK_RESTORE_SIZE` to 18018 for the archived 0.6.0 bundle or 20306 for this 0.7.0 bundle. Only the exact 0.6.0 image digest is accepted as the older control.

```sh
export QUALITY_WAV SKETCHBOOK_RUN SKETCHBOOK_RESTORE_SIZE
export SKETCHBOOK_FIRST_BUFFER=1 SKETCHBOOK_TIMING=assignment SKETCHBOOK_BUNDLED=1
export SKETCHBOOK_RESTORE_TRIAL=1 SKETCHBOOK_CAPACITY_TRIAL=128 SKETCHBOOK_NATIVE_PROJECT=1
export SKETCHBOOK_DKM="$PACKAGE/sketchbook.dkm" SKETCHBOOK_TEST_IMAGE="$PACKAGE/runtime.syx"
export CORE_AUDIO_IMAGE="$SKETCHBOOK_TEST_IMAGE" CORE_AUDIO_RUN="$SKETCHBOOK_RUN"
export QUALITY_MODE=live SB_MODE=duet
node_modules/.bin/vitest run --config tests/regression/vitest.config.ts --project runtime solo-start.manual.device.test.ts
```

For LOAD also set `SKETCHBOOK_RESIDENT_AUTO=1`, `SKETCHBOOK_COMPOSITION=1` and `SKETCHBOOK_RESTORE_CARD` to the matching version's two-freeze card from the gesture test. Keep its overlay and native project metadata. See [finding 198](198-sketchbook-stabilization.md#repeat-the-checks). Inspect `timing/first-buffer.json`, the per-stage state files and both WAVs per stage.

## What would distinguish the causes [O]

Capture the first failure **before turning A**. A refused request has no new generation. A valid recording with no input signal has a new generation and zero sample peak. Nonzero PCM with a rejected cue or incorrect voice points to publication or routing. Successful playback counters with silence require an output measurement. A second run that waits the same duration without switching buffers would help separate elapsed time from the selection. See the [DigiKit diagnostic proposal](200-sketchbook-integration-review.md#cleanup-order-o).

No firmware changes or device trial in this investigation. A normal emulated startup does not rule out hardware timing, an automatically resumed project, a running pattern or other machine settings.
