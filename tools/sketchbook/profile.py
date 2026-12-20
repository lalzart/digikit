"""Stage the 128-take project profile without editing the checkout."""

import os
import runpy
import shutil
import sys

from .checks import HERE, ROOT, STOCK, STOCK_FILE, require, sha256


def replace_once(path, old, new):
    source = path.read_text()
    require(source.count(old) == 1, f"Profile mismatch in {path.name}: {old}")
    path.write_text(source.replace(old, new))


def stage_sources(stage, stock, tools, patchkit):
    dk = stage / "dk"
    base = stage / "machines/dt2-capicola"
    ignore = shutil.ignore_patterns(
        "__pycache__", "node_modules", "target", ".git", ".venv"
    )
    for name in (
        "devices",
        "ports",
        "runtime",
        "modules",
        "sdk",
        "services",
        "config",
        "packages",
        "tools/patchkit",
        "tests/fixtures",
    ):
        shutil.copytree(ROOT / name, dk / name, ignore=ignore)
    shutil.copytree(HERE / "capicola", base, ignore=ignore)
    # These are build inputs. Nx discovers every live module.toml in the workspace.
    for name in ("module", "provider"):
        (base / name / "module.toml.in").rename(base / name / "module.toml")
    (dk / "firmware").mkdir()
    firmware = dk / "firmware" / STOCK_FILE
    shutil.copyfile(stock, firmware)
    require(sha256(firmware) == STOCK, "OS 1.17 input changed")
    (dk / "out").mkdir()
    (dk / "out/tools").symlink_to(tools, target_is_directory=True)
    (dk / "dist/patchkit").mkdir(parents=True)
    kit = dk / "dist/patchkit/patchkit"
    shutil.copy2(patchkit, kit)
    live = dk / "runtime/platform/live-samples"
    runpy.run_path(str(live / "tests/prepare-stretch.py"))["prepare"](dk, stage)

    panel = dk / "modules/tool/machine-lab/sketchbook/src/panel.h"
    replace_once(
        panel,
        "#define SKETCHBOOK_RESTORE_TRIAL 0",
        "#define SKETCHBOOK_RESTORE_TRIAL 1",
    )
    header = live / "src/cf/live.h"
    defines = ["SB_PROJECT_128_TAKES", "SB_PROJECT_CAPACITY", "SB_PROJECT_RESIDENCY"]
    for key in defines[1:]:
        replace_once(header, f"#define {key} 0", f"#define {key} 1")
    for path, count in (
        (header, 1),
        (dk / "runtime/platform/dsp-voice/src/dsp/dsp-voice.s", 2),
        (live / "src/dsp/hooks.s", 3),
        (live / "src/dsp/readback.s", 3),
    ):
        path.write_text(
            "".join(f"#define {key} 1\n" for key in defines[:count]) + path.read_text()
        )
    return dk, base, kit, firmware


def build_env(dk, kit, stage):
    env = dict(os.environ)
    for name in (
        "PATCHKIT_MODULES",
        "COMPILER_PATH",
        "RUSTFLAGS",
        "CARGO_ENCODED_RUSTFLAGS",
    ):
        env.pop(name, None)
    env.update(
        DIGI_RIG_ROOT=str(dk),
        DIGI_PATCHKIT_BIN=str(kit),
        DIGI_PATCHKIT=str(kit),
        TMPDIR=str(stage),
        CARGO_TARGET_DIR=str(stage / "target"),
        DKRT_BUNDLE_RS=str(stage / "bundle.rs"),
        PYTHONDONTWRITEBYTECODE="1",
    )
    paths = [str(dk / "out/tools/m68k-elf/bin"), env["PATH"]]
    if sys.platform == "darwin":
        # Target builds need COMPILER_PATH. Native Cargo build scripts need Apple's ld.
        host = stage / "host-bin"
        host.mkdir()
        cc = host / "cc"
        cc.write_text('#!/bin/sh\nunset COMPILER_PATH\nexec /usr/bin/cc "$@"\n')
        cc.chmod(0o755)
        paths.insert(0, str(host))
    env["PATH"] = os.pathsep.join(paths)
    return env
