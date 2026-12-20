// Run the actual latch and reply code against the same odd-length stereo
// fixture as readback-host.c. The memory map here is private to the rig.
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { expect, test } from 'vitest';
import { CODE_BASE, RawRig, ROOT } from '@digi/sharc-rig-kit';
import { dspSource } from './dsp-source.ts';

const stop = 0xb9f100;
const stack = 0x200aaff0;
const ext = {
  _lv_rb_state: 0x200a0000,
  _lv_request_tag: 0x200a0100,
  _lv_slot_table: 0x200a0200,
  _sb_pins: 0x200a1000,
  _sb_state: 0x200a0400,
  _sb_cue_ack: 0x200a0440,
  _sb_pinned: 0x200a0450,
  _ex_wait: 0x200a0500,
  _ex_live: 0x200a0600,
  _ex_pin: 0x200a0700,
  _dv_buf_planes: 0x200a0800,
  _dv_buf_active: 0x200a0980,
  _lv_reply_a: 0x200a2000,
  _lv_reply_b: 0x200a3000,
  _lv_pool_window: 0x84200000,
};
const pin = ext._sb_pins + 15 * 32;
const left = 8192 + 32,
  right = left + 8192;
const frames = 1535;
const magic = 0x534b5231;
const token = 0x7ffb0001;
const frozen = (15 << 16) | 45;
const descriptor = [ext._lv_pool_window + left, ext._lv_pool_window + right, frames, 48000, 1, left, right, 45];
const replyOffset = Number(
  /#define DK_REPLY_RECORDER (\d+)/.exec(
    readFileSync(path.join(ROOT, 'sdk/dsp/contract/dk_dt2_reply.inc'), 'utf8'),
  )![1],
);

