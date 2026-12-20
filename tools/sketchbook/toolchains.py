"""Build host tools with locked Cargo dependencies, leaving checkouts untouched."""

import os
import shutil
import subprocess
import sys
from pathlib import Path

from .checks import ROOT, require

SELACHE = "2b26d3b75c53063575bc5c820fa0d38879335187"
RUST = "1.98.1"


def prepare():
    for executable in ("git", "cargo", "rustc", "rustup", "clang"):
        require(shutil.which(executable), f"Install {executable} first (see README.md)")
    toolchains = subprocess.check_output(["rustup", "toolchain", "list"], text=True)
    if not any(line.startswith(RUST + "-") for line in toolchains.splitlines()):
        subprocess.run(
            ["rustup", "toolchain", "install", RUST, "--profile", "minimal"], check=True
        )
    os.environ["RUSTUP_TOOLCHAIN"] = RUST
    tools = Path(os.environ.get("SKETCHBOOK_TOOLS", ROOT / "out/tools")).resolve()
    backend = "librustc_codegen_gcc." + ("dylib" if sys.platform == "darwin" else "so")
    for target, file in (
        ("m68k", "m68k-elf/bin/m68k-elf-gcc"),
        ("codegen-gcc", "codegen-gcc/jitlib/libgccjit.so"),
        ("codegen-gcc", f"codegen-gcc/rustc_codegen_gcc/target/debug/{backend}"),
    ):
        if not (tools / file).is_file():
            require(
                "SKETCHBOOK_TOOLS" not in os.environ,
                f"Incomplete SKETCHBOOK_TOOLS: {file}",
            )
            subprocess.run(
                [sys.executable, "-B", "-m", "tools.patchkit.pk_toolchains", target],
                cwd=ROOT,
                check=True,
            )

    cache = ROOT / "out/sketchbook-cache"
    cache.mkdir(parents=True, exist_ok=True)
    source = Path(os.environ.get("SKETCHBOOK_SELACHE", cache / "selache")).resolve()
    if not source.exists():
        require(
            "SKETCHBOOK_SELACHE" not in os.environ, "SKETCHBOOK_SELACHE does not exist"
        )
        subprocess.run(
            [
                "git",
                "clone",
                "--no-checkout",
                "https://github.com/js216/selache.git",
                source,
            ],
            check=True,
        )
        subprocess.run(["git", "checkout", "--detach", SELACHE], cwd=source, check=True)

    def git(*args):
        return subprocess.check_output(["git", *args], cwd=source, text=True).strip()

    require(
        git("rev-parse", "HEAD") == SELACHE and not git("status", "--porcelain"),
        f"Expected a clean Selache checkout at {SELACHE} in {source}",
    )
    cargo = ["cargo", "build", "--release", "--locked", "--target-dir"]
    subprocess.run(
        [
            *cargo,
            source / "target",
            "-p",
            "selcc",
            "-p",
            "selas",
            "-p",
            "seld",
            "-p",
            "seldump",
        ],
        cwd=source,
        check=True,
    )
    subprocess.run([*cargo, cache / "patchkit", "-p", "patchkit"], cwd=ROOT, check=True)
    return tools, cache / "patchkit/release/patchkit", source
