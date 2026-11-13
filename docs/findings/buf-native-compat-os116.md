# BUF/Sketch native compatibility — OS 1.16

Savepoint note, 2026-11-13: this historical audit and its helpers are being
preserved on `codex/buf-native-compat-os116`. The counterfactual builder now
accepts a commit containing only these helpers and this note, while requiring
the authenticated upstream ancestor and an unchanged upstream source tree.
The original replay evidence below retains its original helper hashes; this
savepoint does not rerun the audio comparison or change the active runtime.

2026-10-23 JST. Candidate `38dfbe4ae88263511eed95691c07fc07e17b6f26`;
active lab baseline `277760aad51b036a4756db051409d4d3b1eeccbc`.

**Recommendation: retain the active lab baseline until the native recorder
adapter is integrated and checked.** The reply discrepancy itself is explained:
the candidate corrects old SIMD instruction omissions. Reintroducing those
omissions reproduces every baseline reply, master-mix sample and DAC-ring sample
exactly. Do not change the candidate to reproduce the old sound, and do not use
the baseline's final output as the correctness oracle for this migration.

The candidate is suitable for continued opt-in native playback/integration work.
There is no remaining unexplained reply mismatch in this saved-page scenario.
This result does not qualify native recording or switch the default backend.

## Cause and causal controls

Both engines start with the same canonical prepared state, exact firmware,
fixture options, A/B LP0 pages and 96 wire frames. Original migration voice and
reply bytes are reproduced exactly. The two relevant upstream corrections are:

1. `ed02999d`: Type 17 immediate loads in SIMD also write the complementary
   register. The old engine leaves the S register or complementary status
   register stale.
2. `bf9ee278`: the parallel computation in Type 7a and Type 9a/11a executes in
   both processing elements. The old engine updates only PEx, leaving PEy
   data/flags stale in downstream processing.

