// Feed the complete LP0 event hook through a fresh rig. The CF sample
// allocator and file parser are outside this boundary.
import { expect, test } from 'vitest';
import { CODE_BASE, RawRig } from '@digi/sharc-rig-kit';
import { dspSource } from './dsp-source.ts';

const stop = 0xb9f100;
const ext = {
  _lv_request_tag: 0x200a5000,
  _lv_pool_window: 0x84200000,
  _dv_buf_planes: 0x200a7000,
  _dv_buf_active: 0x200a7180,
  _dv_buf_trim: 0x200a71c0,
  _sb_master_buf: 0x200a7200,
  _lv_event_rearm: stop,
  _lv_event_next: stop + 2,
  _lv_block_next: stop + 4,
  _sb_converter: stop + 10,
  _ex_default: stop + 12,
  _ex_copy: stop + 14,
};
const key = 0x534b4434;
const id = (15 << 16) | 19;
const ok = 0x80000000;
const fail = 0xc0000000;
const start = 8192;
const extent = 16384;
const frames = 1535;
const left = ext._lv_pool_window + start + 32;
const right = left + extent / 2;

// Both signs, nonsymmetric channels, big magnitude only at the very end.
const pcm = Array.from({length: frames}, (_, i) => {
  const l = i === frames - 1 ? -32768 : (i * 41) % 38003 - 19001;
  const r = 19001 - ((i * 119) % 39001);
  return ((l << 16) | (r & 0xffff)) >>> 0;
});

