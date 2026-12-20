"""Validate all DSP loader blocks, including zero-fill and reserved memory."""

import struct
from functools import reduce
from operator import xor

from .checks import require

BOOT_WORKSPACE = (0x200FE000, 0x20100000)
ROM_SOURCE = (
    "https://www.analog.com/media/en/dsp-documentation/processor-manuals/"
    "adsp-2156x_hwr.pdf"
)


def blocks(blob):
    """Read every byte, including legacy appends after FINAL; never stop silently.

    This is only the supported subset: BCODE 1, literal/FILL, FIRST|IGNORE, INIT,
    FINAL. Unsupported flags fail closed instead of modelling callbacks.
    """
    at, result = 0, []
    while at < len(blob):
        require(at + 16 <= len(blob), "Truncated DSP boot header")
        raw = blob[at : at + 16]
        code, target, count, argument = struct.unpack("<4I", raw)
        require(code >> 24 == 0xAD, "Invalid DSP boot signature")
        require(reduce(xor, raw) == 0, "Invalid DSP boot checksum")
        flags = code & 0xFFFF
        require(
            flags in (1, 0x101, 0x5001, 0x801, 0x8001), "Unsupported DSP boot flags"
        )
        end = at + 16 + (0 if flags & 0x100 else count)
        require(end <= len(blob), "Truncated DSP boot payload")
        result.append((flags, target, count, argument, blob[at + 16 : end]))
        at = end
    return result


def header(flags, target, count, argument):
    raw = bytearray(struct.pack("<4I", 0xAD000000 | flags, target, count, argument))
    raw[2] = reduce(xor, raw)
    return bytes(raw)


def check_stream(blob):
    """Documented boot rules plus stock FIRST next-application convention.

    HWR chapter 40, pp.40-39..43, 40-85. This validates a stream; it does not
    execute the ROM or qualify the physical SPI tail/ready-line behaviour.
    """
    items = blocks(blob)
    require(0 < len(blob) <= 0xFFFFF, "DSP boot stream exceeds sender capacity")
    require(items[0][0] == 0x5001, "DSP boot stream lacks initial FIRST")
    require(items[-1][0] == 0x8001, "DSP boot stream lacks terminal FINAL")
    require(all(b[0] != 0x8001 for b in items[:-1]), "DSP boot bytes after FINAL")
    firsts, at = [], 0
    for flags, target, count, argument, payload in items:
        require(count % 4 == 0, "Unaligned DSP boot byte count")
        if flags == 0x801:
            require(target % 4 == 0, "Unaligned DSP INIT target")
        if count and flags != 0x5001:
            require(target % 4 == 0, "Unaligned DSP boot load target")
            check_regions([(target, target + count)])
        if flags == 0x5001:
            firsts.append((at, argument))
        at += 16 + len(payload)
    for i, (at, argument) in enumerate(firsts):
        next_at = firsts[i + 1][0] if i + 1 < len(firsts) else len(blob)
        require(
            argument == next_at - at - 16, "Stale DSP FIRST next-application pointer"
        )
    return dict(
        blocks=len(items),
        bytes=len(blob),
        command_and_stream_tail_mod_1024=(len(blob) + 1) % 1024,
        final_is_last=True,
        headers_alignment_workspace_and_first_pointers_checked=True,
        rom_executed=False,
        source=ROM_SOURCE,
    )


def check_regions(regions):
    """Check decoded destination extents, including zero-fill destinations."""
    for lo, hi in regions:
        require(0 <= lo < hi <= 0x100000000, "Invalid DSP memory extent")
        require(
            hi <= BOOT_WORKSPACE[0] or lo >= BOOT_WORKSPACE[1],
            f"DSP boot workspace overlap: {lo:#x}..{hi:#x}",
        )
