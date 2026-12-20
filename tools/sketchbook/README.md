# Building Sketchbook 0.7.0

[Player guide and installation](../../README.md) · [Reference image and hook audit](../../docs/findings/206-sketchbook-hook-audit.md) · [Source credits](NOTICE.md)

The downstream DigiKit tree contains the panel, recorder service, Capicola sources, Core integration and build scripts. No separate Machine Lab checkout, emulator state, device connection or extracted firmware directory is needed.

## Start from a clean copy

Unpack the source archive into a short path without spaces for a first compiler build, or check out the `sketchbook/stabilization` branch from a copy of the downstream repository. The Git tag for this snapshot is `sketchbook-v0.7.0-dt2-1.17`. The upstream DigiKit repository has its own build and module selection.

The tested host is Apple silicon macOS. Install Git, Xcode Command Line Tools (including Clang and Make), Homebrew, rustup and either Python 3.12 or uv. On macOS the native build needs `brew install gmp mpfr libmpc isl zstd`. The underlying DigiKit compiler scripts also support Linux, but this combined build has only been checked on macOS. Allow time and disk space for a native GCC build. Network access is required for uncached dependencies.

From the repository root, use the default stock file location or supply an absolute path. The input must be the original Digitakt II 1.17 SysEx. The check verifies the entire file before any compiler installation.

```sh
./build-sketchbook.sh --check --firmware "$HOME/Downloads/Digitakt_II_OS1.17.syx"
./build-sketchbook.sh --firmware "$HOME/Downloads/Digitakt_II_OS1.17.syx"
```

The build writes a fresh directory under `out/sketchbook/`. Use `--output out/my-build` to name a new directory. Keep its plan and address map beside the image for diagnostics. Only the `.syx` goes into Transfer. To check the saved image, run `shasum -a 256 -c SHA256SUMS` from its output directory.

| Reference | Value |
| --- | --- |
| Stock SHA-256 | `26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5` |
| Combined SHA-256 | `692ce969a849d83162ff34dc0f52803444733e3d63f14183c0e63dfa7a2e6531` |
| Combined image ID | `bf525dd6facdfcce` |
| SysEx length | 2,278,560 bytes |

## What runs

1. [Tool setup](toolchains.py) uses rustup to select Rust 1.98.1, installing it if missing. [DigiKit’s compiler installer](../patchkit/pk_toolchains.py) builds missing m68k and codegen-gcc tools under `out/tools`, including a pinned Rust nightly. Cargo uses locked dependencies for Patchkit and the separate [renderer compiler](https://github.com/js216/selache/tree/2b26d3b75c53063575bc5c820fa0d38879335187). Its revision differs from the assembler built into Patchkit.
2. [Staging](profile.py) copies source into a temporary directory outside any Git checkout. It enables project recall and 128 takes on both processors and prepares the STRETCH memory layout. Leave the repository’s normal module defaults in place.
3. [Assembly](build.py) builds the panel, port, [renderer](renderer.py) and service. It runs the service tests, creates the system package, embeds all five files in Core and checks that the system package stays identical across link passes.
4. [Composition](compose.py) checks the control sites and sample pool limits. [Stream validation](stream.py) checks the DSP loader destinations, including zero-fill regions. [Final verification](finish.py) checks each embedded file, compares protected sections 2, 4, 5 and 8 against stock in stored and decoded form and checks the bootstrap version. Patchkit runs preflight and verify before the reference hash is compared.

To reuse installed tools, set `SKETCHBOOK_TOOLS` to the absolute directory containing `m68k-elf/` and `codegen-gcc/`. Set `SKETCHBOOK_SELACHE` to a clean checkout of the pinned renderer compiler. Set `SKETCHBOOK_PYTHON` to a Python 3.12 executable to override interpreter selection. Keep generated files in ignored directories. If the staging guard reports a Git parent, choose a system temporary directory outside your checkout with `TMPDIR`.

## Changing the source

Start with the [panel](../../modules/tool/machine-lab/sketchbook/) and [recorder service](../../runtime/platform/live-samples/). Use `--development` for deliberate changes to the image. This option permits the final hash to differ. It retains the stock input, renderer, memory, packaging and preflight checks. A differing image is named `UNVERIFIED-development.syx` and needs a fresh review before hardware use.

Run the focused checks from the repository root. The final command needs the [DigiKit workspace dependencies](../../docs/DEVELOPMENT.md#setup) and a successful build. Set `PACKAGE` to the printed image’s directory.

```sh
uv run python -m pytest -q tests/patchkit/test_sketchbook_build.py
uv run python runtime/platform/live-samples/tests/machine-route-host.py
node runtime/platform/live-samples/tests/audit-plan.mjs "$PACKAGE/Sketchbook-DT2-1.17.plan.json"
```

The audit compares source manifests and planned writes. Image verification, emulator tests and physical playback are separate checks. For general DigiKit development, see [DIGIKIT.md](../../DIGIKIT.md).
