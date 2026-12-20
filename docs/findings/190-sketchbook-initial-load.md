# First load, Capicola and the DSP heartbeat

Digitakt II OS 1.17, Core 0.14.2, 18 December 2026. Host tests and DT2 emulator with SHARC. No hardware changes.

## [D] Three different observations

- **Physical unit.** The [earlier trial](../../runtime/platform/live-samples/README.md) on image `18b9f988bcc9ff11` recorded silence over Overbridge. The safe-mode settings read showed zero selected and loaded modules, with an unnamed DSP fault and no recorded site. The saved fault can outlive its original boot. The settings read does not establish which modules were running at the instant of failure. There is no confirmed image ID or numeric boot reason for the later first-load reboot report.
- **Live activation in the emulator.** With Sketchbook disabled, Capicola returned `-35` on both 0.5.0 and 0.5.1 while its renderer progressed from 45 to 47 verified pages of 118. With both modules selected, changing the order still produced a timeout and the heartbeat continued advancing. A normal restart with the same files loaded both modules in both trials. No watchdog reset occurred in those runs.
- **Injected receive fault in the emulator.** With Sketchbook alone, holding replies left the CPU-visible beat at 8,933 while the local engine advanced from 9,035 to 14,177. The guest rebooted into safe mode with reason 4 and an unnamed DSP stop. Audio still played early in the hold. This reproduced the fault record and reset sequence, without reproducing the reported silence. A separate short-boot test gave reason 1.

The [Overbridge correction](../../runtime/platform/live-samples/README.md#digitakt-ii-overbridge-transport-correction) already preserved the 2,748 stock audio bytes within a 3,008-byte reply. The operator later heard successful recordings on image `3327e01d12ffb8dc`. These observations leave the cause of the watchdog reset open.

The local evidence folder is `work/first-load/` alongside the Sketchbook checkout. See `First-load.md`, `measurements.json` and `transfers.json` for the original experiments. The fault-injection trace is in `work/sketch-tone/tests/loadHold/timing/recovery.json`.

## [D] Capicola live load

The [live job](../../runtime/core/src/rs/src/package/reload/job.rs) previously measured [DSP image and row progress](../../runtime/core/src/rs/src/package/loader/mod.rs) while waiting for any install. Capicola's renderer registers `Query` and `Payloads`. Its `Payloads::install` collects a bulk ticket and returns pending between pages. The image and row counter stays still during this work. Instrumenting the separate processor activation callback alone also left the timeout at page 47.

The [link](../../runtime/core/link/src/lib.rs) now counts a successful bulk ticket once when its owner collects it. The [payload walk](../../runtime/core/src/rs/src/package/loader/payload_walk.rs) credits the difference across a package's pending install calls to that record. The UI task runs these calls serially. Activity between calls, submissions, partial chunks, repeat polls, failures and ordinary word writes give no credit. Finishing or cancelling the attach discards its count. Ordinary DSP loads keep the original progress source.

The idle guards remain 6,000 blocks and 1,800 UI polls. The [manager](../../runtime/core/src/rs/src/package/lifecycle/rt.rs) still limits a whole attach to 6,000 passes. In the [host test](../../runtime/core/src/rs/src/package/reload/tests/payload.rs), 118 transfers of 528 bytes at 144 blocks each completed. Holding the next ticket after 47 completions produced `-35` after 6,048 idle blocks, the first sample beyond the limit. A separate [packed fixture](../../runtime/core/src/rs/src/package/loader/tests/assembly_tests/payloads.rs) checked unrelated completions and cleanup on cancellation and success. No watchdog, bootloader or recovery code changed.

### Matched emulator runs

Each run started on a fresh virtual card with no modules selected. The fixture selected and live-loaded only Capicola over virtual USB, leaving the Sketchbook file untouched. Only `digikit/system.dksp` differed. The Sketchbook 0.5.1 firmware image (`a3568639165c3c59`, SHA-256 `ab3e58e4dedaf6b20f2d2f8caa5daa3e29b0f193055c51ce5750b0e36c001726`), Capicola, renderer and device port were identical. The original package rebuilt byte for byte. The resident runtime object's only difference was source metadata.

| Run | System package SHA-256 prefix | Guest time | Live result | Loaded | DSP ready |
| --- | --- | ---: | ---: | ---: | ---: |
| Original (`control`) | `dfa1e0b175938804` | 4.600 s | -35 | 0 | 0 |
| Processor callback only (`fixed`) | `99ec76a0ea93ba99` | 4.600 s | -35 | 0 | 0 |
| Payload walk (`livepayload`) | `6aa54581c3025f95` | 11.668 s | 0 | 1 | 1 |

Both controls ended at page 47 on poll 24. The revised package reached page 117 and then the receiver signalled ready. The bridge in `machines/dt2-capicola/bridge/src/dsp/bridge.s` lines 136–143 accepts the final command only after all 118 pages and then clears the page counter to `0xffffffff`. The CPU-visible beat advanced from 4,952 to 22,454 during loading and to 23,204 half a second later. The guest remained on boot 1 with reason 0 and no fault in all three runs. This checks live activation only. Physical timing and audio output were outside this test.

Local evidence is under `work/sketch-dev/loader.nzxlps/` alongside this checkout. The fixture is `dk/runtime/platform/live-samples/tests/cap-pages.manual.device.test.ts`. It samples the reload status, receiver and heartbeats about every 188 ms of guest time. For a replay there, run `sh run.sh baseline <fresh-control-name>` and `sh run.sh payload <fresh-trial-name>`. The fixture records either load outcome. Use `python3 proof.py` for strict checks of the stored comparison, including the exact package bytes on each card.

Host checks used `cargo test --locked -p dkrt-link --lib` (31 passed), `cargo test --locked -p dkrt-lifecycle --lib` (140 passed) and `cargo test --locked --manifest-path runtime/core/src/rs/Cargo.toml --lib payload` (11 passed with the packed fixtures). The broader `package::` run had one snapshot failure. The original code reproduced it. Both builds generated byte-identical boot snapshots in disposable copies. The committed expectations still report Core 0.14.1 (`e01`) where this checkout logs 0.14.2 (`e02`). With the freshly generated expectations, 541 package tests passed and one helper was ignored. The checked-in snapshots were left intact.

## [O] Spontaneous reboot

For a spontaneous reset, collect the running image ID, activation operation, last changing CPU-visible heartbeat, reply generation, transfer completion status and next boot reason. A link that repeats old data and a DSP that stopped producing new data can leave the same fault record. A successful retry alone cannot identify the cause.
