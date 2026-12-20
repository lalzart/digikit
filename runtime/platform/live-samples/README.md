# DT2 live recording and the Sketchbook module

For the current 0.7.0 single-file OS, use the [downstream builder](../../../tools/sketchbook/README.md). The manual staging and individual module workflows below cover development and earlier experiments.

## Audit a combined build

From the repository root with workspace dependencies installed, pass the
build plan beside the bundled OS image. Set `PACKAGE` to the package directory.

```sh
node runtime/platform/live-samples/tests/audit-plan.mjs "$PACKAGE/Sketchbook-DT2-1.17.plan.json"
```

The command prints JSON with stock and output identities and one row per
checked site. On the [combined 0.7.0 profile](../../../docs/findings/206-sketchbook-hook-audit.md)
it checks 41 hooks and five retargeted calls across eleven adapters plus the
ten live-sample pointer writes. It checks plan records against source and
decodes the planned branch destinations. Check the actual image separately
with Patchkit preflight and verify against the exact stock OS.
For source boundaries, object comparisons and the emulator's memory reports
during project saves, see [layout and ownership checks](../../../docs/findings/202-sketchbook-layout-and-ownership.md).

## Inspect memory ownership

Use the [failed-save and reuse scenario](../../../docs/findings/203-sketchbook-retirement.md)
to distinguish a completed project save from permission to reuse its predecessor's audio.

From the repository root, set `RUN` to a completed guard run directory and read its
[diagnostics](../../../docs/findings/205-sketchbook-diagnostics.md) offline.

```sh
node runtime/platform/live-samples/tests/sketchbook-diagnostics.ts "$RUN/timing"
```

The JSON reports private sample bytes, leases, retirement evidence and emulator
health. Check `issues` before interpreting the results. A null confirmation means
the available files do not establish a release.

## Measure recording overhead

The [OS 1.17 benchmark](../../../docs/findings/204-sketchbook-benchmark.md)
captures CPU and DSP instruction counters and audio in short emulator windows.
Run `resource-bench.manual.device.test.ts` once per configuration. Then use
`resource-pairs.manual.device.test.ts` offline to compare the enabled and
disabled captures and the two recordings of T1 with MAIN capture off and on.
The stock snapshot has a different T1 sound.

## Sketchbook 0.7.0 on OS 1.17

MONO, L and R each store one PCM16 channel. The two playback addresses in a
private DSP descriptor point to the same samples in these modes. The low bit
of word 6 marks mono. Clear it before using the allocation midpoint for
bounds or retirement. The gain table retains the untagged midpoint even on
an early finish. L R keeps two distinct sample planes.

