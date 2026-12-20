"""Compose the existing per-track STRETCH renderer with the local DigiKit Core."""

import hashlib
import struct

from tools.patchkit.dsp_patch import Stream

from . import stretch as author
from .checks import require
from .renderer import COLD_BASE, HOT_BASE
from .stream import blocks, check_stream, header
from .stretch import MOS_BASE as BASE

STOCK_BYTES = 0x19000000
SAMPLE_BYTES = 0x18800000
TAG = "machine-lab/capicola-stretch@0.1.0"
HOST = "machine-lab/stretch-host@0.1.0"
STAGING_OFFSET = 523648
POOL_SITES = (
    (0x40153AE0, 0x243C, 0x400),
    (0x40153AF0, 0x203C, 0),
    (0x40153AFA, 0x203C, 0),
    (0x4015470A, 0x0C80, 0x400),
    (0x40154762, 0x0C82, 0),
    (0x40154AEA, 0x0C86, 0),
)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def note(plan, cpu, addr, data, name, old=None, code=(), owner=TAG):
    plan["writes"].append(
        dict(
            cpu=cpu,
            addr=addr,
            len=len(data),
            kind="place" if old is None else "patch",
            owner=owner,
            what=name,
            old_sha256=digest(old) if old is not None else None,
            new_sha256=digest(data),
            new_hex=data.hex() if len(data) <= 32 else None,
            code=list(code),
        )
    )


def segment_offset(image, stock_size, where, size):
    pos = stock_size
    while pos + 4 <= len(image):
        length = struct.unpack_from(">I", image, pos)[0]
        if length == 0xFFFFFFFF:
            break
        dest, _bss = struct.unpack_from(">II", image, pos + 4)
        pos += 12
        require(pos + length <= len(image), "Invalid expansion payload")
        if dest <= where and where + size <= dest + length:
            return pos + where - dest
        pos += length
    raise ValueError(f"Address {where:#x} is outside expansion payloads")


def control_image(core, stock, plan):
    edited = bytearray(author.capi_main_os(core))
    baseline = author.capi_main_os(stock)
    _, site, _, code, _, _ = author.SLOTS[0]
    row = author.PARAM_TABLE + code * author.PARAM_STRIDE
    edits = [
        (site, 6),
        (row, 60),
        (author.CAVE, 65),
        (author.GRAPHIC_SITES[code], 6),
        (author.FLAGS_SITES[code][0], 2),
    ]
    for address, size in edits:
        i = address - BASE
        require(
            core[i : i + size] == stock[i : i + size]
            and edited[i : i + size] == baseline[i : i + size],
            "STRETCH stock control site drift",
        )
        note(
            plan,
            "cf",
            address,
            edited[i : i + size],
            "STRETCH controls",
            core[i : i + size],
        )
    for address, opcode, pad in POOL_SITES:
        i = address - BASE
        old = struct.pack(">HI", opcode, STOCK_BYTES + pad)
        require(edited[i : i + 6] == old, "Unexpected sample pool limit")
        data = struct.pack(">HI", opcode, SAMPLE_BYTES + pad)
        edited[i : i + 6] = data
        note(plan, "cf", address, data, "Capicola sample-pool reservation", old)
    # The compiled Core provider has its own capacity estimate and PCM-handle
    # geometry check. Offsets are relative to the exact OS 1.17 provider symbols.
    for function, offset, opcode, bias in (
        ("dkpool_free_frames", 36, 0x0C80, 0x3FF),
        ("dkpool_free_frames", 44, 0x223C, 0x400),
        ("step", 486, 0xB5FC, -1),
        ("step", 496, 0x247C, 0x400),
    ):
        address = plan["symbols"]["core/sample-pool@0.1.0:" + function] + offset
        i = segment_offset(core, len(stock), address, 6)
        old = struct.pack(">HI", opcode, STOCK_BYTES + bias)
        require(edited[i : i + 6] == old, "Core sample-pool bounds drift: " + function)
        data = struct.pack(">HI", opcode, SAMPLE_BYTES + bias)
        edited[i : i + 6] = data
        note(plan, "cf", address, data, "Core sample-pool " + function, old)
    # core/rows moved the working table. The registered edit owns its two names,
    # range and formatter. Stock also sets the owner and the owner-name pointer.
    table = next(s for s in plan["sections"] if s["name"] == "pf_table")
    require(
        table["from_addr"] == author.PARAM_TABLE, "Unexpected working parameter table"
    )
    address = table["addr"] + code * 60
    i = segment_offset(core, len(stock), address, 60)
    target = list(struct.unpack_from(">15I", baseline, row - BASE))
    current = list(struct.unpack_from(">15I", core, i))
    for field, name in [(10, b"Capicola\0"), (12, b"CAPI\0")]:
        p = segment_offset(core, len(stock), current[field], len(name))
        require(core[p : p + len(name)] == name, "Capicola registry name mismatch")
        target[field] = current[field]
    for field in (0, 11):
        require(
            current[field]
            == struct.unpack_from(">I", stock, row - BASE + 4 * field)[0],
            "Parameter owner mismatch",
        )
        current[field] = target[field]
    require(
        current == target, "Working parameter descriptor differs from original STRETCH"
    )
    data = struct.pack(">15I", *current)
    edited[i : i + 60] = data
    note(plan, "cf", address, data, "STRETCH working descriptor", core[i : i + 60])
    return edited


