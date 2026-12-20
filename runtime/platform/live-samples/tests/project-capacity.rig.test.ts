// Cross the old 32-take boundary with the real two publishers, gain lookup
// and retirement scanner. Only the native renderer and CF packets are fixtures.
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { expect, test } from 'vitest';
import { applyConditionals, CODE_BASE, RawRig, ROOT, sharcIncludeDirs } from '@digi/sharc-rig-kit';
import { dspSource } from './dsp-source.ts';

const voice = path.join(ROOT, 'runtime/platform/dsp-voice');
const stop = 0xb9f100;
const stack = 0x20078000;
const ring = 0x20050000;
const pool = 0x8422b9c8;
const request = 0x268240;
const reply = 0x200a8000;
const length = 142;
const render = `
.SECTION/PM seg_pmco;
.GLOBAL _fw_render_next;
_fw_render_next:
    I12 = DM(-1,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
`;
const sample = (row: number) => (row - 1) * 8192;

test.each([
  [48, 64],
  [64, 96],
  [128, 160],
])('%i restored files coexist with MAIN and retiring tails through gain %i', projectCapacity, 40_000);

async function openProjectRig(saved: number) {
  const defs = ['SB_PROJECT_RESIDENCY'];
  if (saved > 32) defs.push('SB_PROJECT_CAPACITY');
  if (saved === 64) defs.push('SB_PROJECT_64_TAKES');
  if (saved === 128) defs.push('SB_PROJECT_128_TAKES');
  const rig = await RawRig.open({
    objects: [
      { text: dspSource('hooks.s', defs), base: CODE_BASE },
      { text: dspSource('readback.s', defs), base: CODE_BASE + 0x6000 },
      {
        text: applyConditionals(readFileSync(path.join(voice, 'src/dsp/dsp-voice.s'), 'utf8'), defs),
        includes: sharcIncludeDirs(voice),
        base: CODE_BASE + 0xb000,
      },
      { text: render, base: stop + 64 },
    ],
    externs: {
      _lv_request_tag: request,
      _lv_pool_window: pool,
      _lv_slot_table: 0x200a5000,
      _sb_master_buf: 0x200a7200,
      _lv_reply_a: reply,
      _lv_reply_b: reply + 4096,
      _lv_block_next: stop,
      _lv_event_rearm: stop,
      _lv_event_next: stop + 2,
      _sb_converter: stop + 4,
      _ex_default: stop + 6,
      _ex_copy: stop + 8,
      _fw_unpack: stop + 10,
      _fw_frame: 0x200a6000,
      _dl_slots: 0x200a7000,
    },
    breaks: [stop + 6, stop + 8],
    dataBase: 0x20080000,
    returnSw: stop,
  });
  const d = rig.data;
  const put = (addr: number, ...words: number[]) => words.forEach((v, i) => rig.poke(addr / 4 + i, v >>> 0));
  const gain = (row: number) => d._dv_buf_planes / 4 + 3 * (row - 1);
  let serial = 0;
  async function restore(row: number, pin: number, offset: number, extent = 8192, reject = false) {
    const id = (pin << 16) | row;
    const key = 0x534b4434;
    for (const start of [0, length]) {
      const n = length - start;
      ++serial;
      put(request, key, 3, id, offset + 1024, extent, length, start, n, serial, ~serial, key, ...Array(n).fill(0x12341234));
      const r = await rig.call('_lv_lp0_event', {}, { maxSteps: 14000, reads: [[d._sb_pinned / 4, 2]] });
      expect(r.final_pc).toBe(stop);
      expect(r.reads[0]).toEqual([serial, ((reject ? 0xc0000000 : 0x80000000) | id) >>> 0]);
      if (reject) break;
    }
  }
  async function frame(...packet: number[]) {
    put(stack - 12, ring);
    put(ring + 0xaa4, ...(packet.length ? packet : [0, 0, 0, 0, 0, 0]));
    const r = await rig.call(
      '_dl_tail_chain',
      { I4: reply, I6: stack, I7: stack, MODE1: 0x10000 },
      { maxSteps: 8000 },
    );
    expect(r.final_pc).toBe(stop);
  }
  async function capture(row: number, offset: number, mono = false) {
    const l = offset + 32, r = l + 4096;
    for (let i = 0; i < 32; ++i) await frame(0x53410000 | row, 3, l, r, length, mono ? 0x100 : 0);
    expect(await rig.peek(d._ex_live / 4, 8)).toEqual([pool + l, pool + (mono ? l : r), length, 48000, 1, l, r | Number(mono), row]);
    expect(await rig.peek(gain(row), 2)).toEqual([pool + l, pool + r]);
  }
  async function listen(pointer: number, expected: number, input = 0.25) {
    const record = ring + 0x2000, output = ring + 0x3000;
    put(stack - 4, stop - 1, stack);
    put(record, pointer);
    put(output, ...Array(32).fill(new Uint32Array(new Float32Array([input]).buffer)[0]));
    const r = await rig.call(
      '_dv_idle',
      {
        R4: record, R8: output, R12: 32, R14: 32, M5: 0, M6: 1, M7: -1, M14: 1,
        I6: stack, I7: stack - 8, MODE1: 0x10000,
      },
      { maxSteps: 400, reads: [[output / 4, 32]] },
    );
    expect(r.final_pc).toBe(stop);
    const value = new Float32Array(new Uint32Array([r.reads[0]![0]!]).buffer)[0]!;
    expect(value).toBeCloseTo(expected, 4);
    expect(new Set(r.reads[0]).size).toBe(1);
  }

  return { rig, d, put, gain, restore, frame, capture, listen };
}

