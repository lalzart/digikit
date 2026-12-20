"""Prepare the fixed OS 1.17 targets and BLAKE2s-256 page allowlist for the bridge."""

import hashlib
import struct
from pathlib import Path

IV = (
    0x6A09E667,
    0xBB67AE85,
    0x3C6EF372,
    0xA54FF53A,
    0x510E527F,
    0x9B05688C,
    0x1F83D9AB,
    0x5BE0CD19,
)
# RFC 7693 section 2.7, BLAKE2s uses the first ten permutations.
SIGMA = (
    (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15),
    (14, 10, 4, 8, 9, 15, 13, 6, 1, 12, 0, 2, 11, 7, 5, 3),
    (11, 8, 12, 0, 5, 2, 15, 13, 10, 14, 3, 6, 7, 1, 9, 4),
    (7, 9, 3, 1, 13, 12, 11, 14, 2, 6, 5, 10, 4, 0, 15, 8),
    (9, 0, 5, 7, 2, 4, 10, 15, 14, 1, 11, 12, 6, 8, 3, 13),
    (2, 12, 6, 10, 0, 11, 8, 3, 4, 13, 7, 5, 15, 14, 1, 9),
    (12, 5, 1, 15, 14, 13, 4, 10, 0, 7, 6, 3, 9, 2, 8, 11),
    (13, 11, 7, 14, 12, 1, 3, 9, 5, 0, 15, 4, 8, 6, 2, 10),
    (6, 15, 14, 9, 11, 3, 0, 8, 12, 2, 13, 7, 1, 4, 10, 5),
    (10, 2, 8, 4, 7, 6, 1, 5, 15, 11, 9, 14, 3, 12, 13, 0),
)
MIXES = (
    (0, 4, 8, 12),
    (1, 5, 9, 13),
    (2, 6, 10, 14),
    (3, 7, 11, 15),
    (0, 5, 10, 15),
    (1, 6, 11, 12),
    (2, 7, 8, 13),
    (3, 4, 9, 14),
)
BODY_SHA = "426d1f3e3ea86f38d24a18af1c22eef6a1413024191ce9ba41fa5f4442a17718"


def array(name, words):
    # Each .VAR below is one normal word in a single contiguous DM section.
    return "\n".join(
        f".VAR {name if i == 0 else f'{name}_{i}'} = {word:#x};"
        for i, word in enumerate(words)
    )


def dm(name, index):
    return f"DM({name} + {4 * index})"


def rotate(reg, count):
    return (
        f"R10 = LSHIFT {reg} BY -{count}; R11 = LSHIFT {reg} BY {32 - count}; "
        f"{reg} = R10 OR R11;"
    )


def message_word():
    # I2 traverses the sigma permutation, R15 is the current message block.
    return "R6 = DM(I2,M6); R6 = R15 + R6; I3 = R6; R6 = DM(0,I3);"


def mix(a, b, c, d):
    # The four working registers hold v[a,b,c,d]. SHA-like integer operations
    # are scalar and wrap at 32 bits under the mode saved by the caller.
    return "\n".join(
        [
            f"R0 = {dm('_capi_v', a)}; R3 = {dm('_capi_v', b)};",
            f"R4 = {dm('_capi_v', c)}; R5 = {dm('_capi_v', d)};",
            message_word(),
            "R0 = R0 + R3; R0 = R0 + R6; R5 = R5 XOR R0;",
            rotate("R5", 16),
            "R4 = R4 + R5; R3 = R3 XOR R4;",
            rotate("R3", 12),
            message_word(),
            "R0 = R0 + R3; R0 = R0 + R6; R5 = R5 XOR R0;",
            rotate("R5", 8),
            "R4 = R4 + R5; R3 = R3 XOR R4;",
            rotate("R3", 7),
            f"{dm('_capi_v', a)} = R0; {dm('_capi_v', b)} = R3;",
            f"{dm('_capi_v', c)} = R4; {dm('_capi_v', d)} = R5;",
        ]
    )


