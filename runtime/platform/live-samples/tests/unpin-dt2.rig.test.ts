// Exercise the frame decoder and descriptor writes. Stub only the reply
// emitter, which runs before the frame command and reads the preceding ACK.
import { expect, test } from 'vitest';
import { CODE_BASE, RawRig } from '@digi/sharc-rig-kit';
import { dspSource } from './dsp-source.ts';

const stop = 0xb9f100;
const ext = {
  _lv_request_tag: 0x200a5000,
  _lv_pool_window: 0x8422b9c8,
  _dv_buf_planes: 0x200a7000,
  _dv_buf_active: 0x200a7180,
  _dv_buf_trim: 0x200a71c0,
  _sb_master_buf: 0x200a7200,
  _lv_block_next: stop,
  _lv_event_next: stop + 2,
  _lv_event_rearm: stop + 4,
  _lv_rb_latch: stop + 8,
  _sb_converter: stop + 10,
  _ex_default: stop + 12,
  _ex_copy: stop + 14,
};
const stub = `
.SECTION/PM seg_pmco;
.GLOBAL _lv_rb_emit;
_lv_rb_emit:
    I12=DM(M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
`;
const stack = 0x20078000;
const ring = 0x20050000;
const epoch = 3;
const left = 8192 + 32;
const right = left + 8192;
const frames = 1535;
const tag = (15 << 8) | 2;
const pin = 0x53440000;
const unpin = 0x53470000;
const blank = Array(8).fill(0);
const header = (token: number, l = left, r = right, n = frames) => [
  ext._lv_pool_window + l,
  ext._lv_pool_window + r,
  n,
  48000,
  1,
  l,
  r,
  token,
];

