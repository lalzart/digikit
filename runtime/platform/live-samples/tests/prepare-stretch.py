"""Prepare *copies* of the OS 1.17 port and Capicola host for a combined build."""

import argparse
import hashlib
import tomllib
from pathlib import Path

from tools.patchkit import dsp_patch, port_resolve


def check(ok, message):
    if not ok:
        raise ValueError(message)


def prepare(root, lab):
    device = root / "devices/digitakt-ii.toml"
    port = root / "ports/dt2-1.17.toml"
    bridge = lab / "machines/dt2-capicola/bridge/src/dsp/bridge.s"
    gain = bridge.with_name("stretch-gain.inc")
    for path in (device, port, bridge, gain):
        check(path.absolute() == path.resolve(), f"Refusing linked input {path}")
        check(
            not any((d / ".git").exists() for d in path.parents),
            f"Use a disposable copy of {path}",
        )

    stock = root / "firmware/Digitakt_II_OS1.17.syx"
    original = port.read_text()
    parsed = tomllib.loads(original)
    check(
        parsed["port"]["syx_sha256"]
        == hashlib.sha256(stock.read_bytes()).hexdigest()
        == "26c22f6652625ac2cfd47f7ee970d388ed8b6427dae3563c0a6a2f2d334350d5",
        "Expected stock OS 1.17",
    )
    # Reserve the authenticated renderer's padded cold section and 32 voice
    # states before first-fit placement. Preserve the stock cache exclusion.
    old = "dsp_l2_excludes = [[0x200FA000, 0x200FE000]]"
    new = "dsp_l2_excludes = [[0x200B0000, 0x200B81D4], [0x200E0000, 0x200E8000], [0x200FA000, 0x200FE000]]"
    source = device.read_text()
    check(source.count(old) + source.count(new) == 1, "Unexpected DSP memory layout")
    updated = source.replace(old, new)
    _, profile = port_resolve.stock_profile("dt2-1.17", root)
    index = port_resolve.dsp_section(profile)
    dsp = port_resolve.sections_of(stock, (index,))[index]
    stream = dsp_patch.Stream(dsp)
    region = next(r for r in parsed["region"] if r["name"] == "dsp.l2")
    check(
        region == port_resolve.dsp_l2_region(stream, tomllib.loads(source)["patch"]),
        "Stale port",
    )

    def render():
        text = port_resolve.render(parsed["port"], parsed["limits"], [region], [], [])
        return text.partition("[[region]]")[2]

    prior = render()
    check(prior and original.count(prior) == 1, "Unexpected port format")
    region.update(port_resolve.dsp_l2_region(stream, tomllib.loads(updated)["patch"]))
    output = original.replace(prior, render())
    check(tomllib.loads(output) == parsed, "Unexpected port changes")

    # Keep the renderer and its authenticated payload unchanged. Interpose
    # only on the host's per-lane call, before its existing readiness check.
    include = '#include "stretch-gain.inc"\n'
    raw = bridge.read_bytes()
    base = raw.replace(include.encode(), b"", 1)
    check(
        hashlib.sha256(base).hexdigest()
        == "b205f62616764f190375cd8bd49b441c1d0074a4cd2066e045b0a3e9946620e8",
        "Unexpected Capicola bridge revision",
    )
    before = b"_capi_dispatch:\n    DM(_capi_voice_r0) = R0;\n"
    check(base.count(before) == 1, "Missing STRETCH dispatch")
    adapted = base.replace(before, before + include.encode())
    check(raw in (base, adapted), "Misplaced gain adapter")
    adapter = (
        root / "runtime/platform/live-samples/src/dsp/stretch-gain.inc"
    ).read_bytes()
    check(
        not gain.exists() or gain.read_bytes() == adapter,
        "Different local gain adapter",
    )
    if updated != source:
        device.write_text(updated)
        port.write_text(output)
    if not gain.exists():
        gain.write_bytes(adapter)
    if adapted != raw:
        bridge.write_bytes(adapted)
    print(render().strip())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "stage", type=Path, help="Disposable DigiKit tree with stock inputs"
    )
    parser.add_argument(
        "lab", type=Path, help="Disposable machine-lab tree with the original bridge"
    )
    args = parser.parse_args()
    prepare(args.stage.absolute(), args.lab.absolute())