def proof(sections):
    # Fixed 512-byte messages consist of exactly eight complete blocks. The
    # final-block flag is set for block 8, with total byte count 512.
    code = [".SECTION/PM seg_pmco;", "_capi_hash_page:"]
    for i, word in enumerate(IV):
        code.append(
            f"R0 = {(word ^ (0x01010020 if i == 0 else 0)):#x}; {dm('_capi_h', i)} = R0;"
        )
    code.extend(
        ["R13 = 0; R15 = DM(_capi_data);", "_capi_block:", "R0 = 64; R13 = R13 + R0;"]
    )
    for i, word in enumerate(IV):
        code.append(f"R0 = {dm('_capi_h', i)}; {dm('_capi_v', i)} = R0;")
        code.append(f"R0 = {word:#x};")
        if i == 4:
            code.append("R0 = R0 XOR R13;")
        if i == 6:
            code.append(
                "R3 = 512; COMP(R13,R3); IF NE JUMP _capi_block_flags;"
                " R3 = -1; R0 = R0 XOR R3;\n_capi_block_flags:"
            )
        code.append(f"{dm('_capi_v', i + 8)} = R0;")
    code.extend(["I2 = _capi_sigma; R12 = 10;", "_capi_round:"])
    code.extend(mix(*indices) for indices in MIXES)
    code.append("R12 = R12 - 1; IF NE JUMP _capi_round;")
    for i in range(8):
        code.append(
            f"R0 = {dm('_capi_h', i)}; R3 = {dm('_capi_v', i)}; R0 = R0 XOR R3;"
            f" R3 = {dm('_capi_v', i + 8)}; R0 = R0 XOR R3; {dm('_capi_h', i)} = R0;"
        )
    code.extend(
        [
            "R0 = 64; R15 = R15 + R0; R0 = 512; COMP(R13,R0); IF NE JUMP _capi_block;",
            "R3 = DM(_capi_next); R3 = LSHIFT R3 BY 5; R0 = _capi_hashes; R3 = R3 + R0; I2 = R3;",
            "I3 = _capi_h; R12 = 8;",
            "_capi_compare:",
            "R0 = DM(I3,M6); R3 = DM(I2,M6); COMP(R0,R3); IF NE JUMP _capi_bad;",
            "R12 = R12 - 1; IF NE JUMP _capi_compare; JUMP _capi_verified;",
            ".SECTION/DM seg_dmda;",
            array("_capi_h", [0] * 8),
            array("_capi_v", [0] * 16),
            array("_capi_sigma", [4 * i for row in SIGMA for i in row]),
        ]
    )
    hashes = []
    for section in sections:
        for at in range(0, len(section), 512):
            page = section[at : at + 512].ljust(512, b"\0")
            hashes.extend(struct.unpack("<8I", hashlib.blake2s(page).digest()))
    code.append(array("_capi_hashes", hashes))
    return "\n".join(code) + "\n"


def prepare_bridge(dest: Path, renderer_body: Path, plan: dict):
    image = renderer_body.read_bytes()
    if hashlib.sha256(image).hexdigest() != BODY_SHA:
        raise ValueError("The DSP allowlist requires the pinned Capicola release body")
    if struct.unpack_from(">4sIII", image) != (b"CAPI", 1, 26870, 33234):
        raise ValueError("Unexpected Capicola release body geometry")
    syms = plan["symbols"]
    names = ("cdone", "stw", "range")
    targets = "".join(
        f"#define CAPI_{s.upper()} {syms[f'core/dsp-link@0.1.0:_dl_{s}'] - (1 << 24)}\n"
        for s in names
    )
    (dest / "src" / "dsp" / "bridge-targets.inc").write_text(targets)
    (dest / "src" / "dsp" / "page-proof.inc").write_text(
        proof([image[16 : 16 + 26870], image[16 + 26870 :]])
    )