test('KEY captures only the selected stereo track or its mono fold on the first block', async () => {
  const { rig, d, put, frame } = await openProjectRig(128);
  const bits = (f: number) => new Uint32Array(new Float32Array([f]).buffer)[0]!;
  try {
    for (let bus = 0; bus < 16; ++bus) {
      const addr = 0x252df8 + bus * 256;
      put(addr, ...Array(32).fill(bits((bus + 1) / 64)));
      put(addr + 128, ...Array(32).fill(bits(-(bus + 1) / 128)));
    }
    for (let source = 1; source <= 16; ++source) {
      for (const mode of [0, 3]) {
        const token = 2 * source - (mode ? 0 : 1), l = sample(token) + 32, r = l + 4096;
        const packet = [0x53410000 | token, 3, l, r, length, 0x8000 | (source << 10) | (mode << 8)];
        await frame(...packet);
        expect(await rig.peek(d._sb_state / 4 + 3)).toEqual([32]);
        const pair = (n: number) => ((n & 65535) * 65537) >>> 0;
        expect(await rig.peek(pool + l)).toEqual([pair(source * (mode ? 128 : 512))]);
        if (!mode) expect(await rig.peek(pool + r)).toEqual([pair(source * -256)]);
        for (let i = 1; i < 5; ++i) await frame(...packet);
        expect(await rig.peek(d._sb_state / 4 + 2, 2)).toEqual([3, length]);
        expect(await rig.peek(d._ex_live / 4, 8)).toEqual(
          [pool + l, pool + (mode ? l : r), length, 48000, 1, l, r | Number(!!mode), token],
        );
      }
    }
  } finally {
    await rig.close();
  }
}, 40_000);

test('EXT takes the codec pair alone, in stereo, L, R and mono, on every block', async () => {
  const { rig, d, put, frame } = await openProjectRig(128);
  const bits = (v: number) => new Uint32Array(new Float32Array([v / 32768]).buffer)[0]!;
  try {
    // Different sentinels on MAIN, T16 and the adjacent USB input pair.
    for (const addr of [0x25f180, 0x253cf8, 0x25f380])
      put(addr, ...Array(64).fill(bits(23000)));
    for (const mode of [0, 1, 2, 3]) {
      const id = mode + 1, l = sample(id) + 32, r = sample(id) + 4128;
      const tag = 0x8000 | (17 << 10) | (mode << 8) | mode;
      rig.poke(pool + r, 0xfeed1234);
      const planes: number[][] = [[], []];
      for (let block = 0; block < 5; ++block) {
        const left = Array.from({ length: 32 }, (_, i) => 6000 + 32 * block + 2 * i);
        const right = left.map(v => 4000 - v);
        put(0x25f280, ...left.map(bits));
        put(0x25f300, ...right.map(bits));
        for (const ch of [0, 1])
          planes[ch]!.push(...[ch ? right : left, left, right, Array(32).fill(2000)][mode]!);
        await frame(0x53410000 | id, 3, l, r, length, tag);
      }
      expect(await rig.peek(d._ex_live / 4 + 8 * mode, 8)).toEqual(
        [pool + l, pool + (mode ? l : r), length, 48000, 1, l, r | Number(!!mode), id],
      );
      if (mode) expect(await rig.peek(pool + r)).toEqual([0xfeed1234]);
      for (const ch of [0, 1]) {
        const ptr = pool + (ch && !mode ? r : l), values = planes[ch]!;
        const words = Array.from({length: length / 2}, (_, i): [number, number] => [ptr + 4 * i, 1]);
        expect((await rig.peekMany(words)).flat()).toEqual(words.map((_, i) =>
          ((values[2*i+1]! << 16) | (values[2*i]! & 0xffff)) >>> 0));
      }
    }
    const before = await rig.peek(d._ex_live / 4, 32);
    await frame(0x53410005, 3, sample(5) + 32, sample(5) + 4128, length, 0x8000 | (18 << 10));
    expect(await rig.peek(d._ex_live / 4, 32)).toEqual(before);
    expect(await rig.peek(d._sb_state / 4 + 3)).toEqual([0]);
  } finally {
    await rig.close();
  }
}, 40_000);

