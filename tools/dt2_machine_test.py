"""Local, emulator-only DTII 1.16 machine experiment (no hardware output)."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import struct
import sys
import time
from pathlib import Path
from types import SimpleNamespace

REPO = Path(__file__).resolve().parents[1]
WORKSPACE = REPO.parent.parent
OUT = REPO / "out/machine-test-116"
STOCK = REPO / "out/sections/dt2-1.16"
SYX = (
    WORKSPACE
    / "outputs/elektron-firmware-research/firmware/originals/Digitakt_II_OS1.16.syx"
)
CARD = REPO / "out/plusdrive/auto/be080a1acd14/dt2.img"
STOCK_READY = REPO / "snapshots/dt2-1.16-auto/be080a1acd14/ready.snap"
sys.path[:0] = [str(REPO), str(REPO / "tools")]


def configure(main: Path) -> None:
    os.chdir(REPO)
    os.environ["DT2_SYX"] = str(SYX)
    os.environ["DT2_SECTIONS"] = str(STOCK)
    os.environ["DT2_MAIN_IMG"] = str(main)
    os.environ["SHARC_NATIVE_LIB"] = str(
        REPO / "out/native/playground-116/target/release/libsharc_native.dylib"
    )


def prepare_cpu(name="TEST") -> None:
    import struct

    import machinebuild
    import machinepatch
    import machineprofile
    from snapread import Snapshot

    OUT.mkdir(parents=True, exist_ok=True)
    main = STOCK / "section_3_MAIN_OS.bin"
    sha, profile = machineprofile.profile_for(main)
    if profile is not machineprofile.DT2_116:
        raise ValueError("Expected stock DTII 1.16")
    snap = Snapshot(str(STOCK_READY))
    addr = profile["descriptor_base"] + 6 * profile["descriptor_stride"] + 8
    fields = struct.unpack(">9I", snap.read(addr, 36))
    spec = machinepatch.MachineSpec(
        name=name,
        short="SIN" if name == "SINE" else "TST",
        desc_name=name,
        desc_short="SIN" if name == "SINE" else "TST",
        clone_of=6,
        fields=fields,
    )
    writes, patched = machinebuild.plan_and_verify(
        main, profile, spec, machinepatch.PARTS
    )
    target = OUT / f"{name}_MAIN_OS.bin"
    target.write_bytes(patched)
    manifest_name = "cpu-patch-SINE.json" if name == "SINE" else "cpu-patch.json"
    (OUT / manifest_name).write_text(
        json.dumps(
            {
                "original_sha256": sha,
                "patched_sha256": hashlib.sha256(patched).hexdigest(),
                "fields": fields,
                "writes": [
                    {"address": hex(a), "old": o.hex(), "new": n.hex()}
                    for a, o, n in writes
                ],
                "scope": "MAIN override for local emulator only; original SYX unchanged",
            },
            indent=2,
        )
        + "\n"
    )
    configure(target)
    import dt2gui
    from emu import checkpoint

    directory = OUT / f"{name.lower()}-boot"
    directory.mkdir(exist_ok=True)
    boot = directory / "boot400M.snap"
    if not boot.exists():
        checkpoint.make(
            [400_000_000],
            prefix=str(directory / "boot"),
            syx=str(SYX),
            img_path=str(target),
            card_image=str(CARD),
        )
    if not (directory / "ready.snap").exists():
        dt2gui.build_ready_snapshot(str(directory), str(CARD), str(SYX))
    print(f"CPU test image and cold-boot snapshot ready: {directory}", flush=True)


class WireRecorder:
    """Record real CPU transactions; return the same zero replies as LiveFramePeer."""

    period = 200_000

    def __init__(self):
        self.frames = []

    def open(self):
        return self

    def close(self):
        pass

    def device_name(self):
        return "offline wire recorder (no audio device)"

    def push_frame(self, frame):
        if len(self.frames) >= 4096:
            raise RuntimeError("CPU wire capture exceeded 4096-frame bound")
        self.frames.append(bytes(frame))

    def frame_stats(self):
        count = len(self.frames)
        return SimpleNamespace(
            pushed=count,
            trig_pushed=sum(f[0x22:0x24] != b"\0\0" for f in self.frames),
            taken=0,
            repeats=0,
            max_depth=count,
            merged=0,
        )

    def stats(self):
        return SimpleNamespace(underruns=0)

    def render_stats(self):
        return SimpleNamespace(
            frames=0, clean=0, stopped=0, nonzero_frames=0, median_us=0, p99_us=0
        )


def save_frames(path, frames):
    blob = b"DTFR" + struct.pack("<II", 1, len(frames))
    blob += b"".join(struct.pack("<I", len(f)) + f for f in frames)
    path.write_bytes(blob)


def capture_cpu(machine_type: int, name="TEST") -> None:
    import framelink
    from emu import gui, panel
    from live_gui_check import _pause_at_limit
    from machinecheck import derive_down_taps

    patched = machine_type == 7
    main = OUT / f"{name}_MAIN_OS.bin" if patched else STOCK / "section_3_MAIN_OS.bin"
    snapshot = OUT / f"{name.lower()}-boot/ready.snap" if patched else STOCK_READY
    prefix = "sine-" if patched and name == "SINE" else ""
    configure(main)
    if patched:
        original = (STOCK / "section_3_MAIN_OS.bin").read_bytes()
        candidate = main.read_bytes()
        source_sha = hashlib.sha256(original).hexdigest()
        # Permit only this audited image to reuse the unchanged frame-link sites.
        manifest_name = "cpu-patch-SINE.json" if name == "SINE" else "cpu-patch.json"
        manifest = json.loads((OUT / manifest_name).read_text())
        if hashlib.sha256(candidate).hexdigest() != manifest["patched_sha256"]:
            raise ValueError("CPU patch does not match manifest")
        profile = framelink.PROFILES[source_sha]
        for name in ("handler", "driver", "counter", "gate"):
            offset = profile[name] - 0x40000400
            if (
                0 <= offset < len(original)
                and original[offset : offset + 64] != candidate[offset : offset + 64]
            ):
                raise ValueError(f"Frame-link site changed: {name}")
        framelink.PROFILES[manifest["patched_sha256"]] = dict(profile)

    recorder = WireRecorder()
    emu = gui.Emulator(
        str(snapshot),
        syx=str(SYX),
        card_image=str(CARD),
        live=recorder,
        fast=False,
        realtime=False,
        panel_dwell=4,
    )
    emu.pause.set()
    emu.start()
    report = {
        "machine_type": machine_type,
        "snapshot": str(snapshot),
        "main_sha256": hashlib.sha256(main.read_bytes()).hexdigest(),
    }
    deadline = time.monotonic() + 600

    def advance_until(predicate):
        emu.pause.clear()
        while not predicate():
            if not emu.is_alive() or emu.error:
                raise RuntimeError(f"CPU worker stopped: {emu.error}")
            if time.monotonic() > deadline:
                raise TimeoutError("CPU capture exceeded 600 seconds")
            time.sleep(0.005)
        _pause_at_limit(emu)

    try:
        if not emu.ready.wait(60) or emu.error:
            raise RuntimeError(f"CPU worker failed: {emu.error}")
        print(f"Buttons: {emu.button_names}", flush=True)

        def code(name):
            matches = [k for k, v in emu.button_names.items() if v.upper() == name]
            if len(matches) != 1:
                raise ValueError(f"Cannot uniquely resolve button {name}: {matches}")
            return matches[0]

        def tap(name):
            return [("press", code(name), None), ("release", code(name), None)]

        sequence = [("press", code("FUNC"), None)] + tap("SRC")
        sequence += [("release", code("FUNC"), None)]
        sequence += tap("DOWN") * derive_down_taps(machine_type, 7)
        emu.inbox.extend(sequence)
        advance_until(lambda: not emu.inbox and emu.stats["instrs"] > 5_000_000)
        settle = emu.stats["instrs"]
        advance_until(lambda: emu.stats["instrs"] >= settle + 3_000_000)
        if emu._panel_latch:
            panel.write_png(
                emu._panel_latch, str(OUT / f"{prefix}type-{machine_type}-menu.png")
            )
        emu.inbox.extend(tap("YES") * 2)
        advance_until(lambda: not emu.inbox)
        selected_at = emu.stats["instrs"]
        advance_until(lambda: emu.stats["instrs"] >= selected_at + 50_000_000)
        report["persistence_instructions"] = emu.stats["instrs"] - selected_at
        report["selected_wire_type"] = int.from_bytes(
            recorder.frames[-1][0x94:0x96], "big"
        )
        report["track_object_type"] = emu._uc.mem_read(0x4265338E, 1)[0]
        if emu._panel_latch:
            panel.write_png(
                emu._panel_latch, str(OUT / f"{prefix}type-{machine_type}-panel.png")
            )
        if report["track_object_type"] != machine_type:
            raise RuntimeError(f"Machine selection failed: {report}")
        report["trigger_capture_start"] = len(recorder.frames)
        # Keep one real stable control frame as the offline DSP pre-roll source.
        stable = recorder.frames[-1]
        emu.inbox.extend(tap("TRIG 1"))
        start = emu.stats["instrs"]
        advance_until(lambda: emu.stats["instrs"] >= start + 12_000_000)
        frames = [stable] + recorder.frames[report["trigger_capture_start"] :]
        report["trig_indices"] = [
            i for i, f in enumerate(frames) if f[0x22:0x24] != b"\0\0"
        ]
        report["wire_types_after_trigger"] = sorted(
            {int.from_bytes(f[0x94:0x96], "big") for f in frames}
        )
        report["stats"] = dict(emu.stats)
        report["faulted_pages"] = sorted(emu._faulted_pages)
        report["ok"] = bool(
            report["trig_indices"]
            and not report["faulted_pages"]
            and machine_type in report["wire_types_after_trigger"]
        )
        save_frames(OUT / f"{prefix}type-{machine_type}.dtfr", frames)
        save_frames(OUT / f"{prefix}type-{machine_type}-full.dtfr", recorder.frames)
        (OUT / f"{prefix}type-{machine_type}.json").write_text(
            json.dumps(report, indent=2) + "\n"
        )
        print(json.dumps(report, indent=2), flush=True)
        if not report["ok"]:
            raise RuntimeError("CPU trigger/fault check failed")
    finally:
        emu.stop_flag.set()
        emu.pause.clear()
        emu.join(timeout=30)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("phase", choices=["prepare", "capture"])
    parser.add_argument("--type", type=int, choices=[6, 7], default=7)
    parser.add_argument("--name", choices=["TEST", "SINE"], default="TEST")
    args = parser.parse_args()
    if args.phase == "prepare":
        prepare_cpu(args.name)
    elif args.phase == "capture":
        capture_cpu(args.type, args.name)


if __name__ == "__main__":
    main()
