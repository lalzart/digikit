"""Execute the unchanged OS1.16 packed-source accessor on saved DSP replies."""

import argparse
import hashlib
import json
import struct
from pathlib import Path

import unicorn as u
from unicorn import m68k_const as k

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("output", type=Path)
parser.add_argument("--lab", type=Path, required=True)
a = parser.parse_args()
out = a.output.resolve()
main = (a.lab / ".local/fixture/sections/section_3_MAIN_OS.bin").read_bytes()
assert (
    hashlib.sha256(main).hexdigest()
    == "57bb4dfa8df07d846adc72fdb4fb0d3cd3c5680c524bf498338460207e008e7d"
)
cpu = u.Uc(u.UC_ARCH_M68K, u.UC_MODE_BIG_ENDIAN)
cpu.ctl_set_cpu_model(k.UC_CPU_M68K_CFV4E)
for at, n in [(0x4002D000, 4096), (0x80004000, 8192), (0x200000, 65536)]:
    cpu.mem_map(at, n)
cpu.mem_write(0x4002D000, main[0x4002D000 - 0x40000400 : 0x4002E000 - 0x40000400])


def call(source, row):
    stack = 0x20E000
    stop = 0x20FF00
    cpu.mem_write(stack, struct.pack(">III", stop, source, row))
    cpu.reg_write(k.UC_M68K_REG_SR, 0x2000)
    cpu.reg_write(k.UC_M68K_REG_A7, stack)
    cpu.emu_start(0x4002D36C, stop, count=100)
    assert cpu.reg_read(k.UC_M68K_REG_PC) == stop
    return cpu.reg_read(k.UC_M68K_REG_D0)


values = {}
for mode in ["old96", "new96", "old17-7flow-96"]:
    cpu.mem_write(0x8000488C, (out / mode / "7.reply").read_bytes())
    values[mode] = {
        source: [call(source, row) for row in range(32)] for source in range(14, 42)
    }
changed = [
    source
    for source in range(14, 42)
    if values["old96"][source] != values["new96"][source]
]
report = {
    "status": "passed",
    "CPU_entry": "0x4002d36c",
    "block": 7,
    "changed_selectors": changed,
    "values": values,
    "scope": "Original CPU accessor only; no recorder capture, normalization or save job executed",
}
(out / "cpu-sources.json").write_text(json.dumps(report, indent=2))
print("Changed source selectors:", changed)