const nominalGain = new Float32Array(new Uint32Array([0x48a6ca3d]).buffer)[0]! / 26624;

test.each([32, 48, 64, 128])('a handoff checks both owners before publishing the last of %i takes', async (saved) => {
  const { rig, d, put, frame } = await openProjectRig(saved);
  const token = 17, epoch = 3;
  const left = 8192 + 32, right = left + 4096;
  const descriptor = [pool + left, pool + right, length, 48000, 1, left, right, token];
  const target = d._sb_pins + (15 + saved) * 32;
  const tag = (saved - 1) << 4; // F1 into the very last resident row
  const packet = [0x53480000 | token, epoch, left, right, length, tag];
  const reject = async (payload = packet) => {
    await frame(...payload);
    expect(await rig.peek(target / 4, 8)).toEqual(Array(8).fill(0));
    expect(await rig.peek(d._sb_pinned / 4, 2)).toEqual([0, 0]);
  };
  try {
    put(d._sb_state, token + 1, epoch, 3);
    put(d._sb_pins, ...descriptor);
    for (const [word, value] of [
      [0, 0x53480000], [0, 0x5348ffff], [0, 0x53480000 | (token + 1)],
      [1, 0], [1, epoch - 1], [1, epoch + 1], [2, left + 4], [3, right + 4096],
      [4, length + 1], [5, tag | 1], [5, saved << 4], [5, tag | 0x10000],
    ] as const) {
      const bad = [...packet];
      bad[word] = value;
      await reject(bad);
    }
    for (const [field, value] of [
      [d._sb_state + 8, 2], [d._sb_restore + 4, 1], [d._ex_wait + 36, epoch], [d._ex_wait + 8, token],
    ] as const) {
      put(field, value);
      await reject();
      put(field, field === d._sb_state + 8 ? 3 : 0);
    }
    for (let field = 0; field < 8; ++field) {
      put(d._sb_pins + field * 4, 0);
      await reject();
      put(d._sb_pins + field * 4, descriptor[field]!);
    }
    // The immutable F can still be promoted after the live BUF has moved.
    await frame(...packet);
    expect(await rig.peek(target / 4, 8)).toEqual(descriptor);
    expect(await rig.peek(d._sb_pins / 4, 8)).toEqual(descriptor);
    expect(await rig.peek(d._sb_pinned / 4, 2)).toEqual([epoch, 0x20000000 | (tag << 16) | token]);
  } finally {
    await rig.close();
  }
});

