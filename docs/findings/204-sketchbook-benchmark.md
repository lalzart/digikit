# Sketchbook guest workload

20 December 2026 · Digitakt II OS 1.17 · Sketchbook 0.7.0 · bundled 128-take project profile

## What the measurements mean [D]

The [manual emulator test](../../runtime/platform/live-samples/tests/resource-bench.manual.device.test.ts)
compares a stock snapshot with one bundled image booted twice. An empty module selection
disables both tools. The default selection loads Sketchbook and Capicola. For a separate pair in the enabled session, the test saves a named project through the native UI.
A scratch-slot trial stayed idle at the record gesture. The test repeats T1 in that named project
with the panel closed, first idle and then recording MAIN in mono with immediate start.
The sequencer stays stopped.

One complete run per setup is shown. Stock SHA-256 `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5`.
Preflighted bundle SHA-256 `692ce969a849d83162ff34dc0f52803444733e3d63f14183c0e63dfa7a2e6531`.
Stock restores a snapshot and the patched image boots against a seeded card.
The stock T1 signal differs, so use its quiet window for context and compare T1 only within the bundle.

| Window | PCM blocks | CF busy per block | CF busy % | DSP busy per block | PCM peak |
| --- | ---: | ---: | ---: | ---: | ---: |
| Stock quiet | 452 | 47,115 | 53.57 | 215,887 | 0 |
| Empty selection quiet | 449 | 48,890 | 55.57 | 212,644 | 0 |
| Tools loaded quiet | 449 | 49,568 | 56.34 | 212,644 | 0 |
| Stock T1 (different signal) | 449 | 47,703 | 54.22 | 217,204 | 0.547372 |
| Empty selection T1 | 451 | 49,334 | 55.97 | 216,009 | 0.057206 |
| Tools loaded T1 | 452 | 49,713 | 56.53 | 216,009 | 0.057206 |
| Named project T1, idle | 448 | 51,203 | 58.07 | 216,153 | 0.057206 |
| Named project T1, recording MAIN | 449 | 50,871 | 57.83 | 217,050 | 0.057206 |

Loading both tools increased the ColdFire busy share by 0.77 percentage points during
silence and 0.55 points on T1, calculated before rounding. DSP work differed by less
than one instruction per block during silence and matched exactly on T1.

Recording MAIN added about 898 busy DSP instructions per block (0.42% of the idle T1
workload). The ColdFire share moved down 0.25 percentage points in this pair. A single
comparison cannot establish a CPU saving. Both recorder snapshots showed an active
mono capture with zero DSP error. Its position advanced from 576 to 16,672 samples,
including the wait for the first counter boundary. All eight windows had finite PCM,
main-loop progress and no new missing blocks, underruns or stalls.

The [SHARC worker](../../packages/emulator/sharc-peer/src/peer.rs) publishes counters every 150
blocks. The test measures three complete reports (450 blocks, 300 ms) and checks the gap
between the latest report and the paused frame counter at both ends. The worker can hand
off the final block before publishing its counters. One pilot saw frame 10,050 with 6.6 seconds
of counters and then 6.7 at the same frame. If the report is a full interval behind, the test
steps one block beyond the handoff and checks again. It rejects offsets above eight blocks.
Observed offsets were zero to three blocks.
ColdFire and PCM use the actual interval, including any controller overshoot.
Each block contains 32 stereo sample frames. Following the [emulator's load calculation](../../packages/emulator/control/src/load.rs),
DSP work is the change in instructions minus idle skips per reported block. ColdFire work is
the change in interpreted instructions per actual block. Its busy percentage divides interpreted
instructions by the sum of interpreted, idle-skipped and RAM-clear-skipped instructions.

These are short-window averages in the emulator. Host speed, physical CPU load, worst-case
deadlines, long sessions and what a listener hears remain unmeasured. The enabled/disabled
comparison changes both modules together. The within-session pair isolates recorder activity
more closely, but other firmware tasks may run during either window.

## Repeat the check [D]

From the downstream root with the coupled DT2 daemon, stock OS 1.17, card builder, test
dependencies and [project profile](198-sketchbook-stabilization.md) ready, point
`SB_BENCH_IMAGE` at a preflighted bundled `runtime.syx` with its adjacent plan and map.
Use a new directory for each case. This example generates the same 160 ms stereo reference
with NumPy. Omitting `QUALITY_WAV` uses the standard test fixture for a different workload.

```bash
set -eu
: "${SB_BENCH_IMAGE:?absolute path to the preflighted bundled image}"
export SB_BENCH_IMAGE
out=$(mktemp -d)
echo "$out"
export QUALITY_WAV="$out/wide.wav"
python3 - <<'PY'
import os, wave
import numpy as np
rng = np.random.default_rng(391)
f = np.array([50,100,200,400,800,1600,3200,6400,9600,12800,16000,19000,21000])
t = np.arange(7680) / 48000
x = np.array([np.sin(2*np.pi*t[:,None]*f + rng.uniform(0,2*np.pi,len(f))).sum(1) for _ in range(2)]).T
x = x / np.max(abs(x)) * 27400
x[:120] *= np.linspace(0,1,120)[:,None]
x[-120:] *= np.linspace(1,0,120)[:,None]
with wave.open(os.environ["QUALITY_WAV"], "wb") as w:
    w.setparams((2,2,48000,0,"NONE","not compressed"))
    w.writeframes(np.rint(x).astype("<i2").tobytes())
PY
for mode in stock disabled enabled; do
  mkdir "$out/$mode"
  SB_BENCH="$mode" SB_BENCH_DIR="$out/$mode" node_modules/.bin/vitest run \
    --config tests/regression/vitest.config.ts --project runtime resource-bench.manual.device.test.ts
done
python3 - "$out" <<'PY'
import json, pathlib, sys
for file in sorted(pathlib.Path(sys.argv[1]).glob("*/*-result.json")):
    r = json.loads(file.read_text())
    print(r["mode"], r["tag"], r["blocks"], round(r["cfBusyPerBlock"]),
          round(r["cfBusyPercent"], 2), round(r["dspBusyPerBlock"]), r["pcm"]["peak"])
PY
```

Each case keeps before/after status, the stereo WAV and result JSON per window. Check that
each Vitest case passed before comparing results. Inspect `active-start.json` and
`active-end.json` for recorder phase and DSP position. Do not commit the run directories.

## Check the paired audio offline [D]

After all three runs have passed, use the same output directory as above.

```bash
SB_BENCH_PAIRS="$out" node_modules/.bin/vitest run \
  --config tests/regression/vitest.config.ts --project runtime resource-pairs.manual.device.test.ts
```

The [paired test](../../runtime/platform/live-samples/tests/resource-pairs.manual.device.test.ts)
checks the image digest, block counts and health counters. It compares T1 with and without
the tools and compares the two T1 triggers in the named project. Each pair must have
non-silent audio, a whole-frame onset shift no larger than 128 stereo frames and identical
samples throughout the overlap from onset, covering at least 90% of the nominal window.
Both comparisons passed with zero onset shift. The tool selection pair matched for
14,303 stereo frames and the recording pair matched for 14,240. Recorder position
advanced by more than the measured PCM length. A control run with a single changed
sample failed with exactly one mismatch. Separate stock results stay outside these
comparisons. Local runs were `bench-stock-4`, `bench-disabled-4` and `bench-enabled-6`.
The final counter retry was added for the enabled run. The two earlier runs had fresh
counters at all endpoints.