test('restore accepts a fresh boot, copies stereo once and publishes only after commit', async () => {
  const text = dspSource('hooks.s');
  const rig = await RawRig.open({
    objects: [{ text, base: CODE_BASE }],
    externs: { ...ext, _lv_rb_emit: stop + 6, _lv_rb_latch: stop + 8 },
    returnSw: stop,
  });
  const d = rig.data;
  const pin = d._sb_pins + 15 * 32;
  function put(addr: number, words: number[]) {
    words.forEach((value, index) => {
      const base = addr >= ext._lv_pool_window ? addr + index * 4 : addr / 4 + index;
      rig.poke(base, value >>> 0);
    });
  }
  let serial = 0;
  async function send(pos: number, size: number, modify: Record<number,number> = {}) {
    ++serial;
    const page = [3, id, start + 1024, extent, frames, pos, size, serial, ~serial, key];
    for (const [k,v] of Object.entries(modify)) page[Number(k)] = v;
    put(ext._lv_request_tag, [key, ...page, ...pcm.slice(pos, pos + Math.min(512, size))]);
    const r = await rig.call('_lv_lp0_event', {}, {
      maxSteps: 14000,
      reads: [[d._sb_pinned/4, 2], [pin/4, 8], [d._sb_restore/4, 9]],
    });
    expect(r.halt).toBe('breakpoint');
    expect(r.final_pc).toBe(stop);
    return { ack: r.reads[0], pin: r.reads[1], progress: r.reads[2] };
  }
  try {
    put(ext._dv_buf_planes, Array(96).fill(0));
    put(ext._dv_buf_active, [0]);
    put(left - 32, Array(800).fill(0x55555555));
    put(right - 32, Array(800).fill(0x55555555));
    // Malformed first pages must leave both the private arena and pin idle.
    const bad = async (pos: number, size: number, fields: Record<number, number> = {}) => {
      const attempt = await send(pos, size, fields);
      expect(attempt.ack).toEqual([serial, (fail | (fields[1] ?? id)) >>> 0]);
    };
    for (const [index, value] of [
      [0, 0], [1, 16 << 16 | 19], [1, 15 << 16], [1, 0xffff], [2, 0],
      [2, start + 1025], [2, 0xffffe400], [3, 0], [3, 0x18800000],
      [4, 140], [4, 1440001], [4, extent / 4],
    ]) await bad(0, 512, {[index]: value});
    await bad(0, 0);
    await bad(0, 513);
    await bad(0, 511);
    await bad(2, 512);
    put(d._sb_state, [18, 3, 2]); // recorder busy
    await bad(0, 512);
    put(d._sb_state, [19, 3, 3]); // token already observed
    await bad(0, 512);
    put(d._sb_state, [0, 0, 0]);
    // A retiring voice can still own the final gain row even before F16
    // is published. The overlap check must cover that last address.
    const lastVoice = ext._dv_buf_planes + 31 * 12;
    put(lastVoice, [left, right, 0x3f800000]);
    await bad(0, 512);
    put(lastVoice, [0, 0, 0]);
    // Fill every earlier gain row with addresses outside the requested
    // extent. Only the last of 32 entries is available at commit.
    const occupied = Array.from({ length: 31 }, (_, i) => {
      const offset = (i + 3) * extent;
      return [left + offset, right + offset, 0x3f800000];
    }).flat();
    put(ext._dv_buf_planes, occupied);
    put(ext._dv_buf_active, [31]);
    expect(await rig.peek(left)).toEqual([0x55555555]);
    expect(await rig.peek(right)).toEqual([0x55555555]);
    const first = await send(0, 512);
    expect(first.ack).toEqual([serial, (ok | id) >>> 0]);
    expect(first.pin).toEqual(Array(8).fill(0));
    expect(first.progress[6]).toBe(512);
    // Preserve the earlier acknowledgement when the transport repeats an
    // old page or the serial fence is torn. A different page may not move
    // the destination or skip a chunk while the first take is in flight.
    expect((await send(512, 512, {7: serial, 8: ~serial})).ack).toEqual(first.ack);
    expect((await send(512, 512, {8: 42})).ack).toEqual(first.ack);
    expect((await send(512, 512, {9: 42})).ack).toEqual(first.ack);
    await bad(512, 0);
    await bad(0, 512);
    await bad(514, 512);
    await bad(512, 512, {0: 4});
    await bad(512, 512, {1: id + 1});
    await bad(512, 512, {2: 1024});
    await bad(512, 512, {3: 8192});
    await bad(512, 512, {4: frames + 1});
    await bad(512, 0xffffffff, {1: id + 1});
    expect(await rig.peek(left + 1024)).toEqual([0x55555555]);
    expect((await send(512, 512)).ack).toEqual([serial, (ok | id) >>> 0]);
    expect((await send(1024, frames-1024)).ack).toEqual([serial, (ok | id) >>> 0]);
    // Compare all 6,140 bytes including the odd final frame. The two
    // physical channels have separate leading and trailing guard regions.
    for (const [channel, plane] of [left, right].entries()) {
      const data = Buffer.alloc(2 * (frames + 1));
      pcm.forEach((sample, i) => data.writeUInt16LE((channel ? sample : sample >>> 16) & 65535, i * 2));
      const expected = [
        ...Array(8).fill(0),
        ...Array.from({length: data.length / 4}, (_, j) => data.readUInt32LE(4 * j)),
        ...Array(4).fill(0),
        0x55555555,
      ];
      const actual = (await rig.peekMany(expected.map((_, j) => [plane - 32 + j * 4, 1]))).flat();
      expect(actual).toEqual(expected);
    }
    expect(await rig.peek(pin / 4, 8)).toEqual(Array(8).fill(0));
    expect(await rig.peek(ext._dv_buf_active / 4)).toEqual([31]);
    const result = await send(frames, 0);
    expect(result.ack).toEqual([serial, (ok | id) >>> 0]);
    expect(result.pin).toEqual([left, right, frames, 48000, 1, start+32, start+32+extent/2, 19]);
    expect(result.progress[7]).toBe(32768);
    expect(await rig.peek(d._sb_state / 4 + 1)).toEqual([3]);
    expect(await rig.peek(d._ex_live / 4, 32)).toEqual(Array(32).fill(0));
    expect(await rig.peek(ext._dv_buf_active / 4)).toEqual([32]);
    expect(await rig.peek(ext._dv_buf_planes / 4, occupied.length)).toEqual(occupied);
    const voice = await rig.peek(lastVoice / 4, 3);
    expect(voice.slice(0, 2)).toEqual([left, right]);
    const f32 = (bits: number) => new Float32Array(new Uint32Array([bits]).buffer)[0];
    expect(f32(voice[2]!)).toBeCloseTo(f32(0x48a6ca3d) / 32768, 5);
    await bad(0, 512); // never replace the published destination
    await bad(0, 512, {1: 20}); // never reuse its memory for another pin

    // A bad file hash requests abort with the exact transfer identity.
    // Delayed pages must not restart that transfer. A new token still works.
    const next = {1: 20, 2: 1024 + start + extent, 4: 142};
    await bad(0, 142, {...next, 0: 4});
    expect((await send(0, 142, next)).ack).toEqual([serial, (ok | 20) >>> 0]);
    expect((await send(142, 0xffffffff, next)).ack).toEqual([serial, (ok | 20) >>> 0]);
    await bad(0, 142, next);
    await bad(142, 0, next);
    expect(await rig.peek(d._sb_pins / 4, 8)).toEqual(Array(8).fill(0));
    expect(await rig.peek(ext._dv_buf_active / 4)).toEqual([32]);
    // Retiring the earlier voices leaves a hole before the high entry.
    put(ext._dv_buf_planes, Array(occupied.length).fill(0));
    put(ext._dv_buf_active, [1]);
    next[1] = 21;
    expect((await send(0, 142, next)).ack).toEqual([serial, (ok | 21) >>> 0]);
    expect((await send(142, 0, next)).ack).toEqual([serial, (ok | 21) >>> 0]);
    expect(await rig.peek(ext._dv_buf_active / 4)).toEqual([2]);
    expect(await rig.peek(pin / 4, 8)).toEqual(result.pin);
  } finally {
    await rig.close();
  }
});