async function projectCapacity(saved: number, rows: number) {
  const { rig, d, put, gain, restore, frame, capture, listen } = await openProjectRig(saved);
  try {
    const wet = nominalGain / 4;
    put(0x25f180, ...Array(32).fill(0x3e800000));
    put(0x25f200, ...Array(32).fill(0xbe800000));
    for (let i = 1; i < saved; ++i) await restore(i, 15 + i, sample(i));
    // Keep superseded blocks resident as if their voices were still playing.
    const finalRestore = rows - 1;
    const finalPin = 15 + saved;
    for (let i = saved; i < finalRestore; ++i) await capture(i, sample(i));
    await restore(finalRestore, finalPin + 1, sample(finalRestore), 8192, true);
    await restore(finalRestore, finalPin, sample(finalRestore - 1), 8192, true); // overlap with high capture
    await restore(finalRestore, finalPin, sample(finalRestore), 3 * 8192);
    for (const id of [33, saved, saved + 1]) {
      const r = await rig.call('_ex_private', { R4: 0x414 + id, M5: 0 }, { maxSteps: 32, readRegs: ['I4'] });
      expect(r.final_pc).toBe(id <= saved ? stop + 8 : stop + 6);
      if (id <= saved) expect(r.regs.I4).toBe(d._sb_pins + (15 + id) * 32);
    }
    const last = 0x18800000 - 8192;
    await capture(rows, last);
    expect(await rig.peek(d._dv_buf_active / 4)).toEqual([rows]);
    for (let row = 1; row <= rows; ++row) {
      const planes = await rig.peek(gain(row), 2);
      for (const address of planes) await listen(address!, wet);
    }
    // An aligned interior address shares a valid page hint but is dry.
    await listen(pool + sample(finalRestore) + 32 + 4096, 0.25);

    // Stock reader records are initialized, idle and outside the retired block.
    for (let i = 0; i < 32; ++i) put(0x2412cc + i * 0x1d8, 0);
    const retired = saved + 1;
    const start = pool + sample(retired);
    put(request, 0x534b4433, 1, 3, retired, start, start + 8192, 0);
    const event = await rig.call('_lv_lp0_event', {}, { maxSteps: 1000 });
    expect(event.final_pc).toBe(stop);
    await frame();
    await frame();
    expect(await rig.peek(gain(retired), 3)).toEqual([0, 0, 0]);
    expect(await rig.peek(d._dv_buf_active / 4)).toEqual([rows - 1]);
    await listen(start + 32, 0.25); // stale hint cannot revive the old gain
    await listen(start + 8192 + 32, wet); // other half of that index word
  } finally {
    await rig.close();
  }
}

