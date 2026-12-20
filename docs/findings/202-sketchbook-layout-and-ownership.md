# Sketchbook layout and memory ownership checks

20 December 2026 · Digitakt II OS 1.17 · Sketchbook 0.7.0 · downstream branch

## Code boundaries [D]

The [native layout](../../runtime/platform/live-samples/src/cf/native-layout.h) now owns the sound stride, machine and sample fields, velocity, raw mirror, sequencer frame, active project tables and sample pool constants used by the ColdFire adapter. Firmware function bindings remain in port.h. Callers are responsible for checking track bounds and the current owner. Each field expression evaluates its arguments once. Keep the volatile reads on their original sides of yielding calls. Native selector and project listing details and DSP-side layout still require review before a port.

The [screen renderer](../../modules/tool/machine-lab/sketchbook/src/panel-draw.inc), [resource handlers](../../runtime/platform/live-samples/src/cf/sample-resources.inc) and [track assignment](../../runtime/platform/live-samples/src/cf/track-assignment.inc) now have distinct source files. These are includes in the original translation units. This keeps private state local, retains function order and avoids an extra wrapper around hooks that inspect the caller. The renderer still reads panel state. An independent view model and the remaining persistence worker split are future work.

## Build comparison [D]

Compared source revisions `7b007a616` and `14be964a6` with matching profile settings in separate build directories. Build `core/live-samples` and `machine-lab/sketchbook` with the same patchkit and compiler on each side. Preserve the three output JSON objects from each build. Remove only the top-level `source_sha256` field from each and compare the entire remaining value, including section bytes, symbols and relocations. Keep the combined project settings together on both processors and the panel as described in [finding 198](198-sketchbook-stabilization.md).

| Profile | Live samples sections | DSP readback sections | Panel sections | Comparison |
| --- | ---: | ---: | ---: | --- |
| RAM only | 357 | 21 | 76 | Identical |
| Project with 128 takes | 467 | 21 | 83 | Identical |

The first inline accessor draft changed code generation in four functions. Keeping the original field expressions in the layout header eliminated the differences. This comparison covers the objects. No new OS package was created.

## Host checks [D]

The [resource tests](../../runtime/platform/live-samples/tests/sample-resources-host.c) call all seven service handlers with stubs for stock and preview. They check arguments, return values and dispatch counts for ordinary IDs and private-range boundaries, including while a private row is occupied. They also exercise a stale key, short read, end of data, a released row and a separate preview identity. Both profiles passed under AddressSanitizer and UndefinedBehaviorSanitizer. The stubs do not execute the native trampolines.

Run these focused checks from the repository root in a Bash shell with locked dependencies and native test prerequisites installed. The two focused host runs together covered 282 distinct cases.

```bash
t=runtime/platform/live-samples/tests
node_modules/.bin/vitest run --config vitest.host.config.ts \
  "$t"/{arena,resident-routes,resident-preload,service,persistence,selector-bank,selector-map,project-owner,resident-capacity,sample-resources}.test.ts \
  modules/tool/machine-lab/sketchbook/tests/sketchbook.test.ts
node_modules/.bin/tsc -p tests/regression/tsconfig.json --noEmit
```

## Resource diagnostics [D]

Use the [project list experiment](199-sketchbook-project-guard.md) with `SKETCHBOOK_RECALL_PAIR=guard` or `guard-retry`. Each paused checkpoint writes `timing/guard-memory-<stage>.json`. The [report reader](../../runtime/platform/live-samples/tests/arena-report.ts) scans nonempty allocations, including protected blocks, and cross-checks their count and total bytes against the allocator. It reports export and preview leases, old-epoch and quarantined bytes, retirement progress and high water. Old-epoch and quarantined categories may overlap. Lease counts describe file readers and exporters, not every active playback voice.

The last allocation scan reports the request size, free bytes and largest gap. Releases and native sample changes can make those numbers stale. A missing scan is recorded as null. The diagnostic reads occur in the paused emulator. No device logging, runtime allocation or SDK change was added.

Using the existing preflighted OS 1.17 image `bf525dd6facdfcce` and the two-take card from [finding 199](199-sketchbook-project-guard.md), the coupled emulator passed the failed-link retry scenario. The trial used the original image because the executable objects matched. The following byte counts describe private sample extents, excluding stock samples, code, stack and other system memory.

| Checkpoint | Blocks | Held | Export leases | Pending retirement serial |
| --- | ---: | ---: | ---: | ---: |
| Restored | 2 | 64 KiB | 0 | 0 |
| Exporting | 3 | 288 KiB | 1 | 0 |
| Failed link | 3 | 288 KiB | 0 | 0 |
| Saved after retry | 3 | 288 KiB | 0 | 3 |

The replacement held 224 KiB. Its epoch, token, generation, start and extent survived the failed link and retry. It stayed in memory after the export lease cleared. No older-epoch or quarantined extents, retirement send failures or file preview leases appeared at these checkpoints. At the saved checkpoint a retirement was still pending. This run ends at native confirmation and does not establish when that block becomes reusable.

The local runs `guard-retry` and `cleanup-retry-1` in `sketchbook-stabilization-baseline/lab/runs/` produced byte-identical left and right captures (56,471 frames per channel), three matching OLED captures, matching LOAD and CREATE records, identical saved-link and frozen-file reports and zero missing blocks or underruns. Both reached 16,364 DSP frames and 2,555,716,269 emulated ColdFire instructions. These are checks of repeatability on the same image.

## Remaining work [O]

The [audit](200-sketchbook-integration-review.md) still needs behavioral coverage outside the resource handlers. Priorities are unconsumed input, stock playback with modules disabled, continuous playback during repeated freezes and checks for old readers during forced project changes. A performance comparison needs matched inputs and a separate paired timing run. No device CPU, memory headroom or reliability claim follows from these checks.

## Follow-up on the persistence worker and panel [D]

The second split moves placement receipts, I/O submission and completion, and save/retry work into the three private `persistence-*.inc` files. The session and its single active job still belong to `persistence.c`. The panel owns the RAM list, selection, and held keys. See `panel-ram.inc`, `panel-placement.inc` and `panel-input.inc` for the actions that operate on them. Keep these files in their existing translation units. This split adds no callbacks or separate copies of state.

Using the same comparison against `746f38e1e`, all six objects matched after excluding only the source digest. Section counts were unchanged in both rows of the comparison table. The persistence, resident-preload, resident-capacity, resident-routes and Sketchbook suites passed 231 host cases.
