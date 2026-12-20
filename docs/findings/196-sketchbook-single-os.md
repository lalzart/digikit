# Sketchbook in a single Digitakt II OS file

19 December 2026 · OS 1.17 · DigiKit Core 0.14.2 · Sketchbook 0.6.0 with project storage and 128 takes · Capicola on STRETCH

The single SysEx is an experimental build. No firmware was sent to a device. The physical first-start reboot remains unexplained.

## First start and recovery

I booted the separate-file control `1e97c45dc29b596e` four times with the CPU and SHARC emulators running together. Nothing selected, Sketchbook alone, Capicola alone and both together gave the expected 0, 1, 1 and 2 loads. Each reached the UI with boot reason 0. Both heartbeats advanced for at least 5,350 more blocks. Each silent control had peak 0 and each stock test note peaked at 0.0267655.

The single-file build `2407c2cfa4c27a6a` gave the same audio result on a fresh card, with a saved empty selection and with invalid card copies of all five bundled files. A simulated failed-boot counter of 2 entered safe mode with both modules skipped. No watchdog deadline changed. The [previous recovery test](195-sketchbook-panel-and-startup.md) distinguishes resumed replies from a sustained stall. These cold starts do not identify the original interruption on hardware.

On a fresh card, both modules loaded without uploading files. The panel test used native Save As, recorded audio, checked the SAMPLING lamp and progress, assigned T9 and returned to the sequencer. In a separate run starting with both disabled, live Capicola activation advanced to page 117 of 0–117 and finished with result 0 and renderer ready. The DSP counter advanced from 4,963 to 22,465 during the job and to 23,215 afterwards. The next cold boot restored only the selected Capicola module. On the STRETCH page encoder C showed **Capicola=ON** and both the track and DSP flags read 256.

Before a physical trial, repeat a freeze, replacement, playback and cold project restore on this exact image. Capture the first boot reason, selected modules and both heartbeats before retrying any physical failure. Keep the original project backed up. An emulator pass cannot establish electrical timing or audible behavior on the instrument.

## Rebuild and check

1. Use the pinned Sketchbook branch at `760685424` with the checkpoint changes. Prepare the matched project build and Capicola inputs from [finding 195](195-sketchbook-panel-and-startup.md). Keep generated files in a private build directory.
2. Compile `runtime/core/src/rs/bundle-inputs.rs` with `rustc --edition 2021`. Pass the absolute directory containing `runtime.dksp`, `sketchbook.dkm`, `capicola.dkm`, `stretch-renderer.dks` and `dt2-1.17.dkport`. Redirect stdout to a private Rust source file and export its absolute path as `DKRT_BUNDLE_RS`.
3. In a disposable checkout enable `features = ["bundled"]` on the Core runtime object in `runtime/core/module.toml`. Build Core, apply the combined module plan and compose the matched Capicola DSP. Preflight the final file against its original OS. Keep the standalone system package fixed through this process.
4. Verify all five embedded files against the inputs. Run the assignment fixture with `SKETCHBOOK_BUNDLED=1` and the combined image. The emulator card starts without DigiKit files or a selection. Keep the saved selection when checking a subsequent boot.

The system image streams through stage 1. For the other four exact paths, the package loader prefers the built-in data over any card copy. Other modules, settings, recordings and upload writes still use the card. A normal boot defaults to both modules only with an empty selection on a confirmed blank card. An explicit disable survives restarting.

| Verification | Result |
| --- | --- |
| Stock OS 1.17 SHA-256 | `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5` |
| Single OS SHA-256 | `16d0075bc18aa06564532ea630c5093818c93cb08a2cbdef8a01d9fb425fdf72` |
| Stock sections | Identical metadata, bootstrap, updater and boot data in stored and decoded form. Only MAIN and DSP changed. |
| Space remaining | 302,432 bytes in the container and 253,952 bytes in decoded MAIN. |
