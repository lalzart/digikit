import fs from 'node:fs';
import path from 'node:path';
import { expect } from 'vitest';
import { word } from '@digi/test-support';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { dspBytes, dspWords, frames as dspFrames } from '@digi/regression/runtime/dsp-state.ts';
import { planSymbol } from '@digi/regression/runtime/runtime-plan.ts';
import { allFinite, peak, readCapture, tone } from '../../../../modules/machine/digikit/shot/tests/shot-support.ts';
import { interruptSave, checkInterruptedCard, saveAfterInterrupt } from './resident-interrupt.ts';
import { waitForBank, type residentRecording } from './resident-recording.ts';
import { preloadCount, projectB, residentTone } from './resident-card.ts';
import { projectPlayback } from './project-playback.ts';
import { liveProbe, residentLimit } from './sketchbook-layout.ts';

type Reopen = Parameters<typeof residentRecording>[0];

function planeOf(wav: Buffer, ch: number, frames: number) {
  const plane = Buffer.alloc(frames * 2);
  for (let i = 0; i < frames; i++) plane.writeInt16LE(wav.readInt16BE(64 + i * 4 + ch * 2), i * 2);
  return plane;
}

/** Native boot from the saved card or its two-project derivative.
 * The original PCM planes are read here as host-side comparison material. */
