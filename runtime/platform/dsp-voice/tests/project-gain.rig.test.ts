// Research-only replacement of the per-lane gain search. Each 8 KiB extent
// page records its owner's 16-bit row, with zero reserved. Rows [1,1024]
// can hold project takes. Here 32 more rows model temporary / retiring
// allocations, including the four BUFs. The test seeds addresses and owner
// metadata, and leaves allocation, DSP publication and reclamation to a
// separate integration step. No stock firmware, PCM or timing is tested.
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { expect, test } from 'vitest';
import { CODE_BASE, RawRig, ROOT, sharcIncludeDirs, applyConditionals } from '@digi/sharc-rig-kit';

const dir = path.join(ROOT, 'runtime/platform/dsp-voice');
const stop = 0xb9f100;
const stub = `
.SECTION/PM seg_pmco;
.GLOBAL _fw_render_next;
_fw_render_next:
    I12 = DM(-1,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
`;

test('a bounded gain lookup matches both channels and preserves unrelated stereo voices', async () => {
  // Exercise the production lookup with the original larger research budget.
  const text = applyConditionals(readFileSync(path.join(dir, 'src/dsp/dsp-voice.s'), 'utf8'), ['SB_PROJECT_CAPACITY'])
    .replace('.PKDATA _dv_buf_planes, 768;', '.PKDATA _dv_buf_planes, 12672;')
    .replace('R1 = 64; COMPU(R2,R1);', 'R1 = 1056; COMPU(R2,R1);');
  const rig = await RawRig.open({
    objects: [
      { text, includes: sharcIncludeDirs(dir), base: CODE_BASE },
      { text: stub, base: stop + 64 },
    ],
    externs: { _fw_unpack: stop + 2, _fw_frame: 0x200a6000, _dl_slots: 0x200a7000 },
    dataBase: 0x20080000,
    returnSw: stop,
  });
  const stack = 0x20078000,
    record = 0x20050000,
    output = 0x20052000;
  const pool = 0x8422b9e8,
    pages = 0x18800000 / 8192;
  const words = new Uint32Array(pages / 2);
  const setOwner = (page: number, id: number) => {
    const i = page >>> 1,
      shift = (page & 1) * 16;
    words[i] = (words[i]! & ~(0xffff << shift)) | (id << shift);
    rig.poke(rig.data._dv_owner / 4 + i, words[i]!);
  };
  const seed = (id: number, page: number, count: number, gain: number) => {
    const l = pool + page * 8192,
      r = l + count * 4096;
    const pos = rig.data._dv_buf_planes / 4 + (id - 1) * 3;
    rig.poke(pos, l);
    rig.poke(pos + 1, r);
    rig.poke(pos + 2, gain);
    for (let i = 0; i < count; i++) setOwner(page + i, id);
    return [l, r];
  };
  const verify = async (address: number, expected: number, lane: number) => {
    rig.poke(stack / 4 - 1, stop - 1);
    rig.poke(stack / 4, stack);
    rig.poke(record / 4, address);
    for (let i = 0; i < 32; i++) rig.poke(output / 4 + i, 0x3e800000);
    const r = await rig.call(
      '_dv_idle',
      {
        R4: record,
        R8: output,
        R12: 32,
        R14: 32 - lane,
        M5: 0,
        M6: 1,
        M7: -1,
        M14: 1,
        I6: stack,
        I7: stack - 8,
        MODE1: 0x10000,
      },
      { maxSteps: 1000, reads: [[output / 4, 32]] },
    );
    expect(r.final_pc).toBe(stop);
    expect(r.reads[0], address.toString(16)).toEqual(Array(32).fill(expected));
  };
  try {
    const half = 0x3f000000,
      dry = 0x3e800000,
      quarterGain = 0x3d800000;
    rig.poke(rig.data._dv_buf_active / 4, 1056);
    // First and last physical pages share both planes in one owner row.
    const spans = [
      seed(1, 0, 1, 0x40000000),
      seed(1024, pages - 1, 1, 0x40000000),
      seed(17, 2, 5, 0x40000000),
      seed(1056, 9, 4, 0x40000000),
    ];
    for (const [i, pair] of spans.entries()) {
      await verify(pair[0]!, half, i * 2);
      await verify(pair[1]!, half, i * 2 + 1);
    }
    // All 32 lanes, both halves of owner words, with distinct owner gains.
    for (let t = 0; t < 16; t++) {
      const pair = seed(700 + t, 100 + t, 1, t % 2 ? 0x3e800000 : 0x40000000);
      await verify(pair[0]!, t % 2 ? quarterGain : half, t * 2);
      await verify(pair[1]!, t % 2 ? quarterGain : half, t * 2 + 1);
    }
    // Same addresses during release, stale owner mapping, out-of-range ID,
    // unrelated well-aligned addresses, and a missing page all remain dry.
    for (const pointer of [pool - 4096, pool + 0x18800000, pool + 8192, pool + 3 * 8192, pool + 2 * 8192 + 4])
      await verify(pointer, dry, 0);
    for (const bad of [1024, 1057, 65535, 0]) {
      setOwner(9, bad);
      await verify(spans[3]![0]!, dry, 30);
    }
    await verify(spans[3]![1]!, half, 31);
  } finally {
    await rig.close();
  }
});