test.each([17, 31, 32])('project holds %i restored takes independently of ordinary pins', async (count) => {
  const pool = 0x8422b9c8;
  const reply = 0x200a8000;
  const stack = 0x20078000;
  const ring = 0x20050000;
  const rig = await RawRig.open({
    objects: ['hooks.s', 'readback.s'].map((name, i) => ({
      text: dspSource(name, ['SB_PROJECT_RESIDENCY']),
      base: CODE_BASE + i * 0x6000,
    })),
    externs: {
      ...ext,
      _lv_pool_window: pool,
      _lv_slot_table: 0x200a4000,
      _lv_reply_a: reply,
      _lv_reply_b: reply + 0x1000,
      _lv_block_next: stop,
    },
    returnSw: stop,
    breaks: [ext._ex_copy, ext._ex_default],
  });
  const d = rig.data;
  const length = 142;
  const offset = (i: number) => 8192 * (i + 1);
  const row = (i: number) => d._sb_pins + 32 * i;
  const put = (addr: number, words: number[]) => words.forEach((v, j) => rig.poke(addr / 4 + j, v >>> 0));
  let serial = 0;
  async function send(i: number, commit: boolean, status = ok, token = 31 + i, index = 16 + i) {
    const identity = (index << 16) | token;
    const size = commit ? 0 : length;
    const sample = ((i + 1) << 16) | (0xffff - i);
    ++serial;
    put(ext._lv_request_tag, [
      key,
      3,
      identity,
      offset(i) + 1024,
      8192,
      length,
      commit ? length : 0,
      size,
      serial,
      ~serial,
      key,
      ...Array(size).fill(sample),
    ]);
    const r = await rig.call('_lv_lp0_event', {}, { maxSteps: 14000, reads: [[d._sb_pinned / 4, 2]] });
    expect(r.final_pc).toBe(stop);
    expect(r.reads[0]).toEqual([serial, (status | identity) >>> 0]);
  }
  async function lookup(i: number, published: boolean) {
    const r = await rig.call('_ex_private', { R4: 0x405 + i, M5: 0 }, { maxSteps: 32, readRegs: ['I4'] });
    expect(r.final_pc).toBe(published ? ext._ex_copy : ext._ex_default);
    if (published) expect(r.regs.I4).toBe(row(i));
  }
  async function frame(packet: number[]) {
    put(ring + 0xaa4, packet);
    const r = await rig.call(
      '_dl_tail_chain',
      { I4: reply, I6: stack, I7: stack, MODE1: 0x10000 },
      {
        maxSteps: 8000,
        reads: [[d._sb_state / 4, 4]],
      },
    );
    expect(r.final_pc).toBe(stop);
    return r.reads[0];
  }
  try {
    put(ext._dv_buf_planes, Array(96).fill(0));
    put(ext._dv_buf_active, [0]);
    put(stack - 12, [ring]);
    // Reject both ends of the ordinary range and out-of-range bits before any write.
    for (const index of [0, 15, 48, 0x110]) await send(0, false, fail, 30, index);
    for (let i = 0; i < count; ++i) {
      await send(i, false);
      await lookup(16 + i, false);
      await send(i, true);
    }
    await send(count - 1, false, fail, 80); // immutable, even with a new token
    await lookup(48, false); // 0x435 must not index the adjacent, nonzero ACK.
    expect(await rig.peek(row(0) / 4, 16 * 8)).toEqual(Array(128).fill(0));
    expect(await rig.peek(ext._dv_buf_active / 4)).toEqual([count]);

    if (count < 32) {
      // Run a real short MAIN capture into BUF1 with a trim packet covering
      // its second audio block. Only the matching token/epoch may advance it.
      const token = 70;
      const l = offset(count) + 32,
        r = l + 4096;
      const capture = [0x53410000 | token, 3, l, r, length, 0];
      const trim = (take: number, epoch: number) => [
        0x53460000 | take,
        0x04030201,
        0x08070605,
        0x0c0b0a09,
        0x100f0e0d,
        epoch,
      ];
      put(0x25f180, Array(32).fill(0x3e800000));
      put(0x25f200, Array(32).fill(0xbe800000));
      for (let i = 0; i < 27; ++i) await frame(capture);
      expect(await frame(capture)).toEqual([token, 3, 2, 32]);
      for (const invalid of [trim(0, 0), trim(token + 1, 3), trim(token, 4)])
        expect(await frame(invalid)).toEqual([token, 3, 2, 32]);
      // Mark the shared trim and recording block with a different stereo level.
      put(0x25f180, Array(32).fill(0x3f000000));
      put(0x25f200, Array(32).fill(0xbf000000));
      expect(await frame(trim(token, 3))).toEqual([token, 3, 2, 64]);
      put(0x25f180, Array(32).fill(0x3e800000));
      put(0x25f200, Array(32).fill(0xbe800000));
      expect(await rig.peek(ext._dv_buf_trim / 4, 16)).toEqual(Array.from({ length: 16 }, (_, i) => i + 1));
      for (const n of [96, 128]) expect(await frame(capture)).toEqual([token, 3, 2, n]);
      expect(await frame(capture)).toEqual([token, 3, 3, length]);
      expect(await frame(trim(token, 3))).toEqual([token, 3, 3, length]);
      const header = [pool + l, pool + r, length, 48000, 1, l, r, token];
      expect(await rig.peek(d._ex_live / 4, 8)).toEqual(header);
      expect(await rig.peek(ext._dv_buf_active / 4)).toEqual([count + 1]);
      expect(await rig.peek(ext._dv_buf_planes / 4 + count * 3, 2)).toEqual([pool + l, pool + r]);
      for (const [plane, normal, marked] of [
        [l, 0x20002000, 0x40004000],
        [r, 0xe000e000, 0xc000c000],
      ] as const) {
        const words = Array.from({ length: length / 2 }, (_, i): [number, number] => [pool + plane + 4 * i, 1]);
        const expected = words.map((_, i) => (i >= 16 && i < 32 ? marked : normal));
        expect((await rig.peekMany(words)).flat()).toEqual(expected);
      }
      for (const i of [0, 15]) {
        await frame([0x53440000 | token, 3, l, r, length, i << 8]);
        expect(await rig.peek(d._sb_pinned / 4, 2)).toEqual([3, (i << 24) | token]);
        expect(await rig.peek(row(i) / 4, 8)).toEqual(header);
        await lookup(i, true);
      }
      // A PIN targeting an empty high row must not leak out of F1..F16.
      if (count === 17) {
        await frame([0x53440000 | token, 3, l, r, length, 47 << 8]);
        await lookup(47, false);
      }
      // Even a correctly named restored token cannot be released via UNPIN.
      await frame([0x53470000 | 31, 3, offset(0) + 32, offset(0) + 4128, length, 16 << 8]);
      await frame([0x53450000 | 31, 3, 20, length, 1, 0]);
      expect(await rig.peek(d._sb_cue_ack / 4)).toEqual([0x80000001]);
    }
    for (const last of [15, 16, 15]) {
      for (let track = 0; track < 15; ++track) await lookup(16 + track, true);
      await lookup(16 + last, true);
    }
    for (let i = 0; i < count; ++i) {
      const l = offset(i) + 32;
      const r = l + 4096;
      const a = pool + l,
        b = pool + r;
      await lookup(16 + i, true);
      expect(await rig.peek(row(16 + i) / 4, 8)).toEqual([a, b, length, 48000, 1, l, r, 31 + i]);
      expect(await rig.peek(ext._dv_buf_planes / 4 + i * 3, 2)).toEqual([a, b]);
      expect(await rig.peek(a)).toEqual([(i + 1) * 65537]);
      expect(await rig.peek(b)).toEqual([(0xffff - i) * 65537]);
    }
  } finally {
    await rig.close();
  }
});
