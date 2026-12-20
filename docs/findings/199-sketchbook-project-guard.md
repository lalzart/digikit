# Keeping a freeze safe in the project list

20 December 2026 · Digitakt II OS 1.17 · Core 0.14.2 · project-enabled Sketchbook 0.7.0

## When the project may change [D]

A freeze needs a saved audio file and a saved track link. There is a tick between the two when the exporter is idle. A second gap exists after the link worker writes the sector and before its callback confirms the edit. Watching only the file writer would miss both gaps.

The [persistence worker](../../runtime/platform/live-samples/src/cf/persistence.c) already tracks pending placements per track. The guard uses those bits for the current open project. The final matching link receipt clears a bit. A deliberate replacement edit can also supersede it. A closed or expired session cannot block a new project.

The OS 1.17 emulator trace showed the view names `ProjectMenuView` and then `ProjectManager` on the way to LOAD PROJECT. The [service](../../runtime/platform/live-samples/src/cf/service.c) subscribes to the existing Core input walker while the recorder is loaded. It uses one of four subscriber slots and declines to open if none is available. The RAM-only build does not subscribe. It uses the existing Core UI dialog service. The firmware hook count, direct writes, audio interrupt path, SDK interface and storage format are unchanged.

The [key policy](../../runtime/platform/live-samples/src/cf/project-guard.h) checks the top view's exact name. It applies across the ProjectManager list, including any other actions sharing that view. During a pending placement it consumes YES, LEVEL push and RIGHT, including subsequent repeat, hold and release events. Other keys continue through the normal input path. A native modal notice takes focus. Either YES or NO dismisses it and returns to the list. A fresh selection is required after the last pending placement is linked. No intent is queued for later. Even if the dialog slot is occupied or allocation fails, the guard consumes the selection.

A failed save warns on an ordinary press. In that state only, FUNC + YES on the list passes through to the native handler. This does not retry the save or delete a file. Back out and retry in Sketchbook to preserve the take.

## Reproduction [D]

From the DigiKit checkout run the focused host tests.

```sh
m=runtime/platform/live-samples
node_modules/.bin/vitest run --config vitest.host.config.ts \
  "$m/tests/resident-preload.test.ts" "$m/tests/persistence.test.ts" \
  "$m/tests/service.test.ts" runtime/platform/input/tests/key-subscribers.test.ts \
  modules/tool/machine-lab/sketchbook/tests/sketchbook.test.ts
node_modules/.bin/tsc -p tests/regression/tsconfig.json --noEmit
```

All six new cases failed with the input guard disabled. The focused host run passed 235 cases. Regression TypeScript checks passed. The final 24 interruption cases include 48, 64 and 128-take profiles. Thirteen 128-take cases passed under AddressSanitizer and UndefinedBehaviorSanitizer. The failed-link test retries from the verified file and checks that there was only one audio export.

Use the [two-take card](198-sketchbook-stabilization.md#repeat-the-checks) with `SKETCHBOOK_RECALL_PAIR=guard` and the bundled 128-take profile. Select `guard-retry` instead to block the link write with the emulator store test switch, clear it, back out of the list and retry using FUNC + RIGHT. The [panel trial](../../runtime/platform/live-samples/tests/resident-interrupt.ts) checks the native list while a stereo replacement for T2 is exporting. The older `SKETCHBOOK_RESIDENT_INTERRUPT` scenarios deliberately require the unguarded image to reproduce cancellation. The host interruption tests still force a clear directly.

## Native project list trials [D]

The first attempt used a 120 BPM expectation on a 102 BPM project. The eight-step take contained 56,471 frames. The gesture helper now takes the expected length for each fixture.

On image `45f927e1b69e2875`, the panel test tried LOAD and CREATE NEW during a 16-step export. The project stayed at epoch 3. The committed audio matched all 112,942 frames in both channels. T2 moved to file 3 and every other link row stayed unchanged. A fresh YES opened a native confirmation. No audio blocks were missing. The OLED captures showed only the project list because the stock toast appears on the main screen. This led to the switch to a native dialog.

The revised combined image ID is `bf525dd6facdfcce`. Its SHA-256 is `692ce969a849d83162ff34dc0f52803444733e3d63f14183c0e63dfa7a2e6531`. Preflight against stock `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5` confirmed identical stored and decoded bootstrap, updater, boot data and version metadata.

On the revised image the LOAD attempt occurred at 12,800 bytes and CREATE NEW at 33,280 bytes of the same export. The emulated OLED showed **SAVING TAKE** and **TRY AGAIN WHEN SAVED** both times. NO dismissed the first notice and YES dismissed the second. Both returned to the original list in epoch 3. The test compared every stereo frame of the 56,471-frame file with the frozen planes, checked file 3 on T2 and compared all 15 other link rows byte for byte. A fresh YES opened the native confirmation after saving. The emulator reported zero missing blocks and zero underruns. This check stops at confirmation and does not load a different project.

A second boot of the same image injected a store write failure after the audio export started. The link returned error −57 and the project list showed **TAKE NOT SAVED**. The test dismissed the notice, disabled the fault, backed out to Sketchbook and pressed FUNC + RIGHT. The confirmed link still belonged to epoch 3, T2, file 3. All 56,471 stereo frames matched. All other track rows were unchanged. No audio blocks were missing and no underruns were reported. Local captures are in `sketchbook-stabilization-baseline/lab/runs/` under `guard3` and `guard-retry`. Compare each run's `timing/guard-saved.json`, `timing/frozen-file.json`, OLED captures and `timing/status-final.json`.

## Limits [O]

A forced pool clear, a non-panel request, a dialog already open when a new placement starts, module unload or power loss can bypass the list. The existing cancellation and ownership checks must remain in place for these paths. No physical trial. A failed save's override still needs a separate native UI check. Keep the previous project until the panel reports SAVED.
