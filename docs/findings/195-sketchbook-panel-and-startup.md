# Sketchbook panel feedback and startup

Digitakt II OS 1.17, DigiKit Core 0.14.2 and Sketchbook 0.6.0, 18 December 2026. Local work over `760685424` on `sketchbook/project-residency`. These results cover host tests, coupled emulation and a packaging estimate. Hardware behavior remains open.

## Panel

The [panel](../../modules/tool/machine-lab/sketchbook/src/panel.c) uses SAMPLING while the Sketchbook view is active. Armed capture pulses red. A valid clock can show the remaining steps. Recording holds red, highlights REC and fills a line using the frame count acknowledged by the DSP. A stale reply cannot advance it. The [tool view](../../runtime/platform/tool-view/src/leds.c) uses the native timed pulse layer, yields to stock panel activity and releases the lights on exit. RECORD and SONG keep their regular light behavior.

YES shows the active kit in the same two rows as the keys. Green and inverted tracks already follow the chosen source. Other supported tracks request dim white. SLICE and MIDI get dashes. The panel suppresses the chooser while the project is restoring. Assignment has no success message. Save progress, failed saves, RAM-only status and destructive release prompts remain visible.

The host run covered 78 cases across the module, light adapter, recorder service and resident routes. The adapter also passed the four sanitizer scenarios. To repeat the device check, run the assignment case of [solo-start](../../runtime/platform/live-samples/tests/solo-start.manual.device.test.ts) with the project-enabled Core, a fresh emulated card, native Save As and `SKETCHBOOK_PANEL_LIGHTS=1`. [The check](../../runtime/platform/live-samples/tests/panel-lights.ts) captures the OLED and the panel bytes together. Use a real instrument to judge color, brightness and timing.

## DSP watchdog

The [watchdog](../../runtime/core/src/rs/src/watch.rs) previously waited for the next normal poll to accept recovery. Its pending reset could expire first. It now checks valid replies during the existing 40-pass window, including the final pass. Recovery requires three forward advances beyond the two stale ring records and an overall gain of more than 16 beats. A single jump, alternating stale replies and corrupt diagnostics cannot cancel recovery. The reset deadline, safe-mode rules and OS upgrade guard stay in place.

Eight focused Rust tests and 20 simulated scenarios passed. Two coupled runs held the CPU receive path while the DSP continued running. Both used the same system package `6aa54581c3025f95…` with zero selected modules. At detection both read CPU beat 8,537 and DSP beat 13,945.

| Core SHA-256 prefix | After resuming delivery | Boot result |
| --- | --- | --- |
| `14a6b3f3b323d224` | CPU beat 14,022, still marked stopped | Reboot to safe mode, boot 2, reason 4 |
| `77a42abfb1f9bc0b` | CPU beat 14,084, stop cleared | Boot 1, counter 0, reason 0 |

On a second sustained hold the revised CPU reading stayed at 15,840 while the DSP reached 21,450. The guest rebooted into safe mode with reason 4 and the expected DSP fault. These runs deliberately interrupted delivery. They establish a false reboot path independently of module selection. They do not identify what interrupted the physical first load or implicate Capicola. See [the earlier startup investigation](190-sketchbook-initial-load.md).

## One-file build

The new combined Core with Capicola support is `7310ab13003c0c8ec4f5a057f97d074e681d2e183a05fc3064400d76c1078b11`. It passed preflight against stock `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5`, with identical metadata, bootstrap, updater and boot data. **This build still uses five companion files.**

The size test repacked MAIN byte for byte as a control, scanned 74 expansion segments including BSS, then modeled an additional read-only segment in memory. The five files total 396,512 bytes, or 398,336 bytes with a manifest and 512-byte alignment. The model accounts for compression, section rounding and the trailer. It excludes future loader code, changed link addresses and runtime heap use.

| Limit | Modeled usage in bytes | Remaining bytes |
| --- | ---: | ---: |
| Stored container | 1,793,744 | 302,896 |
| Decoded MAIN | 3,939,884 | 253,396 |
| Available expansion after existing segments | 398,336 | 361,232 |

1. Build the archive from an exact matched set. Verify names, bounds, hashes, image identity and service compatibility. Reject an invalid archive before activating modules.
2. Stream the 288,052-byte system package through the existing `PackageSource` in `boot_env.rs` and `stage1/source.rs`. The ordinary staging space is 131,072 bytes.
3. In `resident/store.rs` expose Sketchbook, Capicola, the STRETCH service and the port to listing, lookup, staging and sector reads. Both discovery and scanning must see the same files. Give the bundled set precedence for its exact names. Keep unrelated card modules and the existing card write paths.
4. In `boot.rs` and `selection.rs` apply defaults only to an empty selection on a confirmed blank card at the normal boot level, before boot counting. Preserve deliberate disables, unknown or unreadable cards, the boot counter, recovery keys and no-module safe mode.
5. Test cold starts on blank, existing and damaged cards, matching and obsolete duplicates, explicit disables, interrupted activation and restart. Verify Capicola’s 118-page activation, actual STRETCH SRC control and live recording through a freeze and reload. Compare first and second boots with the separate-file build before a device trial.
