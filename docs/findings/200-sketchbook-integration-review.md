# Sketchbook integration review

20 December 2026 · Digitakt II OS 1.17 · downstream DigiKit · Core 0.14.2

## What the two builds change [D]

The [plan check](../../runtime/platform/live-samples/tests/audit-plan.mjs) compares each operation in the live samples and tool view manifests with its claim, port and entry in the supplied build plan. Both the archived [0.6.0 bundle](196-sketchbook-single-os.md) and the [0.7.0 project guard](199-sketchbook-project-guard.md) have the same 36 sites, owners, target names and write lengths. The implementation behind those sites can change independently. See [the functional inventory](198-sketchbook-stabilization.md#firmware-integration-inventory-d) for the role of each group.

| Adapter | Hooks with a return path in the plan | Retargeted calls | Pointer writes |
| --- | ---: | ---: | ---: |
| Live samples | 24 | 1 | 10 |
| Tool view | 1 | 0 | 0 |

The DSP master converter call goes to the direct cue mixer. Counting only the plan's hook array would omit it. The 0.7.0 plan contains 41 hook records overall, including 16 owned by shared services. The project list guard uses shared input and UI services. A full audit must include these dependencies and the behavior of each handler when Sketchbook is inactive.

The check compares all ten direct writes with the expected original word digests and destination symbols. The selector rotation word is 92 bytes into a 96-byte table. Its 16-byte anchor only identifies the start of that table. The selector count and initial position hooks cover prefixes of their anchors. For these two the check compares position, span and destination. It cannot compare a prefix digest with a whole-anchor digest. For the retarget it checks site, original digest, width and target symbol availability. It does not decode the replacement instruction. Keep the separate stock-image and build preflight.

On temporary copies of the plan the command rejected a changed base, omitted cue retarget, wrong selector digest, wrong tool hook destination, duplicate machine write and wrong project pointer. No firmware bytes were changed.

## What owns the audio [D]

| Stage | Owner and release condition | Remaining test |
| --- | --- | --- |
| Recording | [MAIN capture](../../runtime/platform/live-samples/src/cf/main-capture.c) reserves a generation, checks epoch and token after allocation, and uses DSP acknowledgements for progress. | Compare the first record request before and after native project readiness on the device. |
| Listening | A track consumes the live descriptor through its route. RIGHT on a private BUF uses a separate DSP cue with its own ID and acknowledgement. The [service](../../runtime/platform/live-samples/src/cf/service.c) sends other previews to file readback. | Cancel a cue during replacement and check both the old reader and next trigger. |
| Reuse | The [arena](../../runtime/platform/live-samples/src/cf/arena.c) checks pins, current references, export and preview leases before retirement. Active readers can outlive a link. An uncertain DSP release can leave RAM unavailable until drain. | Track total free bytes, largest free extent and quarantined bytes across long sessions with native imports. |
| Saved takes | The [directory](../../runtime/platform/live-samples/src/cf/resident-directory.inc) tracks shared files. The [writer](../../runtime/platform/live-samples/src/cf/resident-writer.inc) checks the current kit and session. Audio export and durable track placement have different completion points. | Force a clear outside the native list during each point, then test late replies against a new owner. |

The focused host run passed 132 cases in the arena, service, resident routes, persistence and Sketchbook panel suites. See findings [198](198-sketchbook-stabilization.md) and [199](199-sketchbook-project-guard.md) for previous restore and interruption trials. Host checks leave real-time cost, device headroom and actual playback through 128 successive freezes open.

## Cleanup order [O]

1. **Keep the first failed request observable.** Extend DigiKit diagnostics with a fixed-size snapshot of the first recording, first assignment, first cue and first voice. Capture the project epoch and readiness, admission result, input peak, published token and frames, gain row, route and cue acknowledgement. Preserve it across BUF switches. Use existing counters where possible. Read it on demand outside the audio callback. No audio, file writes, allocation or logging from the interrupt. A later Thru view could show exactly where a silent take stopped.
2. **Isolate the remaining firmware layout assumptions.** The [panel](../../modules/tool/machine-lab/sketchbook/src/panel.c) uses SDK handles. The [native bindings](../../runtime/platform/live-samples/src/cf/port.h) already isolate many calls. Sample pool addressing in stock.c and sound, pattern and mirror offsets in resident-routes.inc still belong in version-specific accessors. Start with read-only access. Compare the same addresses and values on the exact OS before moving setters.
3. **Split by responsibility.** Separate screen drawing from input in the 1,619-line panel after recording OLED, LED and gesture baselines. Separate the native recorder and sample publishing paths in the 1,015-line stock.c. The 1,096-line persistence.c also includes several workers that share private state. Give each worker explicit inputs and completion rules before moving it. Keep each move independent of a behavior change.
4. **Measure the hooks.** Compare stock, custom Core with the tool disabled, idle Sketchbook and active Sketchbook with Capicola. Compare the same key sequence, stock sample, recording and transport timings, PCM, missing blocks and high-water memory. Check that unconsumed input reaches stock exactly once. Turning the tool off leaves the Core hooks installed.