test.each([false, true])('pinned readback survives live replacement and drains (project=%s)', async (project) => {
  const text = dspSource('readback.s', project ? ['SB_PROJECT_RESIDENCY'] : []);
  const rig = await RawRig.open({
    objects: [{ text, base: CODE_BASE }],
    externs: ext,
    returnSw: stop,
  });
  let serial = 0,
    sequence = 0,
    controls = 0;
  // The rig accepts normal words for L2. DDR uses byte addresses directly.
  function put(addr: number, words: number[]) {
    words.forEach((word, i) => rig.poke(addr >= ext._lv_pool_window ? addr + 4 * i : addr / 4 + i, word >>> 0));
  }
  async function call(name: string) {
    const reply = ++sequence % 2 ? ext._lv_reply_a : ext._lv_reply_b;
    put(stack - 4, [stop - 1, stack]);
    const r = await rig.call(
      name,
      { I6: stack, I7: stack - 8, R4: reply },
      {
        maxSteps: 48000,
        reads: [
          [ext._lv_rb_state / 4, 41],
          [(reply + replyOffset) / 4, 30],
        ],
      },
    );
    expect(r.halt).toBe('breakpoint');
    expect(r.final_pc).toBe(stop);
    return r.reads;
  }
  async function latch(pos: number, count: number, op = 3, identity = frozen, stereo = 1) {
    ++serial;
    const src = op === 2 ? [0, 0, 0, 0, 0, 0] : [op === 1 ? 1 : 0, 9216, 16384, frames * 2, 48000, stereo];
    put(ext._lv_request_tag + 4, [magic, op, 3, token, serial, ...src, pos, count, ~serial, identity, 0x534b4342]);
    return (await call('_lv_rb_latch'))[0]!;
  }
  async function emit() {
    const raw = (await call('_lv_rb_emit'))[1]!;
    const bytes = Buffer.alloc(120);
    // The wire exchanges the bytes of each 16-bit lane.
    raw.forEach((v, i) => {
      if (v === null) throw new Error('uninitialized reply word');
      bytes.writeUInt32BE(((v << 16) | (v >>> 16)) >>> 0, 4 * i);
    });
    return bytes;
  }
  async function payload(pos: number, cursor: number, status: number) {
    let frame = await emit();
    if (frame.readUInt32BE() === 0x53503141) {
      ++controls;
      frame = await emit();
    }
    const n = frame.readUInt32BE(24);
    expect(Array.from({ length: 8 }, (_, i) => frame.readUInt32BE(4 * i))).toEqual([
      magic,
      serial,
      3,
      token,
      pos,
      cursor,
      n,
      status,
    ]);
    expect(n).toBeLessThanOrEqual(84);
    const data = frame.subarray(36, 36 + n);
    let hash = 2166136261;
    for (const byte of [...frame.subarray(0, 32), ...data]) hash = Math.imul(hash ^ byte, 16777619);
    expect(hash >>> 0).toBe(frame.readUInt32BE(32));
    return data;
  }
  try {
    put(ext._lv_rb_state, Array(41).fill(0));
    put(ext._lv_reply_a + replyOffset, Array(30).fill(0));
    put(ext._lv_reply_b + replyOffset, Array(30).fill(0));
    put(ext._ex_wait, Array(10).fill(0));
    put(ext._sb_cue_ack, [0]);
    put(ext._sb_pinned, [0, 0]);
    put(ext._ex_live, Array(32).fill(0));
    put(ext._sb_state, [45, 3, 3, frames, 2]);
    put(ext._sb_pins, Array(128).fill(0));
    put(pin, descriptor);
    // A matching resident descriptor still cannot authorize a public read.
    if (project) for (const i of [16, 47]) put(ext._sb_pins + 32 * i, descriptor);
    put(ext._ex_live + 64, descriptor);
    const pcm = Buffer.alloc(frames * 4);
    for (const [ch, offset] of [left, right].entries()) {
      const plane = Buffer.alloc(8192);
      for (let i = 0; i < frames; ++i) {
        const sample = (i * 97 + ch * 4097 + 1) & 65535;
        plane.writeUInt16LE(sample, 2 * i);
        pcm.writeUInt16BE(sample, 4 * i + 2 * ch);
      }
      put(
        ext._lv_pool_window + offset,
        Array.from({ length: 768 }, (_, i) => plane.readUInt32LE(i * 4)),
      );
    }
    const chunks: Buffer[] = [];
    for (const [pos, size] of [
      [0, 448],
      [448, 4096],
      [4544, 1596],
    ] as const) {
      const state = await latch(pos, size);
      expect(state[4]).toBe(serial);
      expect(state.slice(24, 26)).toEqual([left, right]);
      if (pos === 0) {
        // A first quiet pass just preceded this export. The live reference
        // invalidates it on the next render. Send that control reply now,
        // then resume at byte zero and verify the entire file below.
        const begin = ext._lv_pool_window + left - 32;
        put(ext._ex_wait, [14, 3, 45, begin, begin + 16384, 0, 0, 0, 1, 0]);
        const control = await emit();
        expect(control.readUInt32BE(0)).toBe(0x53503141);
        expect(control.readUInt32BE(32)).toBe(14);
        expect(control.readUInt32BE(56)).toBe(1);
        expect(await rig.peek(ext._ex_wait / 4 + 8, 1)).toEqual([0]);
        expect(await rig.peek(ext._lv_rb_state / 4 + 16, 3)).toEqual(state.slice(16, 19));
        put(ext._ex_wait, Array(10).fill(0));
      }
      let cursor = 0;
      while (cursor < size) {
        const data = await payload(pos, cursor, 0);
        expect(data.length).toBe(Math.min(84, size - cursor));
        chunks.push(data);
        cursor += data.length;
      }
      if (pos === 0) {
        put(ext._ex_live + 64, Array(8).fill(0));
        put(ext._sb_state, [46, 3, 2, 0, 2]);
      }
    }
    expect(Buffer.concat(chunks)).toEqual(pcm);
    expect(controls).toBeGreaterThan(0);

    // A stale or malformed page cannot displace the last good request.
    put(ext._lv_slot_table + 20, [left, right, frames * 2, 48000, 1]);
    const last = serial;
    for (const [op, id] of [
      [3, frozen + 1],
      [3, (16 << 16) | 45],
      [3, (47 << 16) | 45],
      [3, 45],
      [3, 0],
      [1, frozen],
      [2, frozen],
      [4, 0],
    ] as const) {
      const state = await latch(0, op === 2 ? 0 : 16, op, id);
      expect(state[4]).toBe(last);
    }
    for (const [i, word] of descriptor.entries()) {
      put(pin + 4 * i, [word + 1]);
      expect((await latch(0, 16))[4]).toBe(last);
      put(pin + 4 * i, [word]);
    }
    put(ext._sb_state + 4, [4]);
    expect((await latch(0, 16))[4]).toBe(last);
    put(ext._sb_state + 4, [3]);
    expect((await latch(pcm.length - 2, 4))[4]).toBe(last);

    // Recheck the pinned identity on every reply. Even a rejected read
    // must be closable, with its acknowledgement available for replay.
    await latch(0, 256);
    expect(await payload(0, 0, 0)).toEqual(pcm.subarray(0, 84));
    put(pin + 28, [46]);
    expect((await payload(0, 84, 1)).length).toBe(0);
    await latch(0, 0, 2, 0);
    expect((await payload(0, 0, 2)).length).toBe(0);
    const replay = await emit();
    expect(replay.readUInt32BE(84)).toBe(magic);
    expect(replay.readUInt32BE(88)).toBe(serial);
    expect(replay.readUInt32BE(112)).toBe(2);

    // Corrupt the cached offset after latching without altering the pin.
    put(pin, descriptor);
    await latch(0, 256);
    put(ext._lv_rb_state + 96, [left + 4]);
    expect((await payload(0, 0, 1)).length).toBe(0);

    // One physical plane must read back once, including the last odd frame.
    const mono = Buffer.alloc(frames * 2);
    for (let i = 0; i < frames; ++i) mono.writeUInt16BE(pcm.readUInt16BE(i * 4), i * 2);
    put(pin, [descriptor[0]!, descriptor[0]!, frames, 48000, 1, left, right | 1, 45]);
    expect((await latch(0, 16))[4]).not.toBe(serial);
    expect((await latch(0, mono.length, 3, frozen, 0))[4]).toBe(serial);
    for (let pos = 0; pos < mono.length; pos += 84)
      expect(await payload(0, pos, 0)).toEqual(mono.subarray(pos, pos + 84));
    await latch(0, 160, 3, frozen, 0);
    expect(await payload(0, 0, 0)).toEqual(mono.subarray(0, 84));
    put(pin + 24, [right]);
    expect((await payload(0, 84, 1)).length).toBe(0);
    put(pin, descriptor);
    // A native slot still plays through its original descriptor.
    await latch(0, 64, 1, 0);
    expect(await payload(0, 0, 0)).toEqual(pcm.subarray(0, 64));
  } finally {
    await rig.close();
  }
});
