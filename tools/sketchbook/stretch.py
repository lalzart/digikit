"""OS 1.17 STRETCH only. Adapted from dt2-capicola firmware/build_cap.py."""

import struct

from .checks import require

MOS_BASE = 0x40000400
CAVE = 0x402E5290
PARAM_TABLE = 0x4020F59C
PARAM_STRIDE = 60
SLOTS = [
    ("STRETCH", 0x401C4C76, 0x4293B9C8, 0xCC, 2, 0x40242C8A),
    ("REPITCH", 0x401C4CF0, 0x4293B9F4, 0xFA, 3, 0x402277D2),
]
FLAGS_SITES = {0xCC: (0x401C2946, 0x401C294E)}
GRAPHIC_SITES = {0xCC: 0x401C2956}


def capi_main_os(mos):
    out = bytearray(mos)

    def replace(addr, old, new):
        offset = addr - MOS_BASE
        require(
            len(old) == len(new) and out[offset : offset + len(old)] == old,
            f"Unexpected STRETCH input at {addr:#x}",
        )
        out[offset : offset + len(old)] = new

    # Keep both original stubs for the author's string offsets. REPITCH stays stock.
    stubs = b"".join(
        struct.pack(
            ">HHIHIHHIH",
            0x2F00,
            0x203C,
            code,
            0x23C0,
            field,
            0x201F,
            0x4EF9,
            site + 6,
            0x4E71,
        )
        for _, site, field, code, _, _ in SLOTS
    )
    replace(CAVE, bytes(65), stubs + b"Capicola".ljust(12, b"\0") + b"CAPI\0")
    _, site, field, code, owner, name = SLOTS[0]
    replace(
        site,
        struct.pack(">HIH", 0x42B9, field, 0x4E92),
        struct.pack(">HIH", 0x4EF9, CAVE, 0x4E92),
    )
    row = PARAM_TABLE + code * PARAM_STRIDE
    old = struct.pack(
        ">15I",
        0,
        27,
        0,
        0x7F00,
        0,
        0,
        0x12FFFF,
        0x81,
        0x117,
        0,
        0x40242F64,
        0x4022775B,
        0x40242F6E,
        0x400E1588,
        0x4023F81C,
    )
    new = list(struct.unpack(">15I", old))
    new[0], new[3] = owner, 0x100
    new[10:14] = [CAVE + 48, name, CAVE + 60, 0x400E1AC0]
    replace(row, old, struct.pack(">15I", *new))
    replace(
        GRAPHIC_SITES[code],
        struct.pack(">HI", 0x4879, 0x4293B364),
        struct.pack(">HI", 0x4879, 0x4293B024),
    )
    flag, store = FLAGS_SITES[code]
    expected = struct.pack(">HI", 0x23C1, 0x4293C040 + code * 0x44)
    require(
        mos[store - MOS_BASE : store - MOS_BASE + 6] == expected,
        "Parameter flags moved",
    )
    replace(flag, bytes([0x72, 32]), bytes([0x72, 4]))
    return bytes(out)
