// Drive the production frame decoder, LP0 retirement and control replies
// together. Only the stock renderer's voice records and the CF are fixtures.
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { expect, test } from 'vitest';
import { CODE_BASE, RawRig, ROOT } from '@digi/sharc-rig-kit';
import { dspSource } from './dsp-source.ts';

const stop = 0xb9f100;
const ext = {
  _lv_request_tag: 0x268240,
  _lv_pool_window: 0x8422b9c8,
  _lv_slot_table: 0x200a5000,
  _dv_buf_planes: 0x200a7000,
  _dv_buf_active: 0x200a7180,
  _dv_buf_trim: 0x200a71c0,
  _sb_master_buf: 0x200a7200,
  _lv_reply_a: 0x200a8000,
  _lv_reply_b: 0x200a9000,
  _lv_block_next: stop,
  _lv_event_rearm: stop,
  _lv_event_next: stop + 2,
  _sb_converter: stop + 4,
  _ex_default: stop + 6,
  _ex_copy: stop + 8,
};
const replyOffset = Number(
  /#define DK_REPLY_RECORDER (\d+)/.exec(
    readFileSync(path.join(ROOT, 'sdk/dsp/contract/dk_dt2_reply.inc'), 'utf8'),
  )![1],
);
const stack = 0x20078000;
const ring = 0x20050000;
const epoch = 3;
const token = 19;
const extent = 16384;
const offset = 8192;
const begin = ext._lv_pool_window + offset;
const end = begin + extent;
const left = begin + 32;
const right = left + extent / 2;
const frames = 1535;
const tag = (15 << 8) | 3; // F16, BUF 4
const serial = 27;
const request = [serial, epoch, token, begin, end];
const gain = ext._dv_buf_planes + 31 * 12;
// DT2 OS 1.17, finding 53. Active and seed-pending are separate bytes.
const lane = (i: number) => 0x2412cc + i * 0x1d8;
const flags = (i: number) => lane(i) + 0x1b8;
const selector = (i: number) => 0x2506ec + i * 0xdc + 0x4c;
const header = (delta: number, id: number) => [
  left + delta,
  right + delta,
  frames,
  48000,
  1,
  offset + 32 + delta,
  offset + 32 + delta + extent / 2,
  id,
];

