"""Rebuild the pre-Overbridge recorder comparison using the original OS 1.17 trial inputs."""

import argparse
import hashlib
import json
import re
import shutil
import subprocess
import tempfile
import tomllib
from pathlib import Path

BASE = "bb25dcad26f6f1676ff4b92038f48a9ecef98e74"
TRIAL_IMAGE = "717dff53c092f802c4f7d485d581e11e3e75c30468a4e7a4db59d29e4ae9e315"
TRIAL_COMPANION = "dfa1e0b17593880409d4adb985bc674b87e44e70b30121220ba98f6a38ba149e"
SITES = {
    "cf.link.site.live_reply_driver",
    "dsp.link.site.live_lp0_event",
    "dsp.link.site.live_boot_wire_size",
}


def stock_transport_overlay(repo, overlay):
    for directory in ("runtime", "modules", "ports", "devices", "sdk", "services"):
        shutil.copytree(repo / directory, overlay / directory, symlinks=True)
    manifest = overlay / "runtime/platform/live-samples/module.toml"
    keep = []
    removed = {"op": [], "claim": []}
    for block in re.split(r"(?m)(?=^\[\[)", manifest.read_text()):
        kind = block.partition("\n")[0]
        if kind in ("[[op]]", "[[claim]]"):
            kind = kind.strip("[]")
            entry = tomllib.loads(block)[kind][0]
            site = entry.get("hook", entry.get("anchor", entry.get("resource", "")))
            site = site.replace(".hook.", ".site.")
            if site in SITES:
                removed[kind].append(site)
                continue
        keep.append(block)
    if any(sorted(sites) != sorted(SITES) for sites in removed.values()):
        raise ValueError("expected exactly the three readback writes and claims")
    text = "".join(keep)
    # Retain the readback objects and the rest of the recorder. Resolve their
    # now-unused continuation symbols to the untouched stock entry points.
    for site in ("cf.link.site.live_reply_driver", "dsp.link.site.live_lp0_event"):
        tail = f'"hook.{site}.tail"'
        if text.count(tail) != 1:
            raise ValueError(f"unexpected continuation binding for {site}")
        text = text.replace(tail, f'"{site}"')
    manifest.write_text(text)
    for name in ("src/dsp/dt2.s", "build/dsp-link-dt2.dko.json"):
        path = Path("runtime/platform/dsp-link") / name
        data = subprocess.check_output(["git", "show", f"{BASE}:{path}"], cwd=repo)
        (overlay / path).write_bytes(data)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    here = Path(__file__).resolve().parents[4]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--source",
        type=Path,
        default=here,
        help="pre-Overbridge recorder-fixed checkout with its original hardware trial outputs",
    )
    repo = parser.parse_args().source.resolve()
    runs = here / "out/runs"
    runs.mkdir(parents=True, exist_ok=True)
    trial = repo / "out/runs" / "sketchbook-current/overlap01/runtime-dt2"
    plan = json.loads(trial.with_suffix(".plan.json").read_text())
    if (
        plan["output"]["syx_sha256"] != TRIAL_IMAGE
        or digest(trial.with_suffix(".syx")) != TRIAL_IMAGE
        or digest(trial.with_suffix(".dksp")) != TRIAL_COMPANION
    ):
        raise ValueError("expected the original hardware trial build plan")
    modules = ",".join(x.split("@")[0] for x in plan["modules"])
    run = Path(tempfile.mkdtemp(dir=runs, prefix="sketchbook-readback-ab."))
    print(run, flush=True)
    overlay = run / "source"
    stock_transport_overlay(repo, overlay)
    pk = repo / "dist/patchkit/patchkit"
    firmware = repo / "firmware/Digitakt_II_OS1.17.syx"
    original = run / "sketchbook-exchange"
    original.mkdir()
    for suffix in (".syx", ".dksp", ".plan.json", ".addrmap.json"):
        shutil.copyfile(trial.with_suffix(suffix), original / ("runtime" + suffix))
    print(f"sketchbook-exchange {TRIAL_IMAGE}", flush=True)
    for label, source in (("fixed-exchange", repo), ("stock-exchange", overlay)):
        out = run / label
        out.mkdir()
        image = out / "runtime.syx"
        with (out / "apply.log").open("w") as log:
            subprocess.run(
                [
                    pk,
                    "--root",
                    source,
                    "apply",
                    "--firmware",
                    firmware,
                    "--modules",
                    modules,
                    "-o",
                    image,
                    "--plan",
                    out / "runtime.plan.json",
                    "--addrmap",
                    out / "runtime.addrmap.json",
                ],
                check=True,
                cwd=repo,
                stdout=log,
                stderr=subprocess.STDOUT,
            )
        if (
            json.loads((out / "runtime.plan.json").read_text())["modules"]
            != plan["modules"]
        ):
            raise ValueError("built-in module selection differs from the trial")
        if digest(image.with_suffix(".dksp")) != TRIAL_COMPANION:
            raise ValueError("companion differs from the trial")
        with (out / "preflight.log").open("w") as log:
            subprocess.run(
                [pk, "preflight", image],
                cwd=repo,
                check=True,
                stdout=log,
                stderr=subprocess.STDOUT,
            )
        print(f"{label} {digest(image)}", flush=True)


if __name__ == "__main__":
    main()