def module_controls(edited, stock_size, plan):
    symbols = plan["symbols"]
    _, site, field, param, _, _ = author.SLOTS[0]
    require(
        (site + 6, field, param) == (0x401C4C7C, 0x4293B9C8, 0xCC),
        "STRETCH constructor does not match the host",
    )
    at = site - BASE
    old = struct.pack(">HI", 0x4EF9, author.CAVE)
    require(edited[at : at + 6] == old, "Expected original STRETCH selector")
    new = struct.pack(">HI", 0x4EF9, symbols[HOST + ":capi_src_rebuild"])
    edited[at : at + 6] = new
    note(plan, "cf", site, new, "Rebuild selected STRETCH parameter", old, owner=HOST)

    row = next(r for r in plan["info"] if r["name"] == "dyndsp_info")
    host = next(r for r in plan["info"] if r["name"] == "capi_host")
    area = symbols["core/dsp-link@0.1.0:_dl_area"]
    require(
        row["words"][3:5] == [area, 524224]
        and host["words"][:3] == [0x43504831, 1, area + STAGING_OFFSET]
        and host["words"][4] == field,
        "Unexpected DSP module area or renderer host info",
    )
    addr = row["addr"] + 16
    i = segment_offset(edited, stock_size, addr, 4)
    old, new = struct.pack(">I", 524224), struct.pack(">I", STAGING_OFFSET)
    require(edited[i : i + 4] == old, "DSP area limit drift")
    edited[i : i + 4] = new
    row["words"][4] = STAGING_OFFSET
    note(
        plan,
        "cf",
        addr,
        new,
        "Reserve the renderer mailbox outside allocatable module memory",
        old,
        owner=HOST,
    )
    # cap_dsp_bytes is an independent alias of this same size word in the plan.
    for info in plan["info"]:
        if info["addr"] == addr and info["words"]:
            info["words"][0] = STAGING_OFFSET


