"""Check the bounded paired results and retain raw, unnormalized hashes."""

import argparse
import hashlib
import json
import math
import struct
from pathlib import Path


def digest(data):
    return hashlib.sha256(data).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    parser.add_argument("--lab", type=Path, required=True)
    args = parser.parse_args()
    out = args.output.resolve()
    fixture = args.lab / "out/runs/sketch-native-migration-20261023-07"
    modes = ["old96", "new96", "current-repeat96", "current-stock96", "old17-7flow-96"]
    fields = {"voice": 8192, "reply": 0xABC, "mix": 256, "ring": 256}
    data = {}
    for mode in modes:
        report = json.loads((out / mode / "report.json").read_text())
        assert len(report["blocks"]) == 96
        data[mode] = {}
        for ext, length in fields.items():
            blocks = [(out / mode / f"{i}.{ext}").read_bytes() for i in range(96)]
            assert all(len(block) == length for block in blocks)
            data[mode][ext] = b"".join(blocks)
    phases = ["A", "retained-A", "B-frozen-A", "late-frozen-A"]
    for mode, prefix in [("old96", "legacy/"), ("new96", "native-")]:
        for ext, suffix in [("voice", "pcm"), ("reply", "reply")]:
            saved = b"".join(
                (fixture / f"{prefix}{phase}.{suffix}").read_bytes() for phase in phases
            )
            assert saved == data[mode][ext], (
                f"Original migration evidence differs: {mode}/{ext}"
            )
    for mode in ["current-repeat96", "current-stock96"]:
        assert data[mode] == data["new96"], f"Repeat/stock control differs: {mode}"
    assert data["old17-7flow-96"] == data["old96"], (
        "Causal control does not explain all bytes"
    )
    assert data["old96"]["voice"] == data["new96"]["voice"]
    measurements = {}
    for ext, length in fields.items():
        old, new = data["old96"][ext], data["new96"][ext]
        different = [
            i
            for i in range(96)
            if old[i * length : (i + 1) * length] != new[i * length : (i + 1) * length]
        ]
        row = {
            "old_sha256": digest(old),
            "candidate_sha256": digest(new),
            "first_changed_block_zero_based": next(iter(different), None),
            "changed_blocks": len(different),
            "changed_bytes": sum(x != y for x, y in zip(old, new, strict=True)),
        }
        if ext in ("mix", "ring"):
            fmt = f"<{len(old) // 4}" + ("f" if ext == "mix" else "i")
            divisor = 1 if ext == "mix" else 2**31
            x, y = [struct.unpack(fmt, raw) for raw in (old, new)]
            assert all(math.isfinite(v) for v in (*x, *y))
            row["difference_rms"] = (
                sum(((a - b) / divisor) ** 2 for a, b in zip(x, y, strict=True))
                / len(x)
            ) ** 0.5
            row["peak_old_candidate"] = [max(map(abs, z)) / divisor for z in (x, y)]
        measurements[ext] = row
    offsets = {
        i % 0xABC
        for i, (x, y) in enumerate(
            zip(data["old96"]["reply"], data["new96"]["reply"], strict=True)
        )
        if x != y
    }
    assert all(i in range(0x14, 0x18) or 0x1C <= i < 0xA9C for i in offsets)
    report = {
        "status": "reply-and-final-output-differences-causally-explained",
        "recommendation": "retain-active-baseline-until-native-recorder-integration",
        "candidate_revision": "38dfbe4ae88263511eed95691c07fc07e17b6f26",
        "baseline_revision": "277760aad51b036a4756db051409d4d3b1eeccbc",
        "blocks": 96,
        "measurements": measurements,
        "current_repeat_exact": True,
        "current_stock_exact": True,
        "original_migration_voice_and_replies_reproduced": True,
        "type17_and_type7a_9a_11a_old_semantics_reproduce_baseline_exactly": True,
        "reply_header_changed_offsets": sorted(i for i in offsets if i < 0x1C),
        "reply_trailer_exact": True,
        "recordings": 0,
        "native_capture_qualified": False,
        "hardware": False,
        "listening": False,
        "scripts": {
            path.name: digest(path.read_bytes())
            for path in Path(__file__).parent.iterdir()
            if path.is_file()
        },
    }
    (out / "report.json").write_text(json.dumps(report, indent=2))
    print(report["status"])


if __name__ == "__main__":
    main()