test.each([false, true])('F16 requires two consecutive quiet scans for reuse (project=%s)', async (project) => {
  const rig = await RawRig.open({
    objects: ['hooks.s', 'readback.s'].map((name, i) => ({
      text: dspSource(name, project ? ['SB_PROJECT_RESIDENCY'] : []),
      base: CODE_BASE + i * 0x6000,
    })),
    externs: ext,
    returnSw: stop,
  });
  const d = rig.data;
  const pin = d._sb_pins + 15 * 32;
  const live = d._ex_live + 3 * 32;
  const old = header(0, token);
  const next = header(extent, token + 1);
  const oldGain = [left, right, 0x3f800000];
  const firstLeft = 0xf2622347,
    firstRight = 0x37cecc01;
  const nextGain = [left + extent, right + extent, 0x3f000000];
  function put(addr: number, ...words: number[]) {
    words.forEach((value, i) => rig.poke(addr / 4 + i, value >>> 0));
  }
  let alternate = false;
  async function frame(command = 0, h = old) {
    alternate = !alternate;
    const reply = alternate ? ext._lv_reply_a : ext._lv_reply_b;
    put(ring + 0xaa4, command | h[7]!, epoch, h[5]!, h[6]!, frames, tag);
    const r = await rig.call(
      '_dl_tail_chain',
      { I4: reply, I6: stack, I7: stack, MODE1: 0x10000 },
      {
        maxSteps: 8000,
        reads: [
          [(reply + replyOffset) / 4, 16],
          [pin / 4, 8],
          [gain / 4, 3],
          [ext._dv_buf_active / 4, 1],
          [ext._dv_buf_planes / 4, 3],
          [left, 1],
          [right, 1],
          ...[0, 31, 1, 30].map((i): [number, number] => [lane(i) / 4, 1]),
        ],
      },
    );
    expect(r.halt).toBe('breakpoint');
    expect(r.final_pc).toBe(stop);
    const [raw, row, voice, count, other, leftPcm, rightPcm, ...lanes] = r.reads;
    const wire = raw!.map((v) => {
      if (v === null) throw new Error('missing control word');
      return ((v << 16) | (v >>> 16)) >>> 0;
    });
    expect(wire[0]).toBe(0x53503141);
    expect(other).toEqual(nextGain);
    expect(leftPcm).toEqual([firstLeft]);
    expect(rightPcm).toEqual([firstRight]);
    // Neither neighbor at the exclusive end or just below the start belongs to this take.
    expect(lanes.slice(2)).toEqual([[begin - 4], [end]]);
    return {
      ack: wire.slice(6, 8),
      retire: wire.slice(8),
      row,
      voice,
      count: count![0],
      readers: lanes.slice(0, 2).flat(),
    };
  }
  async function retire(page: number[]) {
    put(ext._lv_request_tag, 0x534b4433, ...page, 0);
    const r = await rig.call('_lv_lp0_event', { MODE1: 0x10000 }, { maxSteps: 1000, reads: [[d._ex_wait / 4, 9]] });
    expect(r.halt).toBe('breakpoint');
    expect(r.final_pc).toBe(stop);
    expect(r.reads[0]).toEqual([...page, 0, 0, 0, 0]);
  }
  const holding = { voice: oldGain, count: 2 };
  const released = { voice: [0, 0, 0], count: 1 };
  try {
    put(stack - 12, ring);
    // DDR uses byte addresses even when the rig accesses a normal word.
    rig.poke(left, firstLeft);
    rig.poke(right, firstRight);
    for (const reply of [ext._lv_reply_a, ext._lv_reply_b]) put(reply + replyOffset, ...Array(30).fill(0));
    put(ext._dv_buf_planes, ...Array(96).fill(0));
    put(ext._dv_buf_planes, ...nextGain);
    put(gain, ...oldGain);
    put(ext._dv_buf_active, 2);
    put(d._sb_state, token + 1, epoch, 3);
    put(pin, ...old);
    put(live, ...next);
    for (let i = 0; i < 32; ++i) {
      put(lane(i), 0);
      put(flags(i), 0);
      put(selector(i), 0);
    }
    put(lane(1), begin - 4);
    put(lane(30), end);
    put(flags(1), 1);
    put(flags(30), 1);

    if (project) {
      // The last resident row must protect the old take even with all earlier rows empty.
      const resident = d._sb_pins + 47 * 32;
      const transient = [serial - 2, ...request.slice(1)];
      put(pin, ...Array(8).fill(0));
      put(resident, ...old);
      await retire(transient);
      for (const busy of [1, 2])
        expect(await frame()).toMatchObject({ ...holding, retire: [...transient, 0, busy, 0] });
      put(resident, ...Array(8).fill(0));
      put(pin, ...old);
    }
    // A premature retirement cannot pass even with silent voices if F16 still holds it.
    const early = [serial - 1, ...request.slice(1)];
    await retire(early);
    expect(await frame()).toMatchObject({ ...holding, row: old, retire: [...early, 0, 1, 0] });
    put(lane(0), left);
    put(lane(31), right);
    put(flags(0), 1);
    put(flags(31), 1);
    expect(await frame(0x53470000)).toMatchObject({ ...holding, row: Array(8).fill(0), readers: [left, right] });

    // The frame tail emits a reply before processing its command. Wait for the actual
    // UNPIN reply before submitting the normal CF retirement request.
    const unpinAck = [epoch, 0x40000000 | (tag << 16) | token];
    expect(await frame()).toMatchObject({ ...holding, ack: unpinAck, readers: [left, right] });
    await retire(request);
    const repin = await frame(0x53440000, next);
    expect(repin).toMatchObject({
      ...holding,
      row: next,
      readers: [left, right],
      ack: unpinAck,
      retire: [...request, 0, 1, 0],
    });
    put(flags(0), 0);
    expect(await frame()).toMatchObject({
      ...holding,
      row: next,
      ack: [epoch, (tag << 16) | (token + 1)],
      readers: [0, right],
      retire: [...request, 0, 2, 1],
    });
    put(flags(31), 0);
    expect(await frame()).toMatchObject({ ...holding, readers: [0, 0], retire: [...request, 0, 2, 2] });

    // A pending retrigger or an active voice between passes resets the quiet counter.
    // Check the first and last aligned words in the allocation.
    put(lane(0), begin);
    put(flags(0), 0x10000);
    expect(await frame()).toMatchObject({ ...holding, readers: [begin, 0], retire: [...request, 0, 3, 2] });
    put(flags(0), 0);
    expect(await frame()).toMatchObject({ ...holding, readers: [0, 0], retire: [...request, 0, 3, 3] });
    put(lane(31), end - 4);
    put(flags(31), 1);
    expect(await frame()).toMatchObject({ ...holding, readers: [0, end - 4], retire: [...request, 0, 4, 3] });
    put(flags(31), 0);
    expect(await frame()).toMatchObject({ ...holding, readers: [0, 0], retire: [...request, 0, 4, 4] });
    // A repeated control reply must not release the gain a second time.
    for (let i = 0; i < 2; ++i)
      expect(await frame()).toMatchObject({
        ...released,
        row: next,
        readers: [0, 0],
        retire: [...request, serial, 4, 4],
      });

    // Replay an unpinned replacement. WERP's stop byte goes high for
    // one block before another grain. The pointer must survive that block.
    put(gain, ...oldGain);
    put(ext._dv_buf_active, 2);
    put(lane(0), left);
    put(selector(0), 1);
    put(selector(31), 2);
    const grain = [serial + 1, ...request.slice(1)];
    await retire(grain);
    for (const busy of [1, 2, 3, 4]) {
      put(flags(0), busy === 3 ? 1 : 0);
      expect(await frame()).toMatchObject({ ...holding, readers: [left, 0], retire: [...grain, 0, busy, 0] });
      if (busy === 2) {
        put(flags(0), 0x100);
        expect(await frame()).toMatchObject({ ...holding, readers: [left, 0], retire: [...grain, 0, busy, 0] });
      }
    }
    // A new WERP trigger replaces its pointer. STRETCH can end without
    // a stop byte. Reactivating after one quiet block resets the proof.
    put(lane(0), next[0]!);
    put(lane(31), right);
    for (const busy of [5, 6, 7]) {
      put(flags(31), busy === 6 ? 0x101 : 1);
      expect(await frame()).toMatchObject({ ...holding, readers: [next[0], right], retire: [...grain, 0, busy, 0] });
      put(flags(31), 0);
      expect(await frame()).toMatchObject({ ...holding, readers: [next[0], right], retire: [...grain, 0, busy, 0] });
    }
    expect(await frame()).toMatchObject({ ...released, readers: [next[0], 0], retire: [...grain, serial + 1, 7, 1] });
  } finally {
    await rig.close();
  }
});