def audio_image(core, plan, loader):
    check_stream(core)
    stream = Stream(core)
    call = 0x28000000 + 2 * 0x1C6AF1
    old = bytes.fromhex("04181c007655")
    require(
        stream.read(call, 6) == old,
        "STRETCH dispatch mismatch",
    )

    def branch(opcode, target):
        require(0 <= target < 1 << 24, "Invalid SHARC branch target")
        return struct.pack("<HHH", opcode, target >> 16, target & 0xFFFF)

    symbols = plan["symbols"]
    new = branch(0x1804, symbols[HOST + ":_capi_dispatch"])
    sw = symbols["core/dsp-link@0.1.0:_dl_copied"]
    hook = loader["l2_byte_base"] + 2 * (sw - loader["l2_sw_base"])
    before = bytes.fromhex("3e0210000a9e")
    require(
        stream.read(hook, 6) == before,
        "DigiKit transfer completion site drift",
    )
    jump = branch(0x063E, symbols[HOST + ":_capi_copied"])
    require(len(jump) == len(new) == 6, "Unexpected stock renderer branch encoding")
    stream.write(hook, jump)
    note(
        plan,
        "sharc",
        hook,
        jump,
        "Bounded renderer mailbox completion",
        before,
        owner=HOST,
    )
    stream.write(call, new)
    note(plan, "sharc", call, new, "STRETCH dispatch", old)
    # The readback provider checks the unbiased sample window before export.
    sw = plan["symbols"]["core/live-samples@0.2.0:_lv_L_branch_valid_header_0"]
    block = loader["l2_byte_base"] + 2 * (sw - loader["l2_sw_base"])

    def load_limit(register, size):
        return struct.pack("<BBHH", register, 0x0F, size >> 16, size & 0xFFFF)

    for offset, register in ((14, 1), (32, 3)):
        addr = block + offset
        old = load_limit(register, STOCK_BYTES)
        require(stream.read(addr, 6) == old, "DSP readback bounds drift")
        new = load_limit(register, SAMPLE_BYTES)
        stream.write(addr, new)
        note(plan, "sharc", addr, new, "Sketchbook readback pool bound", old)
    items = blocks(stream.blob)

    def physical(addr):
        return addr - 0x28000000 if 0x28000000 <= addr < 0x30000000 else addr

    occupied = [
        (physical(a), physical(a) + n) for f, a, n, _, _ in items if n and f != 0x5001
    ]
    # Includes Core's run-time DSP arena and bss, absent from the boot payloads.
    occupied.extend(
        (physical(w["addr"]), physical(w["addr"]) + w["len"])
        for w in plan["writes"]
        if w["cpu"] == "sharc"
    )
    # The module supplies the code after boot. Only reserve the space here.
    additions = [
        ("hot code and scratch", 0x28000000 + HOT_BASE, 0x2DF000 - HOT_BASE),
        ("cold code", COLD_BASE, (33234 + 3) & ~3),
        ("voice state", 0x200E0000, 32 * 0x400),
        ("keyframe rings", 0x9CA2BAD0, 32 * 0x5000),
    ]
    added = []
    for name, addr, n in additions:
        lo = physical(addr)
        require(
            all(lo + n <= a or lo >= b for a, b in occupied),
            "Capicola memory overlap: " + name,
        )
        occupied.append((lo, lo + n))
        note(plan, "sharc", addr, bytes(n), name)
        added.append((0x101, addr, n, 0, b""))
        if name in ("cold code", "voice state"):
            plan["regions"]["dsp.l2"][0] += n
    require(
        plan["regions"]["dsp.l2"][0] <= plan["regions"]["dsp.l2"][1],
        "DigiKit L2 capacity exceeded",
    )
    # Keep every prior FIRST pointer except the one whose application grew.
    growth = sum(16 + len(item[4]) for item in added)
    last_first = max(i for i, b in enumerate(items) if b[0] == 0x5001)
    flags, addr, n, arg, data = items[last_first]
    items[last_first] = (flags, addr, n, arg + growth, data)
    items[-1:-1] = added
    result = b"".join(header(*b[:4]) + b[4] for b in items)
    return result, check_stream(result)


def stamp(main, old_dsp, new_dsp, previous_main, stock_hash):
    marker = b"DKIMGID1"
    require(main.count(marker) == 1, "Image ID marker count")
    at = main.index(marker) + len(marker)

    def identity(cpu, dsp):
        data = bytearray(cpu)
        data[at : at + 8] = bytes(8)
        h = hashlib.sha256(b"DKIMG1" + bytes.fromhex(stock_hash))
        for section in (data, dsp):
            h.update(struct.pack(">I", len(section)))
            h.update(section)
        return h.digest()[:8]

    require(
        identity(previous_main, old_dsp) == previous_main[at : at + 8],
        "Invalid parent Core ID",
    )
    new = identity(main, new_dsp)
    main[at : at + 8] = new
    return new.hex()
