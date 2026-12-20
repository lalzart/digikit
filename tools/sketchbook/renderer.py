"""Build the pinned STRETCH renderer with the public Selache tools."""

import hashlib
import os
import re
import struct
import subprocess
import sys

from tools.sharc_dev.sharc_selache import (
    compare_listing,
    find_elf_section,
    swap_parcels,
)

from .capicola.bridge.prepare import BODY_SHA
from .checks import HERE, require

HOT_BASE = 0x2D7570
COLD_BASE = 0x200B0000
COLD_END = 0x200C0000
FLAGS = [
    "-DCC_F32",
    "-DCC_ALIGN=8",
    "-DCC_LINK",
    "-DCC_CLEAN",
    "-DGEN_BLEND_FIXED=0.0f",
    "-DGEN_BLEND_ZERO",
    "-DGEN_WSOLA",
    "-DGEN_BUILD=0",
]


def command(args, *, env=None):
    return subprocess.check_output(
        [str(x) for x in args],
        text=True,
        stderr=subprocess.STDOUT,
        timeout=180,
        env=env,
    )


def widen_adds(source):
    # Same semantics; this pinned DigiKit decoder lacks Selache's compact 2b ADD.
    return re.sub(
        r"(?m)^(\s*R\d+\s*=\s*R\d+\s*\+\s*R\d+;)([^\n]*)$",
        r".NOCOMPRESS;\n\1\2\n.COMPRESS;",
        source,
    )


def compile_author(output, selache):
    output.mkdir(parents=True, exist_ok=True)
    c = HERE / "renderer/capicola_c99/sharc"
    tools = selache / "target/release"
    compiler = tools / "selcc"
    common = [
        "-proc",
        "ADSP-21569",
        "-char-size-8",
        "-I",
        selache / "libsel/include",
        "-I",
        c.parent,
        *FLAGS,
        "-DCC_ASM",
        "-DCC_SOURCE_ONLY",
    ]
    logs = []
    logs.append(
        command([compiler, *common, "-S", c / "dt2gen.c", "-o", output / "release.s"])
    )
    logs.append(
        command(
            [
                "clang",
                "--target=i386-none-elf",
                "-ffreestanding",
                "-fsyntax-only",
                "-DGEN_LAYOUT_CHECK",
                "-I",
                selache / "libsel/include",
                "-I",
                c.parent,
                *FLAGS,
                "-DCC_ASM",
                "-DCC_SOURCE_ONLY",
                c / "dt2gen.c",
            ]
        )
    )
    logs.append(
        command(
            [
                sys.executable,
                HERE / "renderer" / "tools/cold_split.py",
                output / "release.s",
                output / "split.s",
            ],
            env=dict(os.environ, WSOLA="1", BLEND_ZERO="1"),
        )
    )
    logs.append(
        command(
            [
                compiler,
                "-proc",
                "ADSP-21569",
                "-char-size-8",
                "-S",
                "-I",
                selache / "libsel/include",
                "-DRT_NO_TANF",
                "-DRT_MEMSET_WORDS",
                c / "rt.c",
                "-o",
                output / "rt.s",
            ]
        )
    )
    logs.append(
        command(
            [
                sys.executable,
                HERE / "renderer" / "tools/labelcheck.py",
                c / "render.asm",
                c / "dt2entry.asm",
                c / "feed.asm",
            ]
        )
    )
    for name, path, flags in [
        ("release", output / "split.s", []),
        ("rt", output / "rt.s", []),
        ("render", c / "render.asm", [*FLAGS, "-DGEN_NO_DIAG"]),
        ("entry", c / "dt2entry.asm", [*FLAGS, "-DGEN_NO_DIAG"]),
        ("feed", c / "feed.asm", FLAGS),
    ]:
        widened = output / (name + "-wide.s")
        widened.write_text(widen_adds(path.read_text()))
        path = widened
        logs.append(
            command(
                [
                    tools / "selas",
                    "-proc",
                    "ADSP-21569",
                    *flags,
                    "-o",
                    output / (name + ".doj"),
                    path,
                ]
            )
        )
    logs.append(
        command(
            [
                tools / "seld",
                "-proc",
                "ADSP-21569",
                "-T",
                c / "l1l2.ldf",
                "-o",
                output / "author.dxe",
                *[
                    output / (s + ".doj")
                    for s in ["release", "rt", "render", "entry", "feed"]
                ],
            ]
        )
    )
    (output / "compile.log").write_text("\n".join(logs))
    listings = {}
    for section in ["code", "cold"]:
        listing = command([tools / "seldump", "-ns", section, output / "author.dxe"])
        require(
            compare_listing(listing).all_extents_agree,
            "Author instruction extent disagreement",
        )
        listings[section] = listing
    listing = "\n".join(listings.values())
    (output / "listing.txt").write_text(listing)
    symbols = {
        n: int(pc, 16)
        for n, pc in re.findall(r"(?m)^([\w.]+):\n\s+([0-9a-f]+)", listing)
    }
    hot = swap_parcels(find_elf_section(output / "author.dxe", "code"))
    cold = swap_parcels(find_elf_section(output / "author.dxe", "cold"))
    elf = (output / "author.dxe").read_bytes()
    phoff = struct.unpack_from("<I", elf, 0x1C)[0]
    entsize, count = struct.unpack_from("<HH", elf, 0x2A)
    segments = [
        struct.unpack_from("<8I", elf, phoff + i * entsize) for i in range(count)
    ]
    loaded = [s for s in segments if s[0] == 1 and s[5]]
    require(
        len(loaded) == 2
        and all(
            s[2] in (HOT_BASE // 2, 0xBD0000 + (COLD_BASE - 0x200A0000) // 2)
            and s[4] == s[5]
            for s in loaded
        ),
        "Unexpected author ELF segment",
    )
    require(len(hot) <= 0x2DE9B0 - HOT_BASE, "Hot code overlaps author scratch")
    require(len(cold) <= COLD_END - COLD_BASE, "Cold code overflow")
    require(symbols["cc_dt2_entry."] == 0x16ED76, "STRETCH entry drift")
    body = struct.pack(">4sIII", b"CAPI", 1, len(hot), len(cold)) + hot + cold
    require(
        hashlib.sha256(body).hexdigest() == BODY_SHA, "Unexpected Capicola renderer"
    )
    return body