// Use BUF 1 and repeatedly reuse F16. The stock renderer is a stub, so
// hold its active lane records and feed the actual captured PCM to the
// gain wrapper. The real frame, command, descriptor and gain paths run.
test.each([false, true])('128 consecutive freezes reuse BUF 1 and F16 with a ringing voice (mono=%s)', async (mono) => {
  const { rig, d, put, gain, frame, capture, listen } = await openProjectRig(128);
  const epoch = 3;
  const pin = d._sb_pins + 15 * 32;
  const saved = (index: number) => d._sb_pins + (16 + index) * 32;
  const lane = (ch: number) => 0x2412cc + ch * 0x1d8;
  const rec = Number(/#define DK_REPLY_RECORDER (\d+)/.exec(
    readFileSync(path.join(ROOT, 'sdk/dsp/contract/dk_dt2_reply.inc'), 'utf8'),
  )![1]);
  const wireAck = async () => (await rig.peek((reply + rec) / 4 + 6, 2)).map((v) => ((v! << 16) | (v! >>> 16)) >>> 0);
  const empty = Array(8).fill(0);
  const header = (id: number) => {
    const left = sample(id) + 32;
    return [pool + left, pool + left + (mono ? 0 : 4096), length, 48000, 1, left, (left + 4096) | Number(mono), id];
  };
  const command = (kind: number, id: number, tag = 15 << 8) =>
    [kind | id, epoch, sample(id) + 32, (sample(id) + 4128) | Number(mono), length, tag];
  const alias = (id: number, index: number) => command(0x53480000, id, (index << 4) | 15);
  const peek = (addr: number, count = 8) => rig.peek(addr / 4, count);
  const resolve = async (index: number, id: number) => {
    const r = await rig.call('_ex_private', { R4: 0x415 + index, M5: 0 }, { maxSteps: 32, readRegs: ['I4'] });
    expect(r.final_pc).toBe(id ? stop + 8 : stop + 6);
    if (id) {
      expect(r.regs.I4).toBe(saved(index));
      expect(await peek(saved(index))).toEqual(header(id));
    }
  };
  const checkChannels = async (id: number) => {
    for (const ch of [0, 1]) {
      const ptr = header(id)[ch]!;
      const words = Array.from({ length: length / 2 }, (_, i): [number, number] => [ptr + 4 * i, 1]);
      const pcm = (await rig.peekMany(words)).flat();
      const code = ((ch && !mono ? -id : id) * 128) & 0xffff;
      expect(pcm).toEqual(Array(length / 2).fill(((code << 16) | code) >>> 0));
      const input = (pcm[0]! >> 16) / 32768;
      await listen(ptr, input * nominalGain, input);
    }
  };
  try {
    put(reply + rec, ...Array(30).fill(0));
    for (let i = 0; i < 32; ++i) {
      put(lane(i), 0);
      put(lane(i) + 0x1b8, 0);
      put(0x2506ec + i * 0xdc + 0x4c, 0); // stock ONESHOT selector
    }
    for (let id = 1; id <= 129; ++id) {
      for (const ch of [0, 1]) {
        const value = new Float32Array([(ch ? -id : id) / 256]);
        put(0x25f180 + 128 * ch, ...Array(32).fill(new Uint32Array(value.buffer)[0]));
      }
      await capture(id, sample(id), mono);
      if (id > 1) {
        await frame(...command(0x53470000, id - 1));
        expect(await peek(pin)).toEqual(empty);
        expect(await peek(saved(id - 2))).toEqual(header(id - 1));
        await checkChannels(id - 1);
      }
      await frame(...command(0x53440000, id));
      if (id > 1) expect(await wireAck()).toEqual([epoch, 0x4f000000 | (id - 1)]);
      expect(await peek(pin)).toEqual(header(id));
      if (id === 129) break;
      if (id === 1) {
        for (const ch of [0, 1]) {
          put(lane(ch), header(1)[ch]!);
          put(lane(ch) + 0x1b8, 1);
        }
      } else {
        // An old F16 command must not populate this empty destination.
        await frame(...alias(id - 1, id - 1));
        expect(await peek(saved(id - 1))).toEqual(empty);
      }
      const packet = alias(id, id - 1);
      await frame(...packet);
      await frame(...packet); // command repeats before the first ACK reaches CF
      expect(await wireAck()).toEqual([epoch, 0x20000000 | (packet[5]! << 16) | id]);
      expect(await peek(saved(id - 1))).toEqual(header(id));
      await frame(...command(0x53470000, id)); // still live, cannot unpin yet
      expect(await peek(pin)).toEqual(header(id));
      expect(await peek(d._ex_live)).toEqual(header(id));
      expect(await peek(d._dv_buf_active, 1)).toEqual([id]);
      for (const ch of [0, 1]) {
        expect(await peek(lane(ch), 1)).toEqual([header(1)[ch]]);
        expect(await peek(lane(ch) + 0x1b8, 1)).toEqual([1]);
      }
    }
    // All 128 aliases are independently playable. The first voice
    // still rings after 128 buffer changes and an attempted overwrite.
    await frame(...alias(129, 0));
    for (let i = 0; i < 128; ++i) {
      await resolve(i, i + 1);
      await checkChannels(i + 1);
    }
    put(request, 0x534b4433, 1, epoch, 1, pool, pool + 8192, 0x534c0000);
    const unlink = await rig.call('_lv_lp0_event', {}, { maxSteps: 1000 });
    expect(unlink.final_pc).toBe(stop);
    expect(await peek(saved(0))).toEqual(empty);
    await resolve(0, 0);
    await frame();
    await checkChannels(1);
    for (const ch of [0, 1]) put(lane(ch) + 0x1b8, 0);
    await frame();
    // Gain lookup tracks the allocation midpoint even when both readers use the left side.
    expect(await rig.peek(gain(1), 2)).toEqual([pool + 32, pool + 4128]);
    await frame();
    expect(await rig.peek(gain(1), 3)).toEqual([0, 0, 0]);
    expect(await peek(d._dv_buf_active, 1)).toEqual([128]);
    await frame(...alias(129, 0));
    await frame(...alias(1, 0));
    expect(await wireAck()).toEqual([epoch, 0x200f0000 | 129]);
    await resolve(0, 129);
    await resolve(127, 128);
    await checkChannels(129);
  } finally {
    await rig.close();
  }
}, 60_000);

