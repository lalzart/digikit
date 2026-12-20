// The stock stub returns a prepared 32-frame block. Exercise both stereo
// halves of a high generation and a similarly aligned unrelated address.
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { expect, test } from 'vitest';
import { CODE_BASE, RawRig, ROOT, sharcIncludeDirs, applyConditionals } from '@digi/sharc-rig-kit';

const dir = path.join(ROOT, 'runtime/platform/dsp-voice');
const stop = 0xb9f100;
const stretch = readFileSync(path.join(ROOT, 'runtime/platform/live-samples/src/dsp/stretch-gain.inc'), 'utf8');
const stub = `
.SECTION/PM seg_pmco;
.GLOBAL _fw_render_next;
.GLOBAL _test_stretch;
_test_stretch:
${stretch}
    // Only the alternate renderer writes the first frame. This detects
    // falling through to the ordinary renderer or applying gain twice.
    I4 = R8;
    R0 = 0x3e000000;
    DM(I4,M5) = R0;
_fw_render_next:
    I12 = DM(-1,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
`;

test.each(['_dv_idle', '_test_stretch'])('%s applies the private gain only to the matching stereo planes', async (entry) => {
  const text = applyConditionals(readFileSync(path.join(dir, 'src/dsp/dsp-voice.s'), 'utf8'));
  const rig = await RawRig.open({
    objects: [
      { text, includes: sharcIncludeDirs(dir), base: CODE_BASE },
      { text: stub, base: stop + 64 },
    ],
    externs: { _fw_unpack: stop + 2, _fw_frame: 0x200a6000, _dl_slots: 0x200a7000 },
    returnSw: stop,
  });
  const stack = 0x20078000,
    record = 0x20050000,
    output = 0x20052000;
  const left = 0x8422b9e8,
    right = left + 8192;
  const last = rig.data._dv_buf_planes / 4 + 31 * 3;
  try {
    rig.poke(last, left);
    rig.poke(last + 1, right);
    rig.poke(last + 2, 0x40000000); // 2x
    rig.poke(rig.data._dv_buf_active / 4, 1);
    if (entry === '_test_stretch') rig.poke(rig.data._dv_buf_trim / 4 + 15, 64); // 75%
    for (const [voice, address] of [left, right, right + 8192].entries()) {
      // Entry follows CJUMP: the saved caller frame and return PC occupy two words.
      rig.poke(stack / 4 - 1, stop - 1);
      rig.poke(stack / 4, stack);
      rig.poke(record / 4, address);
      for (let i = 0; i < 32; i++) rig.poke(output / 4 + i, 0x3e800000); // 0.25
      const result = await rig.call(
        entry,
        {
          R4: record,
          R8: output,
          R12: 32,
          R14: 2 - (voice % 2),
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
      expect(result.final_pc).toBe(stop);
      const adjusted = entry === '_test_stretch' ? 0x3ec00000 : 0x3f000000;
      const expected = Array(32).fill(voice < 2 ? adjusted : 0x3e800000);
      if (entry === '_test_stretch') expected[0] = voice < 2 ? 0x3e400000 : 0x3e000000;
      expect(result.reads[0]).toEqual(expected);
    }
  } finally {
    await rig.close();
  }
});
