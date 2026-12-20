"""Build one self-contained Sketchbook image for Digitakt II OS 1.17."""

import argparse
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from .capicola.bridge.prepare import prepare_bridge
from .checks import ROOT, STOCK, STOCK_FILE, read_json, require, sha256
from .finish import finish
from .profile import build_env, stage_sources
from .renderer import compile_author

CORE = """core/dsp-link core/dsp-voice core/expansion core/fx core/lfo-table core/platform
core/rows core/runtime core/dyndsp core/dynfx core/health core/input core/plusdrive-write
core/sample-pool core/tool-view core/ui core/live-samples machine-lab/capicola-stretch"""
REFERENCE = "692ce969a849d83162ff34dc0f52803444733e3d63f14183c0e63dfa7a2e6531"


def assemble(stage, stock, tools, patchkit, selache):
    dk, base, kit, firmware = stage_sources(stage, stock, tools, patchkit)
    env = build_env(dk, kit, stage)
    bundle = stage / "bundle"
    bundle.mkdir()

    def run(*args, **kwargs):
        subprocess.run(args, cwd=dk, env=env, check=True, **kwargs)

    def pk(*args):
        run(kit, *args)

    print("Building the project recorder and Sketchbook panel", flush=True)
    pk(
        "build",
        "core/live-samples",
        "core/dsp-voice",
        "core/input",
        "core/tool-view",
        "machine-lab/sketchbook",
    )
    pk(
        "pack",
        "machine-lab/sketchbook",
        "--device",
        "dt2",
        "-o",
        bundle / "sketchbook.dkm",
    )
    pk("port", "build", "--device", "dt2", "--version", "1.17", "--out", bundle)

    print("Compiling the STRETCH renderer and service", flush=True)
    renderer = stage / "renderer.bin"
    body = compile_author(stage / "author", selache)
    renderer.write_bytes(body)
    module = base / "module"
    (module / "build").mkdir(exist_ok=True)
    (module / "build/renderer.hex").write_text(body.hex() + "\n")
    pk(
        "pack",
        "machine-lab/capicola",
        "--manifest",
        module / "module.toml",
        "--device",
        "dt2",
        "-o",
        bundle / "capicola.dkm",
    )
    provider = base / "provider"
    manifest = provider / "Cargo.toml"
    manifest.write_text(
        (provider / "Cargo.toml.in")
        .read_text()
        .replace("@SVC_RT@", json.dumps(str(dk / "runtime/core/svc-rt")))
    )
    env["CAPI_RENDERER_FIXTURE"] = str(renderer)
    run("cargo", "test", "--lib", "--manifest-path", manifest)
    pk("build", provider)
    pk(
        "pack",
        "machine-lab/stretch-renderer",
        "--manifest",
        provider / "module.toml",
        "--device",
        "dt2",
        "-o",
        bundle / "stretch-renderer.dks",
    )
    for path in sorted(bundle.iterdir()):
        pk("dkm-info", path)

    print("Building the matched system package and embedded Core", flush=True)
    features = stage / "features"
    (features / "control").mkdir(parents=True)
    shutil.copyfile(base / "digikit-core.toml.in", features / "control/module.toml")
    selected = CORE.split()
    reg = stage / "registry.syx"
    plan = reg.with_suffix(".plan.json")
    addrmap = reg.with_suffix(".addrmap.json")
    system = bundle / "runtime.dksp"

    def apply():
        pk(
            "apply",
            "--firmware",
            firmware,
            "--modules",
            ",".join(selected),
            "--modules-dir",
            features,
            "--plan",
            plan,
            "--addrmap",
            addrmap,
            "-o",
            reg,
        )
        package = reg.with_suffix(".dksp")
        if system.exists():
            require(sha256(package) == sha256(system), "Core system package changed")
        else:
            shutil.copyfile(package, system)

    pk("build", "core/runtime")
    apply()
    core = dk / "runtime/core"
    helper = stage / "mk-inputs"
    run("rustc", "--edition=2021", core / "src/rs/bundle-inputs.rs", "-o", helper)
    with Path(env["DKRT_BUNDLE_RS"]).open("wb") as generated:
        run(helper, bundle, stdout=generated)
    spec = core / "module.toml"
    spec.write_text(
        spec.read_text().replace(
            "default_features = false",
            'default_features = false\nfeatures = ["bundled"]',
            1,
        )
    )
    (core / "build/runtime.dko.json").unlink()
    pk("build", "core/runtime")
    apply()

    host = features / "host"
    shutil.copytree(base / "core-host", host)
    shutil.copytree(
        base / "bridge", host / "bridge", ignore=shutil.ignore_patterns("module.toml")
    )
    reference = read_json(plan)
    prepare_bridge(host / "bridge", renderer, reference)
    (host / "module.toml").write_text(
        (host / "module.toml.in").read_text()
        + "\n"
        + (host / "bridge/module-fragment.toml").read_text()
    )
    pk("build", host)
    selected.append("machine-lab/stretch-host")
    apply()
    updated = read_json(plan)
    for symbol in ("_dl_area", "_dl_cdone", "_dl_stw", "_dl_range", "_dl_copied"):
        key = "core/dsp-link@0.1.0:" + symbol
        require(
            reference["symbols"][key] == updated["symbols"][key], "Bridge moved: " + key
        )
    print(
        "Repacking and verifying the combined OS. Compression may take a few minutes.",
        flush=True,
    )
    image, identity = finish(stage, firmware, reg, plan, addrmap, bundle)
    pk("preflight", image)
    pk("verify", image, "--base", firmware, "--modules-dir", features)
    return image, identity


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--firmware",
        type=Path,
        default=ROOT / "firmware" / STOCK_FILE,
        help="your original Digitakt II OS 1.17 .syx",
    )
    parser.add_argument(
        "--check", action="store_true", help="check the stock file and exit"
    )
    parser.add_argument(
        "--output",
        type=Path,
        help="new directory (default: fresh directory under out/sketchbook)",
    )
    parser.add_argument(
        "--development",
        action="store_true",
        help="allow a different final hash for local code changes (unverified output)",
    )
    args = parser.parse_args()
    stock = args.firmware.resolve()
    require(
        stock.is_file(),
        f"Place your original OS 1.17 file at {stock} or pass --firmware",
    )
    require(
        sha256(stock) == STOCK,
        f"Expected original Digitakt II OS 1.17, SHA-256 {STOCK}",
    )
    print("Verified original Digitakt II OS 1.17", flush=True)
    if args.check:
        return
    if args.output:
        require(not args.output.exists(), "Output directory already exists")
    from .toolchains import prepare

    tools = prepare()
    with tempfile.TemporaryDirectory(prefix="sketchbook-") as tmp:
        image, identity = assemble(Path(tmp).resolve(), stock, *tools)
        digest = sha256(image)
        require(
            args.development or digest == REFERENCE,
            f"Image differs from the reference build ({digest}). No output saved.",
        )
        label = (
            "Sketchbook-DT2-1.17" if digest == REFERENCE else "UNVERIFIED-development"
        )
        if args.output:
            out = args.output.resolve()
            out.mkdir(parents=True)
        else:
            parent = ROOT / "out/sketchbook"
            parent.mkdir(parents=True, exist_ok=True)
            out = Path(tempfile.mkdtemp(prefix=identity + "-", dir=parent))
        for ext in (".plan.json", ".addrmap.json", ".syx"):
            shutil.copyfile(image.with_suffix(ext), out / (label + ext))
        (out / "SHA256SUMS").write_text(f"{digest}  {label}.syx\n")
        print(f"Image ID {identity}\nSHA-256 {digest}\n{out / (label + '.syx')}")
        if digest != REFERENCE:
            print("Development build differs from the reference. Do not install it.")


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as exc:
        if exc.output:
            print(exc.output, file=sys.stderr)
        sys.exit(f"Build command failed: {exc}")
    except (OSError, ValueError) as exc:
        sys.exit(f"Sketchbook: {exc}")