const capacities = [
  [32, 32],
  [48, 64],
  [64, 96],
  [128, 160],
];
test.each(capacities)('project close detaches aliases and drains stereo readers with %i takes and %i gains', (saved, rows) =>
  residentRetire(saved, rows, false),
);
test.each(capacities)('last unlink retires one restored pin after its tail with %i takes and %i gains', (saved, rows) =>
  residentRetire(saved, rows, true),
);

async function residentRetire(saved: number, rows: number, unlink: boolean) {
  const defs = ['SB_PROJECT_RESIDENCY'];
  if (rows > 32) defs.push('SB_PROJECT_CAPACITY');
  if (saved === 64) defs.push('SB_PROJECT_64_TAKES');
  if (saved === 128) defs.push('SB_PROJECT_128_TAKES');
  const layout = {
    ...ext,
    _dv_buf_active: 0x200a7800,
    _dv_buf_trim: 0x200a7840,
    _dv_owner: 0x200b0000,
    _sb_master_buf: 0x200a7900,
  };
  const lastGain = ext._dv_buf_planes + (rows - 1) * 12;
  const rig = await RawRig.open({
    objects: ['hooks.s', 'readback.s'].map((name, i) => ({
      text: dspSource(name, defs),
      base: CODE_BASE + i * 0x6000,
    })),
    externs: layout,
    returnSw: stop,
  });
  const d = rig.data;
  const drain = 0x53424452;
  const live = d._ex_live + 3 * 32;
  const pin = d._sb_pins + 15 * 32;
  const resident = d._sb_pins + (15 + saved) * 32;
  const other = d._sb_pins + 16 * 32;
  const old = header(0, token);
  const neighbor = header(extent, token + 1);
  const voice = [left, right, 0x3f800000];
  const empty = Array(8).fill(0);
  const put = (addr: number, ...words: number[]) => words.forEach((v, i) => rig.poke(addr / 4 + i, v >>> 0));
  const peek = (p: number, count = 1) => rig.peek(p / 4, count);
  const page = async (key: number, ...words: number[]) => {
    put(ext._lv_request_tag, key, ...words);
    const r = await rig.call('_lv_lp0_event', { MODE1: 0x10000 }, { maxSteps: 14000 });
    expect(r.halt).toBe('breakpoint');
    expect(r.final_pc).toBe(stop);
  };
  const close = (words = request) => page(0x534b4433, ...words, drain);
  let sequence = 0;
  const load = async (owner: number, id: number, pos: number, delta = 0) => {
    const key = 0x534b4434;
    const identity = ((delta ? 17 : 16) << 16) | id;
    const count = pos ? 0 : 142;
    ++sequence;
    await page(key, owner, identity, 1024 + offset + delta, extent, 142, pos, count, sequence, ~sequence, key,
      ...Array(count).fill(0x10102020));
    const reply = await peek(d._sb_pinned, 2);
    expect(reply[0]).toBe(sequence);
    return reply[1] === ((0x80000000 | identity) >>> 0);
  };
  async function frame(command = 0) {
    put(ring + 0xaa4, command, epoch, old[5]!, old[6]!, frames, 3);
    const r = await rig.call(
      '_dl_tail_chain',
      { I4: ext._lv_reply_a, I6: stack, I7: stack, MODE1: 0x10000 },
      { maxSteps: 8000, reads: [[(ext._lv_reply_a + replyOffset) / 4 + 8, 8]] },
    );
    expect(r.final_pc).toBe(stop);
    return r.reads[0]!.map((v) => ((v! << 16) | (v! >>> 16)) >>> 0);
  }
  try {
    put(stack - 12, ring);
    put(ext._lv_reply_a + replyOffset, ...Array(30).fill(0));
    put(ext._dv_buf_planes, ...Array(3 * rows).fill(0));
    put(layout._dv_owner, 0, 0, 0, 0);
    put(ext._dv_buf_planes, neighbor[0]!, neighbor[1]!, 0x3f000000);
    put(lastGain, ...voice);
    put(layout._dv_buf_active, 2);
    put(d._sb_state, token, epoch, 3);
    put(resident, ...old);
    put(other, ...neighbor);
    for (let i = 0; i < 32; ++i) {
      put(lane(i), 0);
      put(flags(i), 0);
      put(selector(i), 0);
    }
    put(lane(31), right);
    put(flags(31), 1);
    if (unlink) {
      const kind = 0x534c0000 | (saved - 1);
      const drop = (words = request, op = kind) => page(0x534b4433, ...words, op);
      for (const invalid of [
        [0, epoch, token, begin, end],
        [serial, epoch - 1, token, begin, end],
        [serial, epoch + 1, token, begin, end],
        [serial, epoch, token + 1, begin, end],
        [serial, epoch, token, begin + 4, end],
        [serial, epoch, token, begin, end + extent],
      ]) await drop(invalid);
      for (const op of [kind + 1, kind - 1, 0x534bffff, 0x534c0000]) await drop(request, op);
      put(resident + 24, old[6]! + 4);
      await drop();
      expect(await peek(resident, 2)).toEqual(old.slice(0, 2));
      put(resident, ...old);
      put(d._sb_restore + 4, 1);
      await drop();
      put(d._sb_restore + 4, 0);
      expect(await peek(resident, 8)).toEqual(old);
      expect(await peek(d._ex_wait, 5)).toEqual([0, 0, 0, 0, 0]);

      put(live, ...neighbor);
      put(pin, ...old); // a surviving alias must hold even with a quiet lane
      await drop();
      expect(await peek(resident, 8)).toEqual(empty);
      expect(await peek(live, 8)).toEqual(neighbor);
      expect(await peek(other, 8)).toEqual(neighbor);
      expect(await peek(pin, 8)).toEqual(old);
      expect(await peek(d._sb_state, 3)).toEqual([token, epoch, 3]);
      expect(await peek(d._ex_wait + 36)).toEqual([0]);
      put(flags(31), 0);
      expect(await frame()).toEqual([...request, 0, 1, 0]);
      put(pin, ...empty);
      put(flags(31), 1);
      expect(await frame()).toEqual([...request, 0, 2, 0]);
      expect(await peek(lane(31))).toEqual([right]);
      put(flags(31), 0);
      expect(await frame()).toEqual([...request, 0, 2, 1]);
      expect(await peek(lastGain, 3)).toEqual(voice);
      await drop(); // duplicate cannot reset a quiet scan
      expect(await frame()).toEqual([...request, serial, 2, 1]);
      expect(await peek(lastGain, 3)).toEqual([0, 0, 0]);
      expect(await peek(layout._dv_buf_active)).toEqual([1]);
      expect(await peek(ext._dv_buf_planes, 3)).toEqual([...neighbor.slice(0, 2), 0x3f000000]);
      return;
    }
    // An interrupted restore has written PCM but has not committed a descriptor.
    expect(await load(epoch, token + 2, 0, extent * 2)).toBe(true);
    const early = [serial - 1, ...request.slice(1)];
    await page(0x534b4433, ...early, 0);
    expect(await frame()).toEqual([...early, 0, 1, 0]);
    // With just the final project row still published, an ordinary
    // retirement must remain pending even without an active voice.
    put(flags(31), 0);
    expect(await frame()).toEqual([...early, 0, 2, 0]);
    put(flags(31), 1);
    for (const row of [live, pin]) put(row, ...old);
    for (const invalid of [
      [serial, epoch - 1, token, begin, end],
      [serial, epoch, token + 1, begin, end],
      [serial, epoch, token, begin - 4, end],
      [serial, epoch, token, begin, end + extent],
      [serial, epoch, token, begin + extent / 2, end],
    ]) await close(invalid);
    put(d._sb_state + 8, 2); // active recorder
    await close();
    put(d._sb_state + 8, 3);
    put(resident + 28, token + 5); // only the last alias disagrees
    await close();
    expect(await peek(live, 8)).toEqual(old);
    expect(await peek(pin, 8)).toEqual(old);
    expect(await peek(d._ex_wait, 5)).toEqual(early);
    expect(await peek(d._sb_restore + 4)).toEqual([(17 << 16) | (token + 2)]);

    put(resident, ...old);
    await close();
    for (const row of [live, pin, resident]) expect(await peek(row, 8)).toEqual(empty);
    expect(await peek(other, 8)).toEqual(neighbor);
    expect(await peek(d._sb_restore + 4)).toEqual([0]);
    await page(0x534b4433, ...early, 0); // delayed ordinary retirement
    expect(await frame(0x53410000 | (token + 3))).toEqual([...request, 0, 1, 0]);
    expect(await peek(d._sb_state)).toEqual([token]);
    expect(await peek(lastGain, 3)).toEqual(voice);
    expect(await peek(lane(31))).toEqual([right]);
    expect(await load(epoch + 1, token + 3, 0, extent * 2)).toBe(false);
    // The last WERP lane can still be between grains at project close.
    put(selector(31), 1);
    put(flags(31), 0);
    expect(await frame()).toEqual([...request, 0, 2, 0]);
    put(flags(31), 0x100);
    expect(await frame()).toEqual([...request, 0, 2, 0]);
    expect(await peek(lane(31))).toEqual([right]);
    expect(await peek(lastGain, 3)).toEqual(voice);
    await close(); // a repeated close must not reset the two-scan fence
    expect(await frame()).toEqual([...request, serial, 2, 1]);
    expect(await peek(lane(31))).toEqual([0]);
    expect(await peek(lastGain, 3)).toEqual([0, 0, 0]);
    expect(await peek(layout._dv_buf_active)).toEqual([1]);

    const second = [serial + 1, epoch, token + 1, end, end + extent];
    await close(second);
    await frame();
    expect(await frame()).toEqual([...second, serial + 1, 0, 0]);
    expect(await peek(layout._dv_buf_active)).toEqual([0]);
    // No published descriptor or corresponding gain exists for the
    // interrupted transfer. The ordinary lane checks still apply.
    const cancelled = [serial + 2, epoch, token + 2, end + extent, end + extent * 2];
    await close(cancelled);
    await frame();
    expect(await load(epoch + 1, token + 3, 0)).toBe(false);
    expect(await frame()).toEqual([...cancelled, serial + 2, 0, 0]);
    expect(await load(epoch, token + 3, 0)).toBe(false);
    // The intervening project retired an aborted capture normally and
    // left a recorder epoch but no extents that need a close page.
    put(d._sb_state, token + 3, epoch + 1, 4);
    expect(await load(epoch + 2, token + 4, 0)).toBe(true);
    expect(await load(epoch + 2, token + 4, 142)).toBe(true);
    // Matching physical range, new descriptor, stale project.
    await close([serial + 3, epoch + 1, token + 4, begin, end]);
    expect(await peek(other, 3)).toEqual([left, right, 142]);
    expect(await peek(d._sb_state + 4)).toEqual([epoch + 2]);
    expect(await peek(layout._dv_buf_active)).toEqual([1]);
  } finally {
    await rig.close();
  }
}
