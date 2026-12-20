"""Repack and verify the combined Core using DigiKit's container tools."""

import struct

from tools.firmware.build import rebuild
from tools.firmware.container import decode_syx, sections
from tools.firmware.extract import extract

from .checks import STOCK, read_json, require, sha256, write_json
from .compose import (
    audio_image,
    control_image,
    module_controls,
    note,
    segment_offset,
    stamp,
)


def protected(path):
    data, rows = sections(path)
    return {
        sid: (dest, data[off : off + n])
        for sid, off, n, dest in rows
        if sid not in (3, 7)
    }


def finish(stage, stock, reg, plan_path, map_path, bundle):
    extract(str(reg), str(stage / "base"))
    extract(str(stock), str(stage / "stock"))
    plan = read_json(plan_path)
    cpu_name = "section_3_MAIN_OS.bin"
    dsp_name = "section_7_BLOB.bin"
    old_cpu = (stage / "base" / cpu_name).read_bytes()
    old_dsp = (stage / "base" / dsp_name).read_bytes()
    stock_main = (stage / "stock" / cpu_name).read_bytes()
    cpu = control_image(old_cpu, stock_main, plan)
    module_controls(cpu, len(stock_main), plan)
    address_map = read_json(map_path)
    require(
        address_map["key"]["output_sha256"] == sha256(reg),
        "Staged address map drift",
    )
    dsp, _ = audio_image(old_dsp, plan, address_map["key"]["loader"])
    id_addr = plan["symbols"]["core/runtime@0.14.2:dkrt_image_id"]
    pos = segment_offset(old_cpu, len(stock_main), id_addr, 8)
    require(old_cpu[pos - 8 : pos] == b"DKIMGID1", "Incorrect Core identity symbol")
    image_id = stamp(cpu, old_dsp, dsp, old_cpu, STOCK)
    note(
        plan,
        "cf",
        id_addr,
        cpu[pos : pos + 8],
        "Composed image ID",
        old_cpu[pos : pos + 8],
    )
    image = stage / "runtime.syx"
    image.write_bytes(
        rebuild(str(reg), {3: bytes(cpu), 7: dsp}, pack="aplib", max_container=0x1FFE00)
    )
    extract(str(image), str(stage / "verified"))
    for name, expected in ((cpu_name, cpu), (dsp_name, dsp)):
        require(
            (stage / "verified" / name).read_bytes() == expected,
            "Repack mismatch: " + name,
        )
    for name in (
        "section_2_DSP.bin",
        "section_4_UPDATER.bin",
        "section_5_META.bin",
        "section_8_SECTION.bin",
    ):
        require(
            (stage / "verified" / name).read_bytes()
            == (stage / "stock" / name).read_bytes(),
            "Read-only section changed",
        )
    size = struct.unpack_from(">I", decode_syx(image))[0]
    packed = {sid: n for sid, off, n, dest in sections(image)[1]}
    output = plan["output"]
    output.update(
        syx_sha256=sha256(image),
        syx_bytes=image.stat().st_size,
        container_bytes=size,
        changed_sections=[[3, len(cpu), packed[3]], [7, len(dsp), packed[7]]],
    )
    output["budget"]["container_free"] = 0x1FFE00 - size
    plan_file = image.with_suffix(".plan.json")
    write_json(plan_file, plan)
    address_map["key"]["output_sha256"] = output["syx_sha256"]
    write_json(image.with_suffix(".addrmap.json"), address_map)
    require(
        protected(image) == protected(stock), "Protected section or version changed"
    )
    for component in bundle.iterdir():
        payload = component.read_bytes()
        require(
            payload and cpu.count(payload) == 1, "Invalid embedded " + component.name
        )
    return image, image_id
