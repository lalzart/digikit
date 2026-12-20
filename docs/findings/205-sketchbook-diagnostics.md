# Sketchbook diagnostics from a completed guard run

20 December 2026 · Digitakt II OS 1.17 · Sketchbook 0.7.0 · downstream DigiKit

## Read a report [D]

Run from the downstream root with Node 24. Set `RUN` to a completed guard or guard-retry run directory. The [adapter](../../runtime/platform/live-samples/tests/sketchbook-diagnostics.ts) reads only named JSON files under `timing` and writes a single JSON object to stdout. It can also be imported as `diagnostics(directory)` with the timing directory as its argument. It starts no device session and adds no work to the audio callback.

```bash
t=runtime/platform/live-samples/tests
node "$t/sketchbook-diagnostics.ts" "$RUN/timing"
node_modules/.bin/vitest run --config vitest.host.config.ts "$t/sketchbook-diagnostics.test.ts"
```

## Consumer contract [D]

Check `schema` for `digikit.sketchbook.diagnostics.v1` and `source` for `emulator`. The adapter omits guest addresses, paths, sample data and raw error messages. A future Thru view could read this JSON offline.

| Field | Interpretation |
| --- | --- |
| `issues` | Missing or invalid input, with a filename and reason. The command still prints the available evidence and exits 1. A zero exit means the inputs parsed. Check the counters separately. |
| `status` | Final emulator status or null. Missing audio blocks, underruns, stalls and error flags are separate. Model load covers the final reported window only. Missing optional measurements stay null. |
| `checkpoints`, `latestStage` | In scenario order, through the latest valid observation. Restored, exporting and saved are required. Failed-link, retired and reused depend on the scenario and report vintage. Reuse needs a retirement checkpoint. |
| `heldBytes`, `highWaterBytes`, leases | Occupied bytes at each checkpoint, historical peak and outstanding export and preview leases. The adapter checks allocation totals and rejects overlapping extents. Older-epoch and quarantined bytes can overlap. |
| `lastScan` | The allocator's last search, explicitly historical or null. A release or native load may already have changed free space and the largest gap. |
| `failures`, `linkFailureObserved` | Negative recorder results seen at checkpoints and presence of a failed-link checkpoint. This is sampled evidence. The same result can persist across several checkpoints. |
| `retirement.pendingSerial` | Outstanding serial at the latest valid checkpoint, or null. A cleared serial alone cannot prove release. |
| `retirement.confirmed` | A matching release with stage, token and byte count, or null if evidence is insufficient. The receipt can arrive before the saved checkpoint on retry. |
| `retirement.reused` | Whether a later observation shows a different ready token occupying that exact block and extent in the same epoch. Null if the comparison is unavailable. |

Confirmation requires one retirement increment, a cleared serial, unchanged epoch and send-failure count, exactly one lost unleased allocation, matching receipt and byte delta, and preserved identities for all survivors. The adapter compares failed-link to saved for an early receipt, or saved to retired. Posting and acknowledgment can both occur between snapshots, so the first observation need not show a pending serial. It retains that evidence when a later allocation reuses the block.

## Checks [D]

Archived `cleanup-retry-1` ended at saved with three blocks holding 294,912 bytes, no old-epoch or quarantined bytes, no leases and serial 3 pending. The report preserves the injected link failure and leaves release and reuse unconfirmed. Final emulator counters showed zero missing blocks, underruns and stalls. The [host tests](../../runtime/platform/live-samples/tests/sketchbook-diagnostics.test.ts) exercise early and late receipts, conflicting evidence, exact reuse, overlapping categories and incomplete inputs.

This is a snapshot of emulator evidence. Real-time reporting in Thru, physical-device performance and audible playback remain unverified.

On the [extended run](203-sketchbook-retirement.md), the same command reported six valid checkpoints, no input issues, retirement of token 3 for 32,768 bytes at `retired`, no pending serial, and `reused: true`. This confirms that the adapter distinguishes the two outcomes on actual emulator output.