test('mono crosses the allocation midpoint, freezes, restores and drains its full block', async () => {
  const { rig, d, put, frame, gain, listen } = await openProjectRig(128);
  const total = 3001, extent = 8192, mid = 4128, marker = mid | 1;
  const bits = (v: number) => new Uint32Array(new Float32Array([v / 32768]).buffer)[0]!;
  const read = (addr: number, n = 8) => rig.peek(addr / 4, n);
  const saved = d._sb_pins + 16 * 32;
  const header = (off: number, token: number) =>
    [pool + off + 32, pool + off + 32, total, 48000, 1, off + 32, off + marker, token];
  const event = async (...words: number[]) => {
    put(request, ...words);
    const r = await rig.call('_lv_lp0_event', { MODE1: 0x10000 }, { maxSteps: 18000 });
    expect(r.final_pc).toBe(stop);
  };
  const sampleAt = (i: number) => (i * 91 % 40001) - 20000;
  const packed = (i: number) => ((sampleAt(i) & 65535) | ((i + 1 < total ? sampleAt(i + 1) : 0) << 16)) >>> 0;
  const check = async (off: number) => {
    const slice = Array.from({length: Math.ceil(total / 2)}, (_, i): [number, number] => [pool + off + 32 + 4 * i, 1]);
    expect((await rig.peekMany(slice)).flat()).toEqual(slice.map((_, i) => packed(2 * i)));
    expect(await rig.peek(pool + off + 32 + slice.length * 4)).toEqual([0]);
    expect(await rig.peek(pool + off + extent - 4)).toEqual([0x13579bdf]);
  };
  try {
    for (let ch = 0; ch < 32; ++ch) {
      put(0x2412cc + ch * 0x1d8, 0);
      put(0x2412cc + ch * 0x1d8 + 0x1b8, 0);
      put(0x2506ec + ch * 0xdc + 0x4c, 0);
    }
    for (const off of [0, extent]) rig.poke(pool + off + extent - 4, 0x13579bdf);
    // Stereo cannot fit this shape. The same number of mono frames can.
    await frame(0x53410001, 3, 32, mid, total, 0x8000);
    expect(await read(d._sb_state + 8, 1)).toEqual([4]);
    for (let i = 0; i < total; i += 32) {
      const samples = Array.from({length: 32}, (_, j) => bits(sampleAt(i + j)));
      put(0x25f180, ...samples);
      put(0x25f200, ...samples);
      await frame(0x53410002, 3, 32, mid, total, 0x8300);
    }
    expect(await read(d._ex_live)).toEqual(header(0, 2));
    await check(0);
    await listen(pool + 32, nominalGain / 4);
    await frame(0x53450002, 3, 0, total, 1, 0);
    expect(await read(d._sb_cue_ready, 1)).toEqual([1]);
    const cue = await read(d._sb_cue_block, 64);
    expect(cue.slice(0, 32)).toEqual(cue.slice(32));
    expect(new Set(cue).size).toBeGreaterThan(1);
    await frame(0x53440002, 3, 32, mid, total, 0);
    expect(await read(d._sb_pins)).toEqual(Array(8).fill(0));
    await frame(0x53440002, 3, 32, marker, total, 0);
    expect(await read(d._sb_pins)).toEqual(header(0, 2));
    await frame(0x53480002, 3, 32, marker, total, 0);
    expect(await read(saved)).toEqual(header(0, 2));

    let serial = 0;
    const restore = async (pos: number, count: number, mono = true, reject = false) => {
      const key = 0x534b4434, identity = (17 << 16) | 3;
      const body = Array.from({length: Math.ceil(count / 2)}, (_, j) => {
        const pair = packed(pos + j * 2);
        return (pair << 16) | (pair >>> 16);
      });
      ++serial;
      await event(key, 3, identity, extent + 1024, extent | (mono ? 0x80000000 : 0),
                  total, pos, count, serial, ~serial, key, ...body);
      expect(await read(d._sb_pinned, 2)).toEqual([serial, ((reject ? 0xc0000000 : 0x80000000) | identity) >>> 0]);
    };
    await restore(0, 512);
    await restore(512, 512, false, true);
    for (let i = 512; i < total; i += 512) await restore(i, Math.min(512, total - i));
    expect(await read(saved + 32)).toEqual(Array(8).fill(0));
    await restore(total, 0);
    expect(await read(saved + 32)).toEqual(header(extent, 3));
    await check(extent);
    await listen(pool + extent + 32, nominalGain / 4);
    await event(0x534b4433, 1, 3, 3, pool + extent, pool + extent * 2, 0x534c0001);
    expect(await read(saved + 32)).toEqual(Array(8).fill(0));
    await frame(); await frame();
    expect(await rig.peek(gain(2), 3)).toEqual([0, 0, 0]);
    await event(0x534b4433, 2, 3, 2, pool, pool + extent, 0x53424452);
    for (const addr of [d._ex_live, d._sb_pins, saved]) expect(await read(addr)).toEqual(Array(8).fill(0));
    await frame(); await frame();
    expect(await rig.peek(gain(1), 3)).toEqual([0, 0, 0]);
  } finally {
    await rig.close();
  }
}, 40_000);