test('unpin drops only an exact obsolete take and cannot release a reused pin', async () => {
  const text = dspSource('hooks.s');
  const rig = await RawRig.open({
    objects: [
      { text, base: CODE_BASE },
      { text: stub, base: stop + 64 },
    ],
    externs: ext,
    returnSw: stop,
    breaks: [ext._ex_copy, ext._ex_default],
  });
  const d = rig.data;
  const row = d._sb_pins + 15 * 32;
  const live = d._ex_live + 2 * 32;
  function put(addr: number, words: number[]) {
    words.forEach((value, i) => rig.poke(addr / 4 + i, value >>> 0));
  }
  async function send(
    cmd: number,
    token: number,
    reply: number,
    expected: number[],
    fields: Record<number, number> = {},
  ) {
    const packet = [cmd | token, epoch, left, right, frames, tag];
    for (const [i, value] of Object.entries(fields)) packet[Number(i)] = value;
    put(ring + 0xaa4, packet);
    const result = await rig.call(
      '_dl_tail_chain',
      { I6: stack, I7: stack, MODE1: 0x10000 },
      {
        maxSteps: 1000,
        reads: [
          [d._sb_pinned / 4, 2],
          [row / 4, 8],
          [(row - 32) / 4, 8],
          [ext._dv_buf_planes / 4, 3],
        ],
      },
    );
    expect(result.halt).toBe('breakpoint');
    expect(result.final_pc).toBe(stop);
    expect(result.reads).toEqual([[epoch, reply], expected, header(12), voice]);
  }
  const voice = [...header(19).slice(0, 2), 0x3f800000];
  const old = (tag << 16) | 19;
  const released = 0x40000000 | old;
  const fresh = (tag << 16) | 20;
  try {
    put(stack - 12, [ring]);
    put(ext._dv_buf_planes, voice);
    put(d._sb_state, [19, epoch, 3]);
    put(row - 32, header(12));
    put(live, header(19));
    await send(pin, 19, old, header(19));
    // Frozen voice lookup reaches F16. No alias to F8 or the ACK words.
    const resolve = (id: number) => rig.call('_ex_private', { R4: id, M5: 0 }, { maxSteps: 32, readRegs: ['I4'] });
    const upper = await resolve(0x414);
    expect(upper.final_pc).toBe(ext._ex_copy);
    expect(upper.regs.I4).toBe(row);
    expect((await resolve(0x415)).final_pc).toBe(ext._ex_default);
    expect((await resolve(0x40c)).final_pc).toBe(ext._ex_default);
    // Direct audition uses a zero-based combined BUF/F index. Stage one
    // stereo block from F16 and reject the immediately following index.
    for (let i = 0; i < 16; ++i) {
      rig.poke(ext._lv_pool_window + left + i * 4, 0x40004000);
      rig.poke(ext._lv_pool_window + right + i * 4, 0xc000c000);
    }
    const cue = async (source: number, id: number) => {
      put(ring + 0xaa4, [0x53450000 | 19, epoch, source, frames, id, 0]);
      const stage = await rig.call(
        '_dl_tail_chain',
        { I6: stack, I7: stack, MODE1: 0x10000 },
        {
          maxSteps: 1400,
          reads: [
            [d._sb_cue_ready / 4, 1],
            [d._sb_cue_ack / 4, 1],
            [d._sb_cue_block / 4, 1],
            [d._sb_cue_block / 4 + 32, 1],
          ],
        },
      );
      expect(stage.final_pc).toBe(stop);
      return stage.reads.flat();
    };
    expect(await cue(19, 1)).toEqual([1, 0, 0x3f000000, 0xbf000000]);
    expect((await cue(20, 2))[1]).toBe(0x80000002);
    await send(unpin, 19, old, header(19)); // still live
    put(live, header(20));
    put(d._sb_state, [20, epoch, 3]);
    put(d._ex_live + 3 * 32, header(19)); // live in a different row
    await send(unpin, 19, old, header(19));
    put(d._ex_live + 3 * 32, blank);
    put(d._sb_state + 8, [2]);
    await send(unpin, 19, old, header(19));
    put(d._sb_state + 8, [3]);
    put(d._sb_restore + 4, [21]);
    await send(unpin, 19, old, header(19));
    put(d._sb_restore + 4, [0]);
    for (const [index, value] of [
      [0, unpin],
      [0, unpin | 0xffff],
      [0, unpin | 18],
      [1, 0],
      [1, 4],
      [2, left - 1],
      [2, 0xffffffff],
      [3, right + 4096],
      [4, frames + 1],
      [5, 0x1000],
      [5, 4],
    ])
      await send(unpin, 19, old, header(19), { [index]: value });
    // Even matching packet and descriptor fields cannot authorize malformed geometry.
    for (const [l, r, n] of [
      [left, right, 4096],
      [32, 0x18800000 + 32, frames],
      [left, right - 32, frames],
      [left - 32, right - 32, frames],
      [left, right, 140],
    ]) {
      const bad = header(19, l, r, n);
      put(row, bad);
      await send(unpin, 19, old, bad, { 2: l, 3: r, 4: n });
    }
    for (const index of [0, 1, 3, 4]) {
      const bad = header(19);
      bad[index] = 0;
      put(row, bad);
      await send(unpin, 19, old, bad);
    }
    put(row, header(19));
    await send(unpin, 19, released, blank);
    expect((await resolve(0x414)).final_pc).toBe(ext._ex_default);
    await send(unpin, 19, released, blank);
    await send(pin, 19, released, blank); // late PIN cannot resurrect it
    await send(pin, 20, fresh, header(20));
    put(live, blank);
    await send(unpin, 19, fresh, header(20)); // same offsets, new token
    await send(pin, 19, fresh, header(20));
    await send(unpin, 20, 0x40000000 | fresh, blank);

    // Distinct upper and lower rows stay independently addressable even
    // when all sixteen are resident at the same time.
    const all: number[] = [];
    put(row - 32, blank);
    for (let i = 0; i < 16; ++i) {
      const token = 21 + i;
      const l = left + i * 16384,
        r = right + i * 16384;
      const take = header(token, l, r);
      put(live, take);
      put(d._sb_state, [token, epoch, 3]);
      put(ring + 0xaa4, [pin | token, epoch, l, r, frames, (i << 8) | 2]);
      const result = await rig.call(
        '_dl_tail_chain',
        { I6: stack, I7: stack, MODE1: 0x10000 },
        { maxSteps: 1000, reads: [[d._sb_pinned / 4, 2]] },
      );
      expect(result.reads[0]).toEqual([epoch, (i << 24) | (2 << 16) | token]);
      expect((await resolve(0x405 + i)).regs.I4).toBe(d._sb_pins + i * 32);
      all.push(...take);
    }
    expect(await rig.peek(d._sb_pins / 4, all.length)).toEqual(all);
  } finally {
    await rig.close();
  }
});
