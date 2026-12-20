# Sketchbook stabilization on Digitakt II OS 1.17

20 December 2026 · DigiKit Core 0.14.2 · Sketchbook 0.7.0 project profile · local branch `sketchbook/stabilization`

## What musicians should expect

If one saved recording is unavailable, the others should still play. Sketchbook keeps the original link so restoring the correct file and loading the project again can recover it. The panel identifies the first affected track on the current pattern. A missing take leaves the native sample assignment alone, so an older stock sample can sound on that track. The panel does not promise silence.

**Wait for a freeze to finish saving before changing projects.** The [project list guard](199-sketchbook-project-guard.md) adds protection for panel actions in the stabilization build. A forced project clear can still cancel the outgoing export.

## Source baseline [D]

The starting point is the local project-residency checkout at `76068542454981d7d8891263b3b33185a3d428db` plus its 133 tracked edits and 62 untracked files. Local branch `sketchbook/0.7` at `dd0d3268b` preserves all 195 changes. Compare it with `c38a95bd6` to review the 16-file stabilization change. The sibling directory `sketchbook-stabilization-baseline/` holds the initial tracked diff, untracked archive and SHA-256 list.

Continue on `sketchbook/stabilization`. The checkout uses `lalzart/digikit` as `origin` and `ElekLabs/digikit` as `upstream`. Both checkpoints were created locally. The standalone machine lab has a separate Git history.

The source defaults and project profile differ. Compile the 128-take profile with residency and expanded capacity on both processors and the project-enabled panel. The standalone RAM-only module cannot demonstrate recall. The candidate uses the existing module version and is for emulator testing only.

## How restore works [D]

1. The storage worker verifies the project owner and indexes all 128 pattern maps. The [directory](../../runtime/platform/live-samples/src/cf/resident-directory.inc) owns saved identities, alias counts and retirement. A shared file can appear on several tracks or patterns. Numeric file IDs alone are insufficient to establish identity.
2. The [reader](../../runtime/platform/live-samples/src/cf/frozen-reader.c) checks the native sample header, channel layout, length and content. The [stream](../../runtime/platform/live-samples/src/cf/restore-stream.c) keeps the assigned row stable even if a previous open failed. It rejects occupied or quarantined rows.
3. The [loader](../../runtime/platform/live-samples/src/cf/resident-preload.inc) skips only a reader's missing-file, length, hash or format error and rechecks ownership before continuing. A rejected or lost DSP abort, an allocation failure, a disputed map, a stale owner or a general read error still stops publication. A failed transfer with an allocated extent stays quarantined until project drain. It can reduce available RAM in that session.
4. [Playback](../../runtime/platform/live-samples/src/cf/resident-routes.inc) publishes confirmed rows only. An unavailable file gets no private binding, including when its physical row is reused later. The existing native default and sample locks remain in effect. The panel reads a per-pattern skipped-track mask through the existing partial-restore status. Storage errors and pending saves keep priority.

The reader reports an unsuccessful native path open as missing. That alone cannot distinguish a deleted file from a transient open failure. No automatic repair, deletion or replacement occurs. The error table adds 256 bytes for 128 entries. No on-disk format, public API or firmware hook changed.

## Firmware integration inventory [D]

The two manifests declare 26 hooks and 10 direct four-byte writes. This is a source inventory for these two adapters only. It excludes shared Core, Capicola and other adapters. Declared sites do not measure run time. Disabling a module leaves Core's firmware modifications installed.

| Area | Hooks | Writes | Purpose and review focus | Regression to use |
| --- | ---: | ---: | --- | --- |
| Panel input | 1 | 0 | Main key dispatch. Unconsumed input must reach stock exactly once. | Panel tests and stock navigation after exit |
| Sequencer | 1 | 0 | Clock observer saves CPU state. Keep storage and allocation off this interrupt. | STEP timing, transport stop and pattern changes |
| Recorder initialization | 2 | 0 | Constructors preserve native states 0–4. | First recording, cancellation, stock sampler |
| Resource access | 7 | 0 | Resolve, key, open, size, read, name and close use private IDs or delegate to stock. | Preview, ordinary samples, readback and drain |
| Sample import | 1 | 0 | Protect private reservations while the native loader runs. | Arena pressure and project handoff |
| SRC picker | 10 | 2 | Build, draw, tile, cursor, key, format, count, initial, resolve and normal hooks. Draw and rotation also use direct writes. | Selector bank, SRC locks and A–H navigation |
| Machine change | 0 | 1 | Recheck kit and assignment revision after the native setter. | Machine switch and unrelated tracks |
| Projects | 1 | 7 | Slot save hook, five management call sites, pattern copy and paste. Keep writes tied to the originating owner. | Save As, copy, interrupted export and revision conflicts |
| DSP | 3 | 0 | Main preview mix, transfer events and private source lookup. Keep stock audio intact and require acknowledged transfers. | Cold playback, missed replies, overlap, idle audio |

