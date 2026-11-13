"""Saved OS1.16 BUF replay: voice, complete reply, master mix and DAC ring.

Recorder input, callback boundaries and cadence remain explicit fixture models.
Counterfactual libraries are diagnostic only; no expected results are rewritten.
"""

import argparse
import hashlib
import json
import os
import sys
from pathlib import Path

p = argparse.ArgumentParser()
p.add_argument("mode", choices=["old", "new"])
p.add_argument("output", type=Path)
p.add_argument("--blocks", type=int, default=8)
p.add_argument("--library", type=Path)
p.add_argument("--stock", action="store_true")
p.add_argument("--lab", type=Path, required=True)
a = p.parse_args()
lab = a.lab.resolve()
assert 1 <= a.blocks <= 96
up = Path(__file__).resolve().parents[3]
fixture = lab / "out/runs/sketch-native-migration-20261023-07"
a.output = a.output.resolve()
a.output.mkdir(parents=True, exist_ok=False)
proof = json.loads((fixture / "report.json").read_text())
spec = json.loads((fixture / "spec.json").read_text())
assert proof["native_upstream_revision"] == "38dfbe4ae88263511eed95691c07fc07e17b6f26"
for key in ("blob", "main", "candidate"):
    assert (
        hashlib.sha256(Path(spec[key]).read_bytes()).hexdigest()
        == proof["input_hashes"][key]
    )

if a.mode == "old":
    sys.path.insert(0, str(lab))
    import uuid

    lab_run = lab / "out/runs" / ("native-reply-diagnostic-" + uuid.uuid4().hex[:12])
    lab_run.mkdir()
    os.environ["DT2_LAB_RUN_DIR"] = lab_run.name
    from lab.sketch_validation import pages, runtime

    Engine, metadata = runtime(a.output)
    from lab.flex_audio import baseline_pages
    from lab.flex_session import stock_inputs

    e = Engine(
        Path(json.loads((fixture / "spec.json").read_text())["blob"]).read_bytes()
    )
    e.publish(baseline_pages(stock_inputs()["lp0"]))
    assert e.state_bytes() == (fixture / "prepared.state").read_bytes()
    e.publish(
        pages(lab / "out/runs/sketch-relocated-coupled-20261023-01/pages-A-frozen.bin")
    )
    core, native = e.core, e.native

    def segment(start, stop):
        return e.run_segment(start, stop)

    def state():
        return e.state_bytes()
else:
    sys.path.insert(0, str(up))
    from tools.sharc_dev import sharc_diff as sd
    from tools.sharc_dev import sharc_transpile_run as native

    library = (
        a.library
        or up.parent
        / "digikit-main/out/native/target/generic/release/deps/libsharc_native.dylib"
    )
    if a.library:
        # Deliberate counterfactual build: its generated core has a different
        # semantic fingerprint. This exception is diagnostic and local only.
        native.check_build_info = lambda *args: None
    core = native.NativeCore(
        (fixture / ("stock-dsp.image" if a.stock else "dsp.image")).read_bytes(),
        str(library),
    )
    core.load_state(sd.unpack_state((fixture / "prepared.state").read_bytes()))
    for k, v in json.loads((fixture / "prepared-options.json").read_text()):
        core.set_option(k, v)

    def segment(start, stop):
        core.set_option(8, stop)
        core.fresh_call(start)
        core.run(4_000_000)
        assert core.pc() == stop, (hex(core.pc()), core.halt_reason)
        core.set_option(8, -1)

    def state():
        return sd.pack_state(core.export_state())

    def publish(packets):
        saved = [core.get_reg(k) for k in range(256)]
        segment(0x1C7ED7, 0x1C83FF)
        for k, v in enumerate(saved):
            core.set_reg(k, v)
        for at in range(0, len(packets), 4100):
            core.poke(0x268240, packets[at : at + 4100], 1)
            for k, v in [(4, 0), (8, 4), (12, 0x268220)]:
                core.set_reg(k, native.st.Const(v))
            segment(0x1C7E1F, 0x1C834A)
            for k, v in enumerate(saved):
                core.set_reg(k, v)

    publish((fixture / "legacy/A.lp0").read_bytes())
    metadata = {
        "library": str(library),
        "sha256": hashlib.sha256(library.read_bytes()).hexdigest(),
    }


def words(at, n):
    return b"".join(core.peek(at + i * 4).to_bytes(4, "little") for i in range(n))


names = ["A", "retained-A", "B-frozen-A", "late-frozen-A"]
wire = b"".join((fixture / f"legacy/{name}.wire").read_bytes() for name in names)
report = []
for i in range(a.blocks):
    if i == 12:
        if a.mode == "old":
            from lab.sketch_validation import pages

            f = lab / "out/runs/sketch-relocated-coupled-20261023-01"
            e.publish(pages(f / "pages-B.bin")[len(pages(f / "pages-A-frozen.bin")) :])
        else:
            publish((fixture / "legacy/B.lp0").read_bytes())
    if i in (0, 3, 4):
        (a.output / f"before-{i}.state").write_bytes(state())
    r = core.spi2_exchange(wire[i * 0xABC : (i + 1) * 0xABC])
    segment(0x1C7756, 0x1C775D)
    (a.output / f"{i}.reply").write_bytes(r)
    (a.output / f"{i}.mix").write_bytes(words(0x25F180, 64))
    voice = b"".join(words(0x2412CC + v * 0x1D8 + 4, 64) for v in range(32))
    (a.output / f"{i}.voice").write_bytes(voice)
    half = core.peek(0x25F780) ^ 1
    (a.output / f"{i}.ring").write_bytes(words(0x261CC8 + half * 256, 64))
    if i in (0, 3, 4):
        (a.output / f"after-{i}.state").write_bytes(state())
    report.append(
        {"block": i, "instructions": core.stats()["instructions"], "ring_flag": half}
    )
loaded_lab_sources = {}
for module in list(sys.modules.values()):
    filename = getattr(module, "__file__", None)
    if filename:
        path = Path(filename).resolve()
        if path.is_relative_to(lab / "lab") and path.suffix == ".py":
            relative = str(path.relative_to(lab))
            loaded_lab_sources[relative] = hashlib.sha256(path.read_bytes()).hexdigest()
for name, value in loaded_lab_sources.items():
    assert value == proof["source_hashes"][name], f"Imported lab source drift: {name}"
(a.output / "report.json").write_text(
    json.dumps(
        {
            "runtime": metadata,
            "blocks": report,
            "firmware": proof["input_hashes"],
            "diagnostic_counterfactual": bool(a.library),
            "stock": a.stock,
            "script_sha256": hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
            "recordings": 0,
            "hardware": False,
            "imported_lab_sources": loaded_lab_sources,
        },
        indent=2,
    )
)
