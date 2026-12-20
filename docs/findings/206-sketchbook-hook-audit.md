# Combined Sketchbook OS and shared hook audit

20 December 2026 · Digitakt II OS 1.17 · Core 0.14.2 · Sketchbook 0.7.0 · Capicola 0.1.0

## Candidate [D]

The project profile includes 128 saved takes and the STRETCH renderer. Image ID `bf525dd6facdfcce` is byte-identical to [the tested project guard build](199-sketchbook-project-guard.md). Rebuilding the input and tool-view objects after the source cleanup changed only their source digests. The 6 and 45 respective sections, symbols and relocations stayed identical. Recomposition preserved the complete SysEx, including its image ID. Existing module selections still apply.

| File | SHA-256 |
| --- | --- |
| Stock OS 1.17 | `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5` |
| Combined SysEx, 2,278,560 bytes | `692ce969a849d83162ff34dc0f52803444733e3d63f14183c0e63dfa7a2e6531` |

Use the [combined build process](196-sketchbook-single-os.md) with the project guard and the 128-take settings on both processors. Local run `release-hook-audit` used the same pinned composition inputs as `guard3`. Recheck the [plan](../../runtime/platform/live-samples/README.md#audit-a-combined-build) beside the final image and run Patchkit preflight against the stock file. The local build also ran Patchkit verify with the original OS and the staged control and renderer host manifests. Only sections 3 and 7 changed. Stored and decoded sections 2, 4, 5 and 8 matched stock. The bootstrap table word stayed `0x02010000`.

## Scope [D]

The [earlier audit](200-sketchbook-integration-review.md) covered 25 ordinary hooks, one retarget and ten pointer writes. The expanded [checker](../../runtime/platform/live-samples/tests/audit-plan.mjs) adds the following shared adapters. Shared registrations and other data writes are outside the 56-site manifest check.

| Shared adapter | Hooks | Retargets | Responsibility |
| --- | ---: | ---: | --- |
| DSP link | 2 | 1 | Block tail, recorder replies and frame handoff |
| DSP voice | 1 | 2 | Voice rendering and two frame unpack calls |
| FX | 2 | 0 | Processing and sends |
| Platform | 2 | 1 | OS task, MIDI and UI loop |
| Rows | 2 | 0 | Parameter class and machine dispatch |
| Health | 2 | 0 | Idle and block counters |
| Input | 1 | 0 | Key walker before view dispatch |
| Sample pool | 1 | 0 | Pool clear during project changes |
| UI | 3 | 0 | Settings list, destruction and machine view creation |

The checker reads device-filtered operations, site or group claims, destination symbols, encoded branch operands, offsets, return addresses and continuation symbols. Eleven negative controls on disposable plans were rejected, including changed call destinations with recalculated digests, missing or unexpected hooks, incorrect return addresses, a missing continuation and an incorrect project pointer.

For this release, independently compare each patch record with the decoded MAIN or loaded DSP bytes. For appended MAIN segments use their declared destination and payload size. Compare the original bytes at stock sites, including partial anchors. The 210 CPU and 16 DSP patch records covered 225 final spans. One STRETCH constructor write is deliberately replaced by the renderer host. Its first result digest matched the second input digest and the final bytes matched the host target. Each of the five bundle inputs occurred exactly once in MAIN.

Of the 41 hooks, 34 ColdFire and five SHARC continuations retained the original instructions and resumed at the next stock instruction. The selector resolver widens a conditional branch and still reaches the same destination. The health idle and DSP render entry hooks explicitly replace the original instruction sequence. The five retargeted calls are counted separately.

## Input and ownership tests [D]

The tool adapter and subscriber headers disagreed on whether the event pointer was read-only. The subscriber interface now matches its read-only callbacks. The [routing test](../../runtime/platform/tool-view/tests/key-route-host.c) runs the production route and subscriber walk with controlled callbacks and stock tails. It covers 64 combinations of loaded state, key direction, three consumers and main-view delivery, plus the empty subscriber list. Unconsumed events reached the expected stock tails once. An undelivered release sent the cleanup callback when appropriate.

From the downstream root, with the test prerequisites installed, run these focused cases in Bash.

```bash
r=runtime/platform
node_modules/.bin/vitest run --config vitest.host.config.ts \
  "$r/tool-view/tests/key-route.test.ts" "$r/input/tests/key-subscribers.test.ts" \
  "$r"/sample-pool/tests/{pool-lifecycle,pool-core,reservations}.test.ts \
  "$r"/live-samples/tests/{project-owner,selector-bank,selector-map,service,resident-routes}.test.ts
```

All 63 distinct host cases passed across the focused runs. The identical SysEx has [memory reuse evidence](203-sketchbook-retirement.md) and [matched playback checks](204-sketchbook-benchmark.md). The stock snapshot used a different T1 sound. Hardware startup, all project transitions and audible playback on the instrument remain unverified. Keep a project backup and wait for frozen audio to finish saving before changing projects.
