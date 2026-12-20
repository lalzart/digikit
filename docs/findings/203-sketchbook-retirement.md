# Sketchbook memory after a failed save

20 December 2026 · Digitakt II OS 1.17 · Sketchbook 0.7.0 · 128-take project trial

## Two independent checks [D]

Finishing the project link makes the new recording durable. The old samples can still have readers. Reuse requires a separate DSP reply and the allocator's final ownership check. The [previous run](202-sketchbook-layout-and-ownership.md) stopped with a retirement pending.

The [host test](../../runtime/platform/live-samples/tests/arena-unlink-host.inc) fills the allocation table, retires a project take, records MAIN into the same range and publishes the replacement in the same row. During a second retirement, it replays the first reply. The row, project epoch and both range endpoints match. The token and serial differ. The test requires the replacement to stay ready with the same byte count until its own reply arrives.

Run from the downstream root with the native test prerequisites installed.

```bash
t=runtime/platform/live-samples/tests
node_modules/.bin/vitest run --config vitest.host.config.ts "$t/arena.test.ts"
```

All 20 arena tests passed. The unlink scenario also passed with AddressSanitizer and UndefinedBehaviorSanitizer across the four configurations with 32, 64, 96 and 160 allocation entries. These are host tests with simulated DSP replies.

## Coupled emulator procedure [D]

Use the [two-take card and bundled profile](198-sketchbook-stabilization.md#repeat-the-checks) with the [failed-link procedure](199-sketchbook-project-guard.md) and `SKETCHBOOK_RECALL_PAIR=guard-retry`. Use a fresh output directory for each run. Keep the original card and the preflighted image unchanged.

The [scenario](../../runtime/platform/live-samples/tests/resident-interrupt.ts) reads both track descriptors, checks the export lease, injects a failure of the link write and retries. It verifies the saved audio and the other track rows. It then waits for the allocator's receipt identifying the old T2 token and extent. A short stereo recording in a different live row asks for the same extent. The check compares its address and identity with the retired take and compares the surviving allocation records and both assigned track descriptors before and after reuse. These checks read the paused emulator without adding instrumentation to the audio path.

## Result [D]

Local run `retire-reuse-1` passed on the same preflighted combined image `bf525dd6facdfcce` as [finding 199](199-sketchbook-project-guard.md). The table counts private sample extents only. All six observations were in project epoch 3.

| Checkpoint | Blocks | Held bytes | Export leases | Completed releases | Pending serial |
| --- | ---: | ---: | ---: | ---: | ---: |
| Restored | 2 | 65,536 | 0 | 2 | 0 |
| Exporting | 3 | 294,912 | 1 | 2 | 0 |
| Failed link | 3 | 294,912 | 0 | 2 | 0 |
| Saved on retry | 3 | 294,912 | 0 | 2 | 3 |
| Retired | 2 | 262,144 | 0 | 3 | 0 |
| Reused | 3 | 294,912 | 0 | 3 | 0 |

The receipt named token 3 and 32,768 bytes. The 7,059-frame stereo recording took token 6 at the same block and left-channel address as the original 14,118-frame mono take. T2 retained replacement token 5 and T9 retained token 4. High water stayed at 294,912 bytes after export. All six reports showed zero preview leases, quarantined bytes, old-epoch bytes and retirement send failures.

Against the earlier `cleanup-retry-1` run, both 56,471-frame channels, the three OLED captures and the LOAD, CREATE, saved-link and frozen-file JSON records matched byte for byte. The extended run reached 17,984 DSP blocks with zero missing blocks, underruns or stalls. Inspect `timing/guard-memory-*.json`, `guard-reuse.json` and `status-final.json` in the run directory.

## Remaining scope [O]

This verifies one release and exact-size reuse during a failed save and retry. Repeated cycles under voice pressure and reader lifetimes during forced project changes remain separate checks. No hardware or listening test was performed.