These are the documented rules in Analog Devices' public
[SHARC+ programming reference, revision 1.5](https://www.analog.com/media/en/dsp-documentation/processor-manuals/SC58x-2158x-prm.pdf),
printed pages 16-16/17, 14-46/47 and the SIMD computation/flow descriptions.
The current source implements them in `forms_move.py`, `forms_dag.py` and
`forms_flow.py`. The lab's old conditional-MODIFY extension preserves the old
unconditional compute behavior; its FEXT shim does not correct these omissions.

An isolated diagnostic build changes only those three source files to suppress
the newly implemented complementary writes/computations. The files are restored
before compilation. The generated diagnostic core and binary remain ignored.
Firmware, packets, PCM, expected hashes and transport code are unchanged.

| Native semantic intervention | Result over the same 96 blocks |
| --- | --- |
| Candidate, unchanged | Reproduces the earlier candidate voice/reply bytes |
| Old Type 17 behavior only | Changes final output/replies, does not reproduce the baseline |
| Old Type 7a/9a/11a behavior only | Changes final output/replies, does not reproduce the baseline |
| Both old behaviors | **Exact baseline voice, whole replies, master mix and DAC ring** |
| Old Type 6 shift behavior only | Same signal/replies as candidate; not the signal cause here |
| Old PEy accumulator mapping only | Same signal/replies as candidate; not the signal cause here |

The early register/branch traces exposed other corrected semantics too. A stale
SIMD shift flag changes a branch at OS1.16 `0xb81b4c`, but reverting Type 6 alone,
including together with Type 17, does not explain the signal difference.
Its initial diagnosis is retained as an excluded lead, not the final cause.
Exact causal closure of all output bytes requires no transport/endian fix,
reply masking, firmware patch or expected-result regeneration.

## What changes at each evidence layer

All block numbers below are zero-based. Four phases are unchanged:
A/frozen A (12), retained A while publishing B (12), B/frozen A (48), later
frozen A (24). Each ring block contains 32 stereo frames.

| Observation | Baseline versus candidate |
| --- | --- |
| All 32 voice work buffers | Exact in all 96 blocks |
| Complete 2,748-byte replies | 13,587 differing bytes in 92 blocks, first at block 4 / wire offset `0xb2` |
| Master mix at `0x25f180` | 94 blocks differ, first at block 2 |
| Just-written DAC-facing ring at `0x261cc8` / `0x261dc8` | 94 blocks differ, first at block 2 |
| Ring signal difference | RMS 0.09441024 full scale; much larger than rounding noise |
| Candidate repeat and stock-DSP comparator | Exact voice, replies, master mix and ring in all 96 blocks |

Thus final modeled output **is affected** despite exact voice PCM. The changed
reply data is not merely an administrative acknowledgement. It lies in the
packed signal rows `[0x1c,0xa9c)` and in the timing word at `+0x14` (only its
wire bytes `+0x16/+0x17` differ here). The trailer is exact. The stock handler's
`0x1c75a9..0x1c75c4` reads EMUCLK, subtracts the entry timestamp and stores the
timing word; it is an emulator instruction-count observation, not physical load.

The original CPU packed-source accessor, OS1.16 `0x4002d36c`, was executed on
block 7 from each saved reply. Selectors 36, 37 and 38 return different signal
values. The paired-old-semantics control returns the baseline values exactly.
This is a bounded CPU consumer check, not a completed recording. The ordinary
source-selector builder at `0x4002d852` selects input 0/1, per-track pairs and
40/41; the changed 36..38 values should not be relabeled as a recorded BUF take.

## Recording and the adoption gate

**An actual captured-take difference is unqualified.** This check makes zero
recordings and runs no recorder ARM, normalization, capture/readback or FREEZE
job frontend. It replays already accepted immutable generations.

There is a concrete native integration blocker: at this revision
`packages/emulator/machine/src/board.rs::dspi1_rx_request` completes the recorder
command/response DMA with zero bytes. It has no nonzero recorder peer. The
existing lab's `NativeFlexInput` / recorder helpers explicitly model commands
0..5 and supply capture/readback data; that input model is separate from the
DSP reply stream. The first native migration slice has not ported that frontend.
A successful DMA completion with zeros cannot establish recording correctness.

Before changing the default lab dependency/backend:

1. Port the bounded BUF/Sketch ARM/capture/FREEZE job frontend to the native CPU
   API, preserving the authenticated-reference constructor and exact firmware.
   Supply a deterministic nonzero recorder input/readback model at the declared
   peer boundary; preserve the old model's evidence scope.
2. Run one bounded two-take flow through the original recorder/normalization,
   worker and LP0 publication: empty BUF A, FREEZE A, replace with B, retain
   old readers and retrigger current B/frozen A. Check readback PCM against
   the supplied input and normalization behavior, plus cancellation/refusal.
   A zero-input or disconnected peer must fail qualification.
3. Check the native CPU's reply consumption and final ring in that coupled
   flow, with exact repeat and stock compatibility. Keep voice and final-output
   assertions separate. Use documented native semantics and independent signal
   checks for new expectations; do not demand old final-output parity.
4. Record the native library/core/state/input fingerprints in an opt-in fixture
   and then deliberately change pins/backend only after those checks pass.

The existing constructor, application-startup and Sketch-render results do not
need another broad rerun to diagnose this difference. Actual DSP boot ROM,
physical timing, listening and hardware remain separate; they are not claimed
or silently introduced as prerequisites for a bounded host-emulator migration.

## Evidence and reproduction

Result directory: `out/runs/buf-reply-compat-01/` in this isolated checkout.
[`report.json`](../../out/runs/buf-reply-compat-01/report.json) contains full
unmodified hashes/counts and exact-repeat/stock/causal checks.
[`verification.json`](../../out/runs/buf-reply-compat-01/verification.json) indexes
input, library, source, test and preservation evidence. Raw failed/excluded
attempts, state/branch traces and all individual causal controls are retained.

Reproduction uses the existing private lab fixture
`sketch-native-migration-20261023-07`. Its candidate MAIN is
`cfec08206f18de3ae235ebaad92f4bd9750ba2247a820dd71c576e0a3a1a986c` and DSP is
`2ede0c37df1374f19c0d88c3130c2db2d1fc42ba7a98bd9e52a96d0dd13eb53a`.
The complete container hash remains
`f63af38c3979fcbf4508db20818357df8aeb94a2498a26736d5387449896ed55`.

From this detached `38dfbe4` checkout, use new output paths. `NATIVE_PY` is the
preserved current-main `.venv/bin/python`; `LAB_PY` is the configured lab Python.
No dependency installation or pin update is needed:

```sh
LAB=/Users/lanceship/Documents/Codex/dt2-machine-lab
NATIVE_PY='../digikit-main/.venv/bin/python'
LAB_PY='../digikit/.venv/bin/python'
RUN=out/runs/buf-compat-FRESH
mkdir -p "$RUN"
"$LAB_PY" -B tools/sharc_dev/buf_compat/probe.py old "$RUN/old96" --blocks 96 --lab "$LAB"
"$NATIVE_PY" -B tools/sharc_dev/buf_compat/probe.py new "$RUN/new96" --blocks 96 --lab "$LAB"
"$NATIVE_PY" -B tools/sharc_dev/buf_compat/probe.py new "$RUN/current-repeat96" --blocks 96 --lab "$LAB"
"$NATIVE_PY" -B tools/sharc_dev/buf_compat/probe.py new "$RUN/current-stock96" --blocks 96 --stock --lab "$LAB"
"$NATIVE_PY" -B tools/sharc_dev/buf_compat/counterfactual.py "$RUN/causal-build"
"$NATIVE_PY" -B tools/sharc_dev/buf_compat/probe.py new "$RUN/old17-7flow-96" --blocks 96 --lab "$LAB" --library "$PWD/$RUN/causal-build/target/release/libsharc_native.dylib"
"$LAB_PY" -B tools/sharc_dev/buf_compat/cpu_sources.py "$RUN" --lab "$LAB"
"$NATIVE_PY" -B tools/sharc_dev/buf_compat/summarize.py "$RUN" --lab "$LAB"
```

The `--library` exception is for an explicitly changed diagnostic core. It
locally bypasses the normal core-fingerprint equality check and records the
binary hash. The normal candidate path keeps the upstream fingerprint guard.
The counterfactual must never be installed as an emulator fix.

Focused existing semantic checks: 102 passed, one skipped, 25 subtests passed
across the SIMD-shift/MR, Type 17, Type 7a and SIMD-trace files. Focused Ruff
passes for the delivered diagnostics. The final delivered replay and causal
builder reproduce the recorded hashes. No existing DSP/adapter behavior was
edited, so no broad lab regression or repeat SINE suite was run for this audit.

## Preservation

The isolated checkout is `work/digikit-buf-compat-20261023`, detached at the
candidate. All existing tracked upstream source bytes are restored exactly;
only this note and diagnostic helper files are added. `work/digikit-main` and
the lab dependencies remain at their original revisions. The lab doctor passes.
No lab source, dependency pin, accepted BUF firmware or fixture is edited.
No commit, push, publication, dependency replacement or hardware transfer occurs.

The live lab has concurrent front-end edits. Differences from the earlier
migration manifest include `lab/sketch.py`, `lab/buf_next_bar.py`,
`machines/buf-next-bar/contract.json`, `scripts/check-sketch-arm.py` and
`scripts/check-sketch-dsp.py`. None is edited by this diagnostic. A strict
whole-lab freeze check was refused and retained in
`verification-source-drift.json`. The delivered replay instead checks every
imported lab helper against the migration manifest and authenticates the sealed
binaries and relevant input artifacts. It does not qualify those concurrent
front-end edits or claim a new whole-lab source freeze.
