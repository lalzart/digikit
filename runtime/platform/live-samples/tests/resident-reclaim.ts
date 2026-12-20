import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { expect } from 'vitest';
import { encoder, MS, stepWithProgress, word } from '@digi/test-support';
import { shot } from '@digi/regression/runtime/fx-shot.ts';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { overlayArgs, plusdriveBinary, storeList } from '@digi/regression/runtime/card-store.ts';
import { dspWords } from '@digi/regression/runtime/dsp-state.ts';
import { planSymbol } from '@digi/regression/runtime/runtime-plan.ts';
import { cardAfter } from '@digi/regression/runtime/write-safety.ts';
import { allFinite, readCapture, tone } from '../../../../modules/machine/digikit/shot/tests/shot-support.ts';
import type { residentRecording } from './resident-recording.ts';
import { stockTone } from './resident-card.ts';
import { liveProbe } from './sketchbook-layout.ts';

// Cold boot of the 33-take card. Confirm OFF in SRC, or assign an empty
// live BUF. A02 still uses T1. Only A01 T2 owns the new recording.
export async function residentReclaim(
  options: Parameters<typeof residentRecording>[0],
  savedCard: string,
  off: boolean,
) {
  const { session, plan, artifacts, card, live, panel, press, slots, until, move, phase } = options;
  const sym = (name: string) => planSymbol(plan, name);
  const read = (p: number) => word(session, p);
  const state = sym('sb_persist');
  const probe = (i: number) => read(live + liveProbe + 4 * i);
  const source = async (t: number) => (await read(sym('sb_kit') + 7 + t)) >>> 24;
  const row = (id: number) => dspWords(session, sym('_sb_pins') + (id - 5) * 32, 8);
  const voice = async (ch: number) => {
    // DT2 1.17 ONESHOT, T2 stereo lanes, as in the recorder harness.
    const v = await dspWords(session, 0x2412cc + (2 + ch) * 0x1d8, 111);
    return { ptr: v[0], flags: v[110]! & 0xff00ff, phase: v[109] };
  };
  const snapshot = async (tag: string) => {
    const s = {
      epoch: await read(live),
      draws: await read(panel + 72),
      phase: await read(state),
      tracks: await read(state + 12),
      sources: [await source(1), await source(2)],
      count: await probe(12),
      bytes: await probe(13),
      retired: await probe(10),
      pending: await probe(40),
      released: await probe(41),
      releasedBytes: await probe(42),
      gains: (await dspWords(session, sym('_dv_buf_active'), 1))[0],
      wait: await dspWords(session, sym('_ex_wait'), 9),
      voices: [await voice(0), await voice(1)],
    };
    record(artifacts, 'reclaim-' + tag, s);
    return s;
  };
  const replacement = off ? 0 : 1;
  const replace = async (t: number) => {
    if (off) {
      await session.client.inputTurn(encoder('ENC D'), 1);
      await stepWithProgress(session.client, 65 * MS); // Native selector redraw.
      await shot(session, artifacts, 'selector-' + t);
      await snapshot('select' + t);
      if (await slots(t)) await press('UP');
      await press('YES');
      await shot(session, artifacts, 'confirmed-' + t);
      await snapshot('confirm' + t);
    } else {
      await press('SONG');
      await press('YES');
      await press('TRIG ' + t);
      await snapshot('placement-' + t);
    }
    await until(async () => (await read(state)) === 4 && (await source(t)) === replacement, 10, 'unlinked T' + t);
    expect(await slots(t)).toBe(0);
    if (!off) await press('SRC');
  };
  await until(async () => (await read(state)) === 5 && (await read(sym('sb_route_probe'))) === 1, 20, 'A01 ready');
  const mixed = process.env.SKETCHBOOK_RESIDENT_STOCK === '1';
  // OS 1.17 native slots and block vector, also used by stock-pool-borrow.
  const stock = async (tag: string) => {
    const begin = await read(0x405a0f64);
    const end = await read(0x405a0f68);
    const a = await dspWords(session, 0x257810 + 20, 5);
    const b = await dspWords(session, 0x257810 + 40, 5);
    const block =
      begin && end > begin ? await Promise.all(Array.from({ length: 13 }, (_, i) => read(begin + 4 * i))) : [];
    const info = { begin, end, block, a, b };
    record(artifacts, 'stock-' + tag, info);
    return info;
  };
  const checkStock = async (tag: string) => {
    const info = await stock(tag);
    const { wav, frames } = stockTone();
    expect(info.end - info.begin).toBe(52);
    expect(info.block.slice(4, 6)).toEqual([1024, Math.ceil((wav.length + 16) / 8192) * 8192]);
    expect(info.a).toEqual(info.b);
    expect(info.a[2]).toBe(frames * 2);
    for (const ch of [0, 1]) {
      const name = 'stock-' + tag + '-' + ch;
      await options.save(name, 0x8422b9c8 + info.a[ch]!, frames);
      const actual = fs.readFileSync(path.join(artifacts, name + '.s16le'));
      const expected = Buffer.alloc(frames * 2);
      for (let i = 0; i < frames; i++) expected.writeInt16LE(wav.readInt16BE(64 + 4 * i + 2 * ch), 2 * i);
      expect(actual.equals(expected), 'native PCM ' + ch).toBe(true);
    }
    return info;
  };
  if (mixed) {
    await stock('at-ready');
    await until(async () => !!(await dspWords(session, 0x257810 + 40, 3))[2], 20, 'stock stereo sample loaded');
  }
  const originalStock = mixed ? await checkStock('before') : undefined;
  const start = await snapshot('ready');
  expect(start).toMatchObject({ count: 33, draws: 0, gains: 33 });
  const [sharedId, uniqueId] = start.sources as [number, number];
  expect(Math.min(sharedId, uniqueId)).toBeGreaterThan(20);
  const shared = await row(sharedId),
    unique = await row(uniqueId);
  expect(unique.slice(2, 5)).toEqual([24000, 48000, 1]);
  const extent = (unique[1]! - unique[0]!) * 2;
  expect(extent).toBe(98304);
  try {
    if (off) await press('TRIG 1', 'TRK');
    await replace(1);
    const first = await snapshot('shared');
    expect(first).toMatchObject({
      count: start.count,
      bytes: start.bytes,
      retired: start.retired,
      sources: [replacement, uniqueId],
    });
    expect(await row(sharedId)).toEqual(shared);

    if (off) await press('TRIG 2', 'TRK');
    const name = path.join(artifacts, 'reclaim-tail.wav');
    await session.client.call('pcm.tap', { action: 'start' });
    await session.client.call('pcm.tap', { action: 'capture', path: name });
    try {
      await press('TRIG 2');
      const active = await snapshot('trigger');
      for (const ch of [0, 1]) expect(active.voices[ch]!.ptr).toBe(unique[ch]);
      await replace(2);
      const removed = await snapshot('unlinked');
      expect(removed).toMatchObject({ epoch: start.epoch, sources: [replacement, replacement] });
      if (off) expect(removed.draws).toBe(0);
      for (const ch of [0, 1]) {
        const lane = removed.voices[ch]!;
        expect(lane.ptr).toBe(unique[ch]);
        expect(lane.flags & 255).toBe(1);
        expect(lane.phase).toBeGreaterThan(active.voices[ch]!.phase!);
      }
      expect(removed.bytes, 'an active voice still owns the old block').toBe(start.bytes);
      await until(async () => (await probe(10)) > start.retired, 10, 'last reader released');
    } finally {
      await session.client.call('pcm.tap', { action: 'capture_stop' });
    }
    const done = await snapshot('retired');
    expect(done).toMatchObject({
      epoch: start.epoch,
      count: start.count - 1,
      bytes: start.bytes - extent,
      retired: start.retired + 1,
      released: unique[7],
      releasedBytes: extent,
      gains: 32,
    });
    expect(await row(sharedId)).toEqual(shared);
    expect((await row(uniqueId))[0]).toBe(0);
    const { l, r } = readCapture(name);
    // This recording has an isolated T15 tone in its outgoing fourth step.
    const tails = [l, r].map((x, ch) => {
      expect(allFinite(x)).toBe(true);
      expect(x.length).toBeGreaterThan(21000);
      return tone(x, ch ? 2250 : 1875, 19000, 21000);
    });
    record(artifacts, 'reclaim-tail', { frames: l.length, tails });
    expect(Math.min(...tails)).toBeGreaterThan(0.0001);

    const overlay = path.join(artifacts, 'reclaimed.overlay');
    await session.client.call('card.overlay', { path: overlay });
    const after = cardAfter(card, overlay, path.join(artifacts, 'reclaimed-card'));
    const original = JSON.parse(fs.readFileSync(path.join(path.dirname(savedCard), '..', 'frozen-file.json'), 'utf8'));
    const bytes = (img: string) =>
      execFileSync(plusdriveBinary(), ['fs', 'cat', img, original.file, ...overlayArgs(img)]);
    expect(bytes(after).equals(bytes(card)), 'reclaiming RAM preserves the file').toBe(true);
    const device = session.options.device;
    const pages = (await storeList(after, device)).entries.filter(
      (e) => e.path.startsWith('sketchbook/links/') && !e.dir,
    );
    expect(pages).toHaveLength(3);
    for (const e of pages) {
      const page = (img: string) =>
        execFileSync(plusdriveBinary(), ['store', 'ls', img, ...overlayArgs(img), '--device', device, '--cat', e.path]);
      const before = page(card),
        saved = page(after);
      if (before.readUInt32BE(12) === 0) {
        expect(saved.readUInt32BE(20)).toBeGreaterThan(before.readUInt32BE(20));
        before.fill(0, 64, 64 + 2 * 28);
        saved.copy(before, 20, 20, 24);
      }
      expect(saved.equals(before), e.path).toBe(true);
    }
    // Leave an interior 96 KiB hole between two restored stereo files.
    // A longer request must fit elsewhere without consuming this hole.
    const gaps = process.env.SKETCHBOOK_RESIDENT_GAPS === '1';
    const allocation = async (tag: string) => {
      const held = await probe(13),
        native = await probe(16);
      const free = await probe(19),
        largest = await probe(20),
        requested = await probe(21);
      record(artifacts, 'space-' + tag, { held, native, free, largest, requested });
      if (originalStock) expect(native).toBe(originalStock.block[5]);
      expect(free + native + held).toBe(392 * 1024 * 1024);
      return { free, largest, requested };
    };
    const capture = async (buf: number, length: number) => {
      await press('SONG');
      if (gaps) await move('ENC A', panel + 4, buf);
      const prefs = panel + 80 + 20 * buf; // One dk_live_config per buffer.
      await move('ENC D', prefs + 8, length);
      await move('ENC F', prefs + 16, 1);
      await press('SRC');
      await press('PLAY');
      await press('SONG', 'FUNC');
      expect(await phase()).toBe(2);
      await until(async () => (await phase()) === 0, 10, 'replacement capture committed');
      await press('STOP');
      await press('STOP');
      return dspWords(session, sym('_ex_live') + 32 * buf, 8);
    };
    await press('STOP');
    await press('STOP');
    let longer: number[] | undefined;
    if (gaps) {
      longer = await capture(1, 3);
      const space = await allocation('fragmented');
      expect(longer.slice(2, 5)).toEqual([48000, 48000, 1]);
      expect(space.requested).toBe(2 * extent);
      expect(space.free - space.largest).toBe(extent);
      expect(longer[1]! + space.requested / 2).toBeLessThanOrEqual(unique[0]!);
      expect(await row(sharedId)).toEqual(shared);
    }
    // BUF 1 now fits the hole exactly. The other recording must stay put.
    const next = await capture(0, 2);
    if (longer) {
      const space = await allocation('filled');
      expect(space.requested).toBe(extent);
      expect(space.free).toBe(space.largest);
      expect(await dspWords(session, sym('_ex_live') + 32, 8)).toEqual(longer);
      expect(next[7]).toBeGreaterThan(longer[7]!);
    }
    record(artifacts, 'reclaim-reuse', { unique, next });
    expect(next.slice(0, 5)).toEqual(unique.slice(0, 5));
    expect(next[7]).toBeGreaterThan(unique[7]!);
    expect(await row(sharedId)).toEqual(shared);
    expect((await row(uniqueId))[0]).toBe(0);
    if (originalStock) expect(await checkStock('after')).toEqual(originalStock);
    const extra = Number(gaps);
    expect(await snapshot('reused')).toMatchObject({
      count: start.count + extra,
      bytes: start.bytes + extra * 2 * extent,
      gains: start.gains! + extra,
    });
  } finally {
    await snapshot('final');
  }
}