See the [live samples manifest](../../runtime/platform/live-samples/module.toml) and [tool view manifest](../../runtime/platform/tool-view/module.toml). This inventory does not establish the performance cost of individual hooks or full disabled-module equivalence.

## Repeat the checks

From the stabilization checkout with the locked workspace dependencies installed, run the following focused checks.

```sh
m=runtime/platform/live-samples
node_modules/.bin/vitest run --config vitest.host.config.ts \
  "$m/tests/resident-preload.test.ts" "$m/tests/resident-routes.test.ts" \
  "$m/tests/persistence.test.ts" "$m/tests/arena.test.ts" \
  "$m/tests/service.test.ts" "$m/tests/selector-bank.test.ts" \
  "$m/tests/frozen-reader.test.ts" modules/tool/machine-lab/sketchbook/tests/sketchbook.test.ts
node_modules/.bin/tsc -p tests/regression/tsconfig.json --noEmit
```

Use the bundled 128-take assignment fixture in `solo-start.manual.device.test.ts`. Keep the two-freeze gesture session's `native-active.json`, original channel captures, `quick/` captures and `after-gestures-card/` together. Use two independent copies. In the second copy change only the directory name of the first take to an unused name of equal length. Preserve the link sectors, second file, and original card. Check the copied card's file listing before starting the test.

Set `SKETCHBOOK_RECALL_PAIR=intact` or `missing`, pass the respective card via `SKETCHBOOK_RESTORE_CARD`, and use a fresh run directory for each boot. Both cases require bundled, restore trial, native project, automatic residency, handoff and composition enabled. The checked module size is 20,306 bytes for this exact build. The helper reads the original PCM as a host-side expectation. It never injects that audio into guest memory.

## Test record [D]

The baseline passed 224 host cases. The first 16 new checks all failed against the unmodified source. The final focused set passed 268 host cases across eight files, including 131 loader cases. The total combines the seven passing suites with the final loader run. The regression TypeScript project passed. Fifteen focused AddressSanitizer and UndefinedBehaviorSanitizer cases passed, including the full sweep.

The sweep opens 128 linked files per load. It simulates a different missing file on each of 128 loads and then a clean load. Each pass checks per-pattern masks, descriptor tokens and the absence of writes. Storage, DSP replies and allocation are modeled. A separate route test checks that reusing a missing file's physical row cannot redirect the old assignment. The transition fixture now clears both mapping arrays after drain, matching the real pin reset. A new test checks that a quarantined row still blocks restore.

Stock base SHA-256 is `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5`. The combined candidate has image ID `6c75c0ea23422fac` and SHA-256 `443cb05be33f2acb9a6ae0c78a4b560eb1ca6bbdba055cb2f05f5e727cc87224`. Preflight passed with only MAIN and DSP different from stock. Metadata, bootstrap, updater and boot data matched in stored and decoded form. No hardware trial.

Two fresh coupled ColdFire and SHARC emulator boots used the same 128-take profile with Sketchbook and Capicola loaded. With the panel closed, T2 and T9 restored to rows 21 and 22 on the intact card. On the second copy only the first take's filename changed. T2 had no private route and T9 still used row 22. Opening Sketchbook showed `T2 FILE MISSING`. Both runs reported zero missing audio blocks. T9's restored PCM matched the original on both channels and the two captured T9 WAV files compared byte for byte. An initial attempt lacked `native-active.json` and stopped before project load. The two passing runs included that metadata.

The sibling directory `sketchbook-stabilization-baseline/lab/runs/` holds `intact1` and `missing2`. Compare `timing/auto-t9.wav` between them. Each timing directory contains `auto-complete.json`, `auto-loaded.json`, `boot.json` and `status-final.json`. The missing-file run also contains the panel capture `missing-warning.oled`. Reapplying the local source-only delta against the starting 0.7.0 working files reproduces the changes in this pass.

## What to do next [O]

1. Continue the [project transition checks](199-sketchbook-project-guard.md) for non-panel changes and failed saves. A forced clear still needs to protect the next project's ownership.
2. Keep the physical first-load restart open. Preserve the first fault and boot reason before retrying, plus image identity, selected modules and both heartbeats. The emulator's watchdog correction does not identify the original physical cause.
3. Run 128 actual freeze gestures during continuous playback in the coupled emulator. The 129-load host sweep above exercises recovery, not live recording under load. Compare idle and active stock playback, sample locks and monitor output across the exact stock and custom builds.
4. Split the panel's drawing logic from input after capturing baseline screens, button sequences and LED transitions. Preserve the gesture timing and leave the hook count unchanged. Recheck full-capacity and failure cases after each small change.