Project links keep their existing format. On recall, the reader checks
the file size, channel header, rate and hash. A legacy take with identical
samples on both sides still loads as stereo. Use matching firmware on both
processors. See the [recorder guide](../../../modules/tool/machine-lab/sketchbook/README.md#mono-and-stereo-storage)
for the controls and downgrade limits.

Run the host and DSP checks from the repository root with
`node_modules/.bin/vitest run --config vitest.host.config.ts runtime/platform/live-samples/tests modules/tool/machine-lab/sketchbook/tests/sketchbook.test.ts --exclude "**/*.manual.device.test.ts"`.
The capacity rig exercises all 128 handoffs in each format. For the separate
two-boot gesture check, set `SKETCHBOOK_STEREO_REPLACE=1` to freeze MONO
then L R in the same buffer, or leave it unset to freeze two mono takes.

## Earlier hardware trials

**Standard Core hardware trial, 2026-12-01.** On the physical Digitakt II, the
operator heard a stock sample through Elektron’s Digitakt II standalone app over
Overbridge on the first boot and again after one normal power cycle. The trial
used standard Core 0.14.2 on OS 1.17 with zero optional modules selected. The
firmware file supplied for this trial had SHA-256
`05db164e2d141a7807c0177ecfd9638cf6d72d234dd9f8834af672ed70af498c`.

**Sketchbook hardware trial, 2026-12-01.** With the Sketchbook-enabled Core
(image ID `3327e01d12ffb8dc`), the operator recorded and recognized a
16-step take in BUF1 using NOW. On the next test the device screen showed
BUF2, MAIN, LEN 4, START STEP, target 4 and `USE 16 STEPS NORMAL`.
The stock PAGE SETUP screen showed PER PATTERN, LENGTH 64/64 and SPEED 1x.
After changing the scratch pattern to 16/16 at 1x, the operator confirmed
that the STEP take worked on the same device. This was a listening test over
Overbridge. The sample-level onset measurement below comes from the emulator.
To reproduce that 0.3.0 trial, use a scratch pattern. Outside Sketchbook, open FUNC+PAGE
and check PER PATTERN mode, LENGTH 16/16 and SPEED 1x. Exit with NO, start
playback, and arm BUF2 with FUNC+SONG. Sketchbook’s LEN controls the take
duration independently of the stock pattern length.

**Earlier Sketchbook trial, 2026-12-01.** A physical Digitakt II running the
overlap image (Core 0.14.2, image ID `18b9f988bcc9ff11`) reported safe
mode after a power cycle with zero modules selected or loaded. The operator
monitored through Elektron’s Digitakt II standalone app over Overbridge and
heard silence when triggering a stock sample. The headphone and main output
jacks were untested. A USB read of the installed
`digikit/system.dksp` matched the tested package byte for byte. The saved
`dk/fault` record shows the CPU stopped seeing the DSP heartbeat advance.
Its module and fault site fields are empty. After restoring Elektron’s stock
OS 1.17, the operator confirmed that audio worked again on the same unit.
The failed Overbridge session and the separate emulator measurements are
described below.

On Digitakt II OS 1.17, `core/live-samples` owns the recorder, sequencer timing,
sample storage and lifetime of each take. `core/tool-view` routes panel events.
The separately packed [Sketchbook tool](../../../modules/tool/machine-lab/sketchbook/README.md)
supplies the controls.
The two adapters and their public SDK imports are local additions to DigiKit
Core 0.14.2, based on upstream `bb25dcad2`.

## Combined STRETCH profile

For Sketchbook 0.6.0 on DT2 OS 1.17, use disposable, unlinked copies of the
DigiKit staging tree and the machine lab outside Git checkouts. The first
must contain the current sources, device files, resolved port and exact
stock input. The second must include the original Capicola bridge. From
the source checkout, prepare these copies before either link step.

```sh
PYTHONPATH="$PWD" python3 -B runtime/platform/live-samples/tests/prepare-stretch.py "$stage" "$lab"
```

The command prints the resulting DSP L2 region. The exclusions cover
Capicola's cold code, voice states and the existing cache. It also adds
the matched gain adapter to the copied bridge. Repeating the command on
the same inputs leaves them unchanged. Keep these changes local to the
combined profile. The default device file remains usable without Capicola.

Build the recorder and voice modules in that stage, then compose the
machine lab's OS 1.17 module host with that same stage. Include both
`machine-lab/capicola-stretch` and `machine-lab/stretch-host`. The first
only registers the control. Require preflight and verification against
the original OS, and check the renderer receiver before running the guest.
Use the RAM tool with the RAM Core and the restore trial tool with the
128-take Core. See [the build and test record](../../../docs/findings/191-sketchbook-machines.md)
for the matched identities and the panel test.

## Recorder reply driver correction

The corrected OS 1.17 candidate keeps the trial’s 3,008-byte link frame.
The ColdFire driver leaves a disabled exchange at zero and promotes the
2,748-byte stock length only when the previous transfer has completed.
Stock code copies the stock prefix directly to its destination. A pending
read or close snapshots only the 260-byte extension before DMA rearming
and validates that snapshot after the stock call. Unavailable replies
advance the existing request timeout. The DSP section and system companion
are byte-identical to the trial. Firmware SHA-256
`f4b76dc8e6b36396eb7ae81f780fbf52f80e2d0c80dc527e66fee39969bd9d99`.
[Decoded section hashes](../../../out/runs/sketchbook-reply-fix.nfhW1r/section-comparison.json)
and [package preflight](../../../out/runs/sketchbook-reply-fix.nfhW1r/preflight.log).

On the normal ready call the linked CPU executed 11,251 instructions,
down from 25,073 in the trial (stock exchange 10,424). The busy call fell
from 14,944 to 1,122. The active test replaced the DMA staging area on
rearm and recovered the exact expected payload. In the coupled emulator
Sketchbook exported all 48,000 expected PCM bytes. Its native preview
played 375 Hz left and 750 Hz right and released the reader.
[Linked driver checks](../../../out/runs/sketchbook-reply-fix.nfhW1r/linked-driver.json)
and [record, export and preview](../../../out/runs/sketchbook-readback-clients.sZE2mX/fixed-verified/timing/readback-result.json).

The STEP regression also built its smaller module set from the repaired
sources and recorded once on the step-13 edge. It compared 24,000 stereo
frames with the timestamped input and checked the stop gestures.
[STEP timing result](../../../out/runs/sketchbook-reply-fix.nfhW1r/step/timing/timing-result.json)

With the full candidate and zero modules selected, the guest stayed out of safe
mode for the 31-second stability interval and advanced 46,500 DSP heartbeats.
Its triggered internal mix contained 440 Hz in both channels. The quiet
capture was zero.
[Candidate boot](../../../out/runs/sketchbook-reply-fix.nfhW1r/audio/after-idle.json)
and [internal audio](../../../out/runs/sketchbook-reply-fix.nfhW1r/audio-spectrum.json).

## Overbridge standalone incident

During the failed session on December 1, the Mac’s Overbridge Engine
recognized the Digitakt II, read OS 1.17 and protocol 129, and entered
latency measurement. The device worker repeatedly flagged an unexpected
input signal. The standalone app never opened the device during that
interval. At 18:29:43 JST after stock restoration, the engine reported
normal, the app opened the device, and streaming began.
[Host log timeline](../../../out/runs/sketchbook-reply-fix.nfhW1r/overbridge-session.json).

The emulated firmware advertises the Overbridge interface and primes its
USB endpoint. To inspect later packets, the test supplies the guest with
the state of an already-established stream. With the recorder-fixed candidate's internal
DSP mix at digital zero, its USB packet queue contained the Core diagnostic
signature and advancing heartbeat at bytes 124–131 of a 140-byte sample
row in endpoint 0x83. These bytes span parts of the stereo reverb and chorus
returns. The quiet candidate generated 240 diagnostic headers in 1,103 queued
packets. The failing trial, the matched Core with stock reply
transport and the unmodified upstream DigiKit 0.14.1 device preset also
emitted them. Elektron’s unmodified OS 1.17 left the four
channels silent. This identifies a shared Core audio-data collision. Its
effect on Elektron’s host calibration and the relationship to the DSP safe
mode on the device remain open. Ordinary emulator WAVs measure the internal
DSP mix. The guest packet test ends before USB delivery to the standalone app.
[Guest packet comparison](../../../out/runs/overbridge-ep3.j4RSsh/comparison.json)
and [Digitakt II channel map](https://github.com/dagargo/overwitch/blob/8b7b0a67eac0741bfedd3bc23b485ad9d912c9e0/res/devices.json).

## Digitakt II Overbridge transport correction

On OS 1.17, Core now preserves the entire 2,748-byte stock reply that supplies audio to USB. The same
3,008-byte transfer carries the watchdog and loader data after the audio. Sketchbook
uses the final 120 bytes for a 36-byte header and up to 84 bytes of recorded PCM
per reply. This reduces the amount returned per block from 224 bytes.
[Wire layout and service compatibility](../dsp-link/README.md#digitakt-ii-os-117-reply).

The two emulator builds use Core 0.14.2. One has the standard device module selection.
The other has the same seventeen built-ins as the recorder trial. Full package
preflight passed for both. Bootstrap, updater and boot-data sections match stock.
[Standard Core preflight](../../../out/runs/overbridge-fix/core/preflight.log)
and [Sketchbook preflight](../../../out/runs/overbridge-fix/sketchbook/preflight.log).

With the emulated DSP mix silent, each corrected guest produced 12 consecutive USB
packets with zero in all 7,056 DSP-sourced audio bytes. In the same capture,
stock was silent, and the earlier recorder-fixed build produced 108 nonzero bytes
including three diagnostic headers. [Guest USB comparison](../../../out/runs/overbridge-packets/comparison.json).

In the native packetizer test, each image produced the same 4,900 bytes as stock
for 35 frames of identifiable multichannel audio. The recorded input included
distinct positive and negative samples on the stereo reverb and chorus returns.
On both candidates the linked reply driver also withheld a partial heartbeat
update until a complete transfer arrived. Sketchbook exported all 48,000 bytes
of the reference stereo recording, then its preview played 375 Hz on the left
and 750 Hz on the right. [Linked driver results](../../../out/runs/overbridge-fix/five-drivers.json)
and [recording and preview](../../../out/runs/overbridge-fix/sketchbook-readback/timing/readback-result.json).

The DT2 machines and FX services need matching builds if a selected module uses them.
With the rebuilt services installed on the emulated card, both SHOT and Freqshift
loaded. With their previous services, Core refused both content modules and
reached its normal UI. Sketchbook alone used its built-in recorder service.
[Matched services](../../../out/runs/overbridge-fix/matched-services-final/service-result.json)
and [previous services](../../../out/runs/overbridge-fix/legacy-services-final/service-result.json).

On the exact seventeen-module image, the one-shot recorder started once at the
emulated step-13 edge and captured 24,000 stereo frames. With SHOT also loaded,
the held voice finished playing its previous take after replacement. The next
trigger played the new take. [Recorder timing](../../../out/runs/overbridge-fix/sketchbook-step/timing/timing-result.json)
and [held voice and retrigger](../../../out/runs/overbridge-fix/sketchbook-overlap-final/timing/overlap-result.json).

In a normal boot with zero modules selected, standard Core reached stable status
after 31 emulated seconds. Its internal mix was silent before the test note and
peaked at 440.19 Hz in both channels after triggering the stock sample.
[Boot state](../../../out/runs/overbridge-fix/core-audio/after-idle.json)
and [internal mix spectrum](../../../out/runs/overbridge-fix/core-audio/spectrum.json).

Both images recovered from a 600-block interruption to incoming replies. During
a sustained interruption the DSP-local counter continued advancing, the CPU
heartbeat stayed frozen, and the watchdog restarted each guest into reason-4
DSP safe mode. Both saved a DSP fault with an empty module name. The voice and
FX dispatch tests separately checked the module-call stage on both alternating
buffers. [Standard Core watchdog](../../../out/runs/overbridge-fix/core-hold/hold-safe-boot.json)
and [Sketchbook watchdog](../../../out/runs/overbridge-fix/sketchbook-hold/hold-safe-boot.json).

The standard build uses `patchkit apply --set device`. For the recorder build
use `--modules core/live-samples,core/tool-view,core/ui,core/health,core/input,core/rows,core/dyndsp,core/dynfx,core/lfo-table`.
Both use the stock OS 1.17 image. Pass the resulting image as
`SKETCHBOOK_TEST_IMAGE` for the STEP, readback and overlap tests below.

To reproduce the guest USB capture, use the stock-audio regression environment
below. Supply an image with its matching plan and system package and run the
following command once for each module selection, with a fresh run directory.
The test opens the emulated USB interface and supplies the stream-completion
state that a host normally establishes. The hardware trial above records
standalone app playback. Its calibration timing was not measured.

```sh
CORE_AUDIO_OVERBRIDGE=1 pnpm exec vitest run --config tests/regression/vitest.config.ts \
  --project runtime core-stock-audio.manual.device.test.ts -t 'quiet Overbridge packets'
```

## Core audio baseline

For a comparison with this trial, use the upstream DT2 `device` patch set
from an unmodified export of `bb25dcad26f6f1676ff4b92038f48a9ecef98e74`.
That revision reports Core 0.14.1. The hardware-trial image also carried
the live-samples and tool-view adapters. They are part of its firmware even
with an empty module selection. In particular, live-samples extends the
regular CPU/DSP reply from 2,748 to 3,008 bytes and runs additional code
on each DSP audio block. Either a stalled DSP or stale replies can make
the observed heartbeat stop advancing.

The upstream firmware has image ID `6c6d64d0a634a761` and SHA-256
`9d43c17e012dd807c49d6224be27cbd4e016ceb7b4911d6e6d0bf9e61d5ef54b`.
Its matching companion SHA-256 is
`3d208fcab951b8098ce657240aa9778ef136b9b6dba29b78b085e17fafe0a0e1`.
Patchkit's offline `flash --set device --dry-run --save` reproduced both
files byte for byte. [Transfer dry run](../../../out/runs/upstream-core-audio.Mj5zDo/flash-dry-run.log).

To exercise either exact pair, set `CORE_AUDIO_IMAGE` to the absolute
path of the `.syx` with its sibling `.plan.json` and `.dksp`, and
`CORE_AUDIO_RUN` to a new empty output directory. In the regression
environment described below, run
`pnpm exec vitest run --config tests/regression/vitest.config.ts --project runtime core-stock-audio.manual.device.test.ts`.
The test seeds a 440 Hz sample in a stock project on an emulated card with
zero modules selected. After the normal boot stability period it compares
silence with the same track triggered. The recorder input model stays off.

Both images passed on 2026-12-01. Each ran for 31 emulated seconds before
playback, reported a stable boot with zero selected and loaded modules,
and kept its DSP heartbeat moving. The untriggered captures had zero peak.
Both triggered captures contained the 440 Hz reference with peak 0.02677.
The emulator did not reproduce the physical stall. The upstream image still
needs a stock-sample playback check on the physical Digitakt II.
[Upstream audio result](../../../out/runs/upstream-core-audio.Mj5zDo/baseline-watch.4QQq4n/audio.json)
and [experimental audio result](../../../out/runs/upstream-core-audio.Mj5zDo/experimental-watch.nWvuDa/audio.json).

## Isolating the DSP reply path on OS 1.17

The offline comparison keeps the trial’s Core 0.14.2, seventeen built-in modules
and exact `system.dksp` in both images. The Sketchbook variant reproduces the
failed trial package byte for byte. The control retains the recorder and tool
code but restores the stock ColdFire reply driver entry, DSP startup frame
length and DSP LP0 handler. It uses upstream’s DT2 audio-block tail, which
skips recorder readback. Removing these hooks changes some link addresses.
Both images passed preflight. The control is an audio diagnostic with
preview/export readback disconnected.
[Decoded entry bytes](../../../out/runs/sketchbook-readback-ab.u95ECb/decoded-sites.json)

With zero selected modules and ordinary reply delivery, both images advanced
46,500 DSP blocks over the 31-second idle test. Both untriggered WAVs were
digitally silent. Both triggered stereo WAVs peaked at 0.02677 and contained
the reference tone (440.19 Hz FFT peak at 48 kHz).
[Paired audio measurements](../../../out/runs/sketchbook-readback-ab.u95ECb/ordinary-audio-check.json)

The following command rebuilds the original stock-exchange control and
recorder-fixed image from their source checkout and copies the hash-checked
failing trial. Set `run` to the printed directory to compare those three
drivers. A fourth image argument exercises the private diagnostics and
84-byte recorder payload in the Overbridge transport build. A fifth image
argument covers Core with the recorder absent.

```sh
uv run --offline --no-sync python runtime/platform/live-samples/tests/build-readback-comparison.py --source ../digikit-core-sketchbook
RUSTUP_TOOLCHAIN=1.98.1 CARGO_TARGET_DIR=out/native/target \
  cargo run --offline --release -p elektron-native-boot --example dt2_reply_driver -- \
  "$run/stock-exchange/runtime.syx" "$run/sketchbook-exchange/runtime.syx" "$run/fixed-exchange/runtime.syx"
```

With configured length zero and the link ready, the control left the receive
buffer alone. The trial wrapper published its staged bytes and armed both
DMA channels for 3,008 bytes. With normal configuration both images published
a stale or partially updated heartbeat when those bytes were staged. Both
published a fresh heartbeat after delivery completed. For an ordinary ready
call the trial executed 25,073 ColdFire instructions and the control executed
10,424. These counts measure code executed in the interpreter. Physical
execution time depends on CPU, memory and bus timing.
[Driver cases](../../../out/runs/sketchbook-readback-ab.u95ECb/coldfire-cases.json)

A passive watch on the configured length from cold reset through emulator
readiness recorded the stock initializer setting 2,748 before the first normal
exchange on both images. The trial then wrote 3,008 on every normal exchange.
The zero-length divergence required a constructed driver state in these tests.
In this cold-boot model the DSP runs to idle before the CPU starts.
[Cold-start trace](../../../out/runs/sketchbook-readback-ab.u95ECb/startup-trace/result.json)

In 65 consecutive normal exchanges on each ready image, an in-flight
probe observed every change to the diagnostic header and heartbeat after
the modeled SPI read of those words. This checks one assumed link phase
and clock rate. The emulator still delivers each reply as a snapshot.
[In-flight comparison](../../../out/runs/sketchbook-readback-ab.u95ECb/inflight-heartbeat/comparison.json)

The bounded emulator command `dspi2.rx_hold` can leave the previous receive
frame in CPU memory for a specified number of deliveries. The DSP receives
commands and renders subsequent blocks, and DMA completion continues. In the
stock-audio regression environment, set `CORE_AUDIO_HOLD=1` and select the
case `-t 'stale CPU replies'` for each image. The 600-delivery hold clears
before the watchdog trips. During the sustained hold, both CPU heartbeats
stayed frozen while the DSP-local counters advanced. Both guests restarted
into DSP safe mode (reason 4) and saved a DSP fault with zero site, stage, id,
step and last address, and an empty module name. This establishes a way to
produce the device's recorded fault with an executing DSP.
[Control fault](../../../out/runs/sketchbook-readback-ab.u95ECb/stock-exchange/hold.Jx00Jf/hold-safe-boot.json) and
[trial fault](../../../out/runs/sketchbook-readback-ab.u95ECb/sketchbook-exchange/hold.9fFi0M/hold-safe-boot.json).

After the automatic reset the injected hold cleared. While both guests still
reported reason 4, triggering the stock sample produced the same 440 Hz
stereo tone and peak as the ordinary boot. The quiet captures stayed at zero.
This reproduces the safe-mode display and persisted fault. The operator’s Overbridge listening path is covered by the separate USB investigation above.
[Immediate safe-mode audio](../../../out/runs/sketchbook-readback-ab.u95ECb/safe-audio-check.json)

## Sketchbook 0.4.0 and live-samples 0.2.0

STEP uses the current PER PATTERN length at 1×, up to 128. The service reports
the editable range even with transport stopped. Arming requires playback.
Encoder G selects the step. Holding FUNC advances G in 16-step increments.
BAR retains its 16-step pattern requirement.

Each completed generation stores its stock TRIG LEN at capture. An assignment
to ONESHOT writes the sample slot and the destination track’s default TRIG LEN.
A full take keeps its requested step count when assigned at a different tempo. An
early finish uses the shortest available gate that covers its frames at the
capture tempo. FREEZE and paste use the same generation metadata.

On December 2, 2026, the emulator ran the combined Core and module on OS 1.17.
Each STEP case started once on the observed native edge and matched all
24,000 captured frames in both channels. The 16-step case also preserved its
take across disarm and STOP.

| Pattern steps | Target step | Armed on step | Edge and recorder onset (48 kHz ticks) |
| ---: | ---: | ---: | ---: |
| 16 | 13 | 13 | 506,208 |
| 64 | 64 | 3 | 716,128 |
| 128 | 128 | 3 | 1,157,728 |

In the assignment regression, the emulator recorded at 120 BPM and assigned
at 116 BPM. The 5,728-frame early finish selected a one-step gate, and pasting
the original four-step FREEZE selected four steps. A sequenced note from that
track retained both recorded test tones in the final 48 ms of the take.

## Build the matched files

Run these commands from this DigiKit checkout with its toolchain configured.
The module is discovered in `modules/tool/machine-lab/sketchbook/`. The
explicit module selection below reproduces the 17 built-ins in the
December 1 Core configuration. Use a local copy of the stock OS 1.17 file.

```sh
pk=dist/patchkit/patchkit
mkdir -p out/sketchbook
"$pk" build core/runtime core/input core/dsp-link core/sample-pool core/live-samples core/tool-view
"$pk" apply --firmware firmware/Digitakt_II_OS1.17.syx \
  --modules core/live-samples,core/tool-view,core/ui,core/health,core/input,core/dynfx,core/dyndsp,core/dsp-voice,core/lfo-table \
  -o out/sketchbook/runtime.syx --plan out/sketchbook/runtime.plan.json \
  --addrmap out/sketchbook/runtime.addrmap.json
"$pk" pack machine-lab/sketchbook --device dt2 -o out/sketchbook/sketchbook.dkm
"$pk" preflight out/sketchbook/runtime.syx
```

The local 0.4.0 build uses the three files below. Its system package matches
the December 1 trial byte for byte.

| Sketchbook 0.4.0 build | SHA-256 |
| --- | --- |
| `runtime.syx` | `ff686436160de8887b19fb4438668eb1418b477e834fce3a132b780d0c94bc67` |
| `runtime.dksp` | `dfa1e0b17593880409d4adb985bc674b87e44e70b30121220ba98f6a38ba149e` |
| `sketchbook.dkm` | `3864ef2a25f0cb4b30d697d303153bff6f619dfb19587403ae040819c3d6c339` |

The December 1 trial used Core image ID `3327e01d12ffb8dc`. Compare whole-file
SHA-256 values when reproducing it.

| File | SHA-256 |
| --- | --- |
| Stock `Digitakt_II_OS1.17.syx` input | `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5` |
| `runtime.syx` | `938774351794cabf612b985a2cfba146e65b52d32bf1cc8dd893bb24d396f7b6` |
| `runtime.dksp` | `dfa1e0b17593880409d4adb985bc674b87e44e70b30121220ba98f6a38ba149e` |
| `sketchbook.dkm` 0.3.0 | `b74921b43da0799085e03ab839f532c414291ecf5098403c7cebb393d40143eb` |

Paths under `out/runs/` in this guide refer to local evidence from the original
trials. The commands use the tracked sources and write fresh artifacts under `out/`.

The regression boots the patched image, puts the matching `runtime.dksp` in
the emulator store at `digikit/system.dksp`, and selects `modules/sketchbook.dkm`.
For configurations that also use the loadable samples service, rebuild
`core/services/samples` with this checkout so it can drain its DSP readers
during a project clear.

## Run the timing regression

Use the repository's DT2 OS 1.17 regression environment with this checkout's
`digi-emud`, the DT2 SHARC core library, `plusdrive`, and a ready-card
fixture. The test installs a timestamped stereo signal at the recorder input.
It drives the controls through button and encoder events.

```sh
export SKETCHBOOK_DKM="$PWD/out/sketchbook/sketchbook.dkm"
export SKETCHBOOK_TEST_IMAGE="$PWD/out/sketchbook/runtime.syx"
for mode in step step64 step128 legacy assignment; do
  SKETCHBOOK_TIMING="$mode" SKETCHBOOK_RUN="$PWD/out/sketchbook/test-$mode" \
    DIGI_COLD_RELAX_FS=1 pnpm exec vitest run --config tests/regression/vitest.config.ts \
    --project runtime recorder-step.manual.device.test.ts || exit 1
done
```

STEP arms while step 13 is playing and records exactly once on its next
occurrence. The step64 and step128 cases choose their respective last step with the
transport stopped, then cross the preceding pages before capture. The
assignment case checks stored lengths and playback on a sequenced track.
The timing tests allow up to 96 recorder-clock ticks (2 ms) between the
observed step edge and recording onset. At 120 BPM and LEN 4, they compare
all 24,000 frames in both published DSP channels with the input. The step-13
case repeats that comparison after disarming with FUNC+SONG and bare STOP. The legacy case
checks BAR on the next downbeat and NOW from step 4. Each timing run writes its
measured onset, edge, frame count and artifact hashes to
`timing/timing-result.json`.

## Play a held BUF across STEP replacement with SHOT loaded

The `overlap` case boots the same Core version with the DT2 machine and DSP
adapters enabled. SHOT holds a file-backed stereo sample in its own pool.
The test assigns BUF1 to the stock ONESHOT on track 1, holds the first take
across a STEP capture on step 13, then releases and triggers the track again.
It checks the sample data, both stock voice readers, and the stereo mix.

Build the companion files from the same checkout. The SHOT test helper uses
the samples service address map to locate its DSP table.

```sh
pk=dist/patchkit/patchkit
export SKETCHBOOK_COMPANIONS="$PWD/out/sketchbook/companions"
mkdir -p "$SKETCHBOOK_COMPANIONS" dist/modules/dt2
"$pk" pack digikit/shot --device dt2 -o "$SKETCHBOOK_COMPANIONS/shot.dkm"
"$pk" pack test/track-select --device dt2 -o "$SKETCHBOOK_COMPANIONS/track-select.dkm"
"$pk" pack core/services/machines --device dt2 -o "$SKETCHBOOK_COMPANIONS/machines.dks"
"$pk" pack core/services/samples --device dt2 -o "$SKETCHBOOK_COMPANIONS/samples.dks" \
  --addrmap dist/modules/dt2/samples.addrmap.json
"$pk" port build --device dt2 --version 1.17 --out "$SKETCHBOOK_COMPANIONS"
for swap in 0 1; do
  SKETCHBOOK_TIMING=overlap SKETCHBOOK_SWAP_TAKES="$swap" \
    SKETCHBOOK_RUN="$PWD/out/sketchbook/overlap-$swap" DIGI_COLD_RELAX_FS=1 \
    pnpm exec vitest run --config tests/regression/vitest.config.ts \
    --project runtime recorder-step.manual.device.test.ts || exit 1
done
```

Both runs use the regression environment and `SKETCHBOOK_DKM` from the timing
test above. The second run exchanges the old and new stereo tones. Each run
writes `timing/overlap-result.json` and `timing/replacement-output.wav`.

On 2026-12-01 both cold boots passed with runtime image
`717dff53c092f802c4f7d485d581e11e3e75c30468a4e7a4db59d29e4ae9e315`.
Both ONESHOT readers advanced through the old take during recording and after
publication. The next trigger selected both planes of the new take. SHOT's
2,400-frame stereo file retained its handle token and exact PCM in both runs.
Local evidence is in
[`overlap01`](../../../out/runs/sketchbook-current/overlap01/timing/overlap-result.json)
and [`overlap-swapped01`](../../../out/runs/sketchbook-current/overlap-swapped01/timing/overlap-result.json).
