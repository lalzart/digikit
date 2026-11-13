"""Build the old SIMD omissions as a causal control in an isolated checkout.

Never use this library as a corrected emulator or install it into the lab.
All tracked source bytes are restored before compiling the diagnostic core.
"""

import argparse
import hashlib
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
REVISION = "38dfbe4ae88263511eed95691c07fc07e17b6f26"
FILES = ["forms_move.py", "forms_dag.py", "forms_flow.py"]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    out = args.output.resolve()
    assert out.is_relative_to(ROOT / "out/runs"), "Use a fresh ignored run"
    # Committing these diagnostic helpers must not invalidate the replay.
    # Require the authenticated ancestor and unchanged upstream source tree;
    # only this note and the diagnostic helper directory may differ.
    subprocess.run(
        ["git", "merge-base", "--is-ancestor", REVISION, "HEAD"],
        cwd=ROOT,
        check=True,
    )
    subprocess.run(
        [
            "git",
            "diff",
            "--quiet",
            REVISION,
            "--",
            ".",
            ":(exclude)docs/findings/buf-native-compat-os116.md",
            ":(exclude)tools/sharc_dev/buf_compat",
        ],
        cwd=ROOT,
        check=True,
    )
    originals = {}
    for name in FILES:
        path = Path("tools/sharc_dev/sharc_core") / name
        actual = (ROOT / path).read_bytes()
        expected = subprocess.check_output(
            ["git", "show", f"{REVISION}:{path}"], cwd=ROOT
        )
        assert actual == expected, f"Refuse changed source: {path}"
        originals[path] = actual
    out.mkdir(parents=True, exist_ok=False)
    patches = [
        Path(__file__).with_name(n) for n in ("old-type17.patch", "old-type7flow.patch")
    ]
    try:
        for path in patches:
            subprocess.run(
                ["patch", "-t", "-N", "-p1", "-i", str(path)], cwd=ROOT, check=True
            )
        with (out / "generate.log").open("w") as log:
            subprocess.run(
                [
                    sys.executable,
                    "-B",
                    "-m",
                    "tools.sharc_dev.sharc_transpile",
                    "--strict",
                    "--out",
                    str(out / "gen"),
                    "--work",
                    str(out / "work"),
                ],
                cwd=ROOT,
                stdout=log,
                stderr=subprocess.STDOUT,
                check=True,
                timeout=120,
            )
    finally:
        for path, data in originals.items():
            (ROOT / path).write_bytes(data)
    assert all((ROOT / path).read_bytes() == data for path, data in originals.items())
    env = dict(os.environ, SHARC_GEN_DIR=str(out / "gen"), CARGO_BUILD_JOBS="2")
    with (out / "build.log").open("w") as log:
        subprocess.run(
            [
                "rustup",
                "run",
                "1.98.1",
                "cargo",
                "build",
                "--locked",
                "--offline",
                "--release",
                "--lib",
                "-p",
                "sharc-native",
                "--target-dir",
                str(out / "target"),
            ],
            cwd=ROOT,
            env=env,
            stdout=log,
            stderr=subprocess.STDOUT,
            check=True,
            timeout=600,
        )
    library = out / "target/release/libsharc_native.dylib"
    report = {
        "revision": REVISION,
        "production_fix": False,
        "source_restored": True,
        "original_source_sha256": {
            str(path): hashlib.sha256(data).hexdigest()
            for path, data in originals.items()
        },
        "patch_sha256": {path.name: digest(path) for path in patches},
        "generated": {
            path.name: digest(path)
            for path in (out / "gen").iterdir()
            if path.is_file()
        },
        "library": str(library),
        "library_sha256": digest(library),
    }
    (out / "counterfactual.json").write_text(json.dumps(report, indent=2))
    print(library)


if __name__ == "__main__":
    main()