export async function residentReopen(
  options: Reopen,
  savedCard: string,
  {
    interrupt,
    overflow,
    automatic,
    reload,
    pair,
    tail,
    full,
  }: {
    interrupt: 'resume' | 'return' | undefined;
    automatic: boolean;
    overflow: boolean;
    reload: ((slot: 0 | 1, beforeLoad?: () => Promise<void>) => Promise<void>) | undefined;
    pair: boolean;
    tail: boolean;
    full: boolean;
  },
) {
  const { session, plan, artifacts, live, panel, press, slots, until, save, listen } = options;
  let expectedDraws = 0;
  const first = path.dirname(path.dirname(path.resolve(savedCard)));
  const original = JSON.parse(fs.readFileSync(path.join(first, 'frozen-file.json'), 'utf8'));
  expect(original).toMatchObject({ frames: 24000, firstMismatch: -1 });
  expect(original.file).toMatch(/-A01-BUF1-[0-9A-F]{8}$/);
  const originalId = parseInt(original.file.slice(-8), 16);
  expect(full && !pair ? [18, residentLimit + 1] : [17, preloadCount + 1]).toContain(originalId);
  const count = full ? residentLimit : preloadCount + 1;
  const sym = (name: string) => planSymbol(plan, name);
  const read = (p: number) => word(session, p);
  const words = (p: number, n = 8) => Promise.all(Array.from({ length: n }, (_, i) => read(p + 4 * i)));
  const state = sym('sb_persist'),
    route = sym('sb_route_probe');
  const snapshot = async (tag: string) => {
    const sources = await words(sym('sb_kit') + 8, 4);
    const info = {
      epoch: await read(live),
      projectClears: await read(live + 44),
      draws: await read(panel + 72),
      transition: automatic ? await words(sym('sb_transition_probe')) : [],
      status: await words(state),
      counters: await words(sym('sb_project_probe')),
      routes: await words(route),
      bindings: sources.flatMap((n) => [n >>> 24, (n >>> 16) & 255, (n >>> 8) & 255, n & 255]),
      arena: await words(live + liveProbe + 48, 7),
      buffers: await words(live + 20, 4),
      snapshots: await read(live + 36),
      slots: [await slots(2), await slots(9), await slots(16)],
    };
    record(artifacts, 'resident-reopen-' + tag, info);
    return info;
  };
  const descriptor = async (source: number) => {
    // Private sources follow BUF 1..4 and F1..16. Convert the one-based
    // route into a zero-based physical descriptor after the four BUFs.
    expect(source).toBeGreaterThan(20);
    expect(source).toBeLessThanOrEqual(20 + count);
    return dspWords(session, sym('_sb_pins') + (source - 5) * 32, 8);
  };
  // Scan order is by first appearance in the saved maps. A01 T9 is a
  // transient live assignment. A02 contributes the original T2, T9 and
  // its own T16. The remaining 15 sources first appear in H16.
  const verifyBank = async (pass: string, other: boolean, token: number) => {
    const ids = (first: number, last: number) => Array.from({ length: last - first + 1 }, (_, i) => first + i);
    const sequence = [1, 0, ...ids(3, 8), ...ids(10, 16), 2, 9, 17, ...ids(34, count), ...ids(18, 32)];
    expect(sequence.length).toBe(count);
    const tokens = new Set<number>();
    const pointers = new Set<number>();
    let samples = 0;
    for (const [i, id] of sequence.entries()) {
      const row = await descriptor(21 + i);
      tokens.add(row[7]!);
      for (const ptr of row.slice(0, 2)) pointers.add(ptr);
      samples += row[2]!;
      if (!id) {
        // Measured against the actual captured planes by restored().
        expect(row[7]).toBe(token);
        continue;
      }
      const { wav, frames } = residentTone(other && id === 32 ? 33 : id);
      expect(row.slice(2, 5)).toEqual([frames, 48000, 1]);
      for (const ch of [0, 1]) {
        const bytes = await dspBytes(session, row[ch]!, frames * 2);
        expect(bytes.equals(planeOf(wav, ch, frames)), 'source ' + (i + 1) + ' channel ' + ch).toBe(true);
      }
    }
    expect(tokens.has(0)).toBe(false);
    expect(pointers.has(0)).toBe(false);
    expect(tokens.size).toBe(count);
    expect(pointers.size).toBe(count * 2);
    record(artifacts, 'resident-reopen-' + pass + 'bank', {
      takes: tokens.size,
      planes: pointers.size,
      stereoFrames: samples,
    });
  };
  const trigger = async (track: number, row: number[], hz: number[], pass = '') => {
    const tag = 'resident-reopen-' + pass + 't' + track;
    const voices = await listen(track, tag);
    const { l, r } = readCapture(path.join(artifacts, tag + '.wav'));
    const levels = [l, r].map((x, i) => ({ peak: peak(x, 0, x.length), tone: tone(x, hz[i]!, 1024, 2048) }));
    const onset = [l, r].map((x, ch) => x.findIndex((value) => Math.abs(value) > levels[ch]!.peak * 0.02));
    expect(Math.min(...onset)).toBeGreaterThanOrEqual(0);
    record(artifacts, tag + '-audio', { row, voices, levels, onset });
    expect(allFinite(l) && allFinite(r)).toBe(true);
    for (const ch of [0, 1]) {
      expect(voices[ch]).toMatchObject({ ptr: row[ch], frames: row[2] });
      expect(levels[ch]!.tone).toBeGreaterThan(0.0001);
    }
  };
  const t2Lanes = () =>
    Promise.all(
      [0, 1].map(async (ch) => {
        // OS 1.17 ONESHOT active byte and separate seed-pending byte, finding 53.
        const v = await dspWords(session, 0x2412cc + (2 + ch) * 0x1d8, 111);
        return { ptr: v[0]!, frames: v[98]!, phase: v[109]!, flags: v[110]! & 0xff00ff };
      }),
    );
  const reloadWhilePlaying = async (row: number[]) => {
    const capture = path.join(artifacts, 'resident-b-tail.wav');
    await session.client.call('pcm.tap', { action: 'start' });
    await session.client.call('pcm.tap', { action: 'capture', path: capture });
    let confirmed = false;
    try {
      // listen() stops each audition. Retrigger and go straight to the
      // native load menu without a STOP or an intervening manual restore.
      await press('TRIG 2');
      const atTrigger = await t2Lanes();
      await reload!(0, async () => {
        const before = await t2Lanes();
        await session.client.call('pcm.tap', { action: 'capture_stop' });
        confirmed = true;
        const { l, r } = readCapture(capture);
        const tones = [l, r].map((x, ch) => tone(x, ch ? 1125 : 750, x.length - 1024, x.length));
        record(artifacts, 'resident-b-before-load', { row, atTrigger, before, frames: l.length, tones });
        expect(l.length).toBeGreaterThan(1024);
        expect(allFinite(l) && allFinite(r)).toBe(true);
        for (const ch of [0, 1]) {
          const v = before[ch]!;
          for (const lane of [atTrigger[ch]!, v]) {
            expect(lane).toMatchObject({ ptr: row[ch], frames: row[2] });
            expect(lane.flags & 255).toBe(1);
          }
          expect(v.phase).toBeGreaterThan(atTrigger[ch]!.phase);
          expect(tones[ch]).toBeGreaterThan(0.0001);
        }
      });
      expect(confirmed, 'sampled live audio at the native LOAD confirmation').toBe(true);
    } finally {
      if (!confirmed) await session.client.call('pcm.tap', { action: 'capture_stop' });
    }
  };
  const restored = async (pass = '', previousEpoch?: number, other = false) => {
    // A native LOAD can return while the old project still owns its
    // audio. Track retirement and restore as separate firmware events.
    const start = await dspFrames(session);
    const transition = sym('sb_transition_probe');
    if (previousEpoch !== undefined && automatic) {
      const oldBlocks = await read(live + liveProbe + 48);
      const pending = async () => (await read(live)) <= previousEpoch || (await read(transition + 16)) !== 0;
      if (oldBlocks > 64 && (await pending())) {
        await until(
          async () => !(await pending()) || (await read(live + liveProbe + 48)) <= 64,
          20,
          'release upper bank',
        );
        await snapshot(pass + 'upper-released');
      }
      await until(async () => !(await pending()), 20, 'outgoing project drained');
      await snapshot(pass + 'drained');
    }
    const drained = await dspFrames(session);
    // During LOAD the old session can still report RESTORED. Require the new
    // epoch and the first published route, not just the panel status.
    if (full && automatic) await waitForBank(options, 'resident-reopen-' + pass + 'restore', count);
    else
      await until(
        async () => {
          if (previousEpoch !== undefined && (await read(live)) <= previousEpoch) return false;
          return (await read(state)) === 5 && (await read(route)) === 1;
        },
        20,
        'reload recorded project',
      );
    const ready = await dspFrames(session);
    record(artifacts, 'resident-reopen-' + pass + 'timing', { start, drained, ready });
    const loaded = await snapshot(pass + 'loaded');
    if (automatic) {
      expect(loaded.draws, 'automatic restore did not open Sketchbook').toBe(expectedDraws);
      expect(loaded.transition[3], 'automatic preload started').toBeGreaterThan(0);
      expect(loaded.transition[4], 'drain finished before playback').toBe(0);
    }
    expect(loaded.status.slice(0, 2)).toEqual([5, 0]);
    expect(loaded.counters).toEqual([128, count, expect.any(Number), count, 1, 6, 0, count]);
    expect(loaded.arena[0]).toBe(count);
    if (count >= 33) {
      // The last path is H16 T15. Validate both complete planes above
      // the old index boundary, independently of the A01 capture.
      const last = await descriptor(20 + count);
      const { wav, frames } = residentTone(other ? 33 : 32);
      expect(last.slice(2, 5)).toEqual([frames, 48000, 1]);
      for (const ch of [0, 1]) {
        const tag = 'resident-' + pass + 'h16-' + ch;
        await save(tag, last[ch]!, frames);
        const plane = fs.readFileSync(path.join(artifacts, tag + '.s16le'));
        expect(plane.equals(planeOf(wav, ch, frames)), 'restored H16 channel ' + ch).toBe(true);
      }
    }
    expect(loaded.buffers).toEqual([0, 0, 0, 0]);
    expect(loaded.snapshots).toBe(0);
    expect(loaded.slots).toEqual([0, 0, 0]);
    expect(loaded.bindings[8], 'T9 was a RAM-only assignment').toBe(0);
    const frozen = await descriptor(loaded.bindings[1]!);
    const b = other ? projectB.recording(tail) : undefined;
    const length = b?.frames ?? original.frames;
    expect(frozen.slice(2, 5)).toEqual([length, 48000, 1]);
    const differences = [];
    for (const ch of [0, 1]) {
      const tag = 'resident-' + pass + 'restored' + ch;
      await save(tag, frozen[ch]!, length);
      const reference = fs.readFileSync(path.join(first, 'recorded' + ch + '.s16le'));
      const expected = b ? planeOf(b.wav, ch, length) : reference;
      if (other)
        expect(expected.subarray(0, reference.length).equals(reference), 'B must have different PCM from A').toBe(
          false,
        );
      const actual = fs.readFileSync(path.join(artifacts, tag + '.s16le'));
      expect(expected.length).toBe(length * 2);
      expect(actual.length).toBe(expected.length);
      differences.push(actual.findIndex((byte, i) => byte !== expected[i]));
    }
    record(artifacts, 'resident-reopen-' + pass + 'planes', {
      file: other ? projectB.t2(originalId) : original.file,
      frames: length,
      firstDifferentBytes: differences,
    });
    expect(differences).toEqual([-1, -1]);
    if (full) await verifyBank(pass, other, frozen[7]!);
    if (tail && pass === 'back-a-') {
      const after = await t2Lanes();
      record(artifacts, 'resident-b-after-load', { after });
      for (const lane of after) expect(lane.flags, 'outgoing voice retired before A playback').toBe(0);
    }
    if (full && automatic && !reload) {
      // After the captured file replaced T2, the missing live T9 moves
      // A01 T15/T16 one row earlier. A02's T16 is the 18th unique path.
      // PLAY is the first transport action after the route is published.
      await projectPlayback(options, [13, 14, 17]);
      const after = await snapshot('after-playing');
      expect(after.epoch).toBe(loaded.epoch);
      expect(after.draws).toBe(0);
      expect(after.counters).toEqual(loaded.counters);
      expect(after.arena.slice(0, 2)).toEqual(loaded.arena.slice(0, 2));
      expect(after.bindings).toEqual(loaded.bindings);
    }
    if (!automatic) await press('SRC');
    await trigger(2, frozen, other ? [750, 1125] : [375, 562.5], pass);
    return { loaded, frozen };
  };
  try {
    if (overflow) {
      // The last H16 link is over capacity. No partial bank may be
      // playable, and a native LOAD must recover without a reboot.
      await until(async () => (await read(state)) === 6, 20, 'capacity refusal');
      const refused = await snapshot('refused');
      expect(refused.status[1]! | 0).toBe(-102); // DK_LIVE_E_IDENTITIES
      expect(refused.counters.slice(0, 5)).toEqual([128, 0, 0, 0, 0]);
      expect(refused.counters[7]).toBe(residentLimit);
      expect(refused.arena.slice(0, 2)).toEqual([0, 0]);
      expect(refused.bindings.every((id) => id === 0)).toBe(true);
      expect(refused.routes[0]).toBe(0);
      expect(refused.draws).toBe(0);
      await reload!(1);
      const { loaded } = await restored('to-b-', refused.epoch, true);
      expect(loaded.epoch).toBeGreaterThan(refused.epoch);
      expect(loaded.transition[5]).toBe(loaded.epoch);
      return;
    }
    let { loaded, frozen } = await restored();
    const initial = { loaded, frozen };
    const visits: (0 | 1)[] = interrupt === 'resume' ? [1] : pair ? [1, 0] : [0];
    let cancelled: number[] | undefined;
    if (reload)
      for (const slot of visits) {
        const previous = loaded;
        const old = frozen;
        const tag = pair ? (slot ? 'to-b-' : 'back-a-') : '';
        if (interrupt && slot === 1) {
          const result = await interruptSave(options, (before) => reload(1, before));
          expectedDraws = result.draws;
          cancelled = result.take;
        } else if (tail && slot === 0) await reloadWhilePlaying(old);
        else await reload(slot);
        await snapshot(tag + 'returned-from-load');
        ({ loaded, frozen } = await restored(tag || 'second-', previous.epoch, slot === 1));
        if (interrupt) await checkInterruptedCard(options, slot ? 'after-b' : 'after-a', full);
        // The saved owner can change while all addresses and lengths match.
        // Require a fresh lifetime and check reuse only after publication.
        expect(loaded.projectClears).toBeGreaterThan(previous.projectClears);
        expect(loaded.transition[0]).toBeGreaterThan(previous.transition[0]!);
        expect(loaded.transition[1]).toBeGreaterThan(previous.transition[1]!);
        expect(loaded.transition[2]).toBeGreaterThan(previous.transition[2]!);
        expect(loaded.transition[3]).toBeGreaterThan(previous.transition[3]!);
        expect(loaded.transition[5]).toBe(loaded.epoch);
        if (tail && slot === 1) {
          // Only the T2 extent changes. Each allocation includes a header and
          // alignment reserve, rounded to whole 8 KiB native sample pages.
          const extent = (row: number[]) => Math.ceil((row[2]! * 4 + 96) / 8192) * 8192;
          expect(2 * (frozen[1]! - frozen[0]!)).toBe(extent(frozen));
          expect(loaded.arena[1]).toBe(previous.arena[1]! + extent(frozen) - extent(old));
        } else {
          expect(loaded.arena.slice(0, 2)).toEqual(initial.loaded.arena.slice(0, 2));
          if (pair) expect(frozen.slice(0, 2)).toEqual(initial.frozen.slice(0, 2));
        }
        expect(frozen[7]).toBeGreaterThan(old[7]!);
      }
    if (interrupt === 'resume') {
      expect(cancelled).toBeDefined();
      await saveAfterInterrupt(options, cancelled!, full);
      return;
    }
    // On legacy cards A02 T16 shares ID 17 with the A01 T2 recording. After
    // replacement at capacity it must still use its own original file.
    await press('TRIG 2', 'PTN');
    await until(async () => (await read(route)) === 2, 10, 'A02 after reload');
    const next = await snapshot('a02');
    if (automatic) expect(next.draws).toBe(expectedDraws);
    expect(next.bindings[8]).toBeGreaterThan(20);
    const other = await descriptor(next.bindings[15]!);
    expect(other[2]).toBe(9600);
    expect(other[0]).not.toBe(frozen[0]);
    await trigger(16, other, [937.5, 1312.5]);
    expect(await words(sym('sb_project_probe'))).toEqual(loaded.counters);
  } finally {
    await snapshot('final');
  }
}
