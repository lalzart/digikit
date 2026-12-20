import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { expect } from 'vitest';
import { word } from '@digi/test-support';
import { fileHashHex } from '@digi/dk-session';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { overlayArgs, plusdriveBinary, storeList } from '@digi/regression/runtime/card-store.ts';
import { dspWords, frames as dspFrames } from '@digi/regression/runtime/dsp-state.ts';
import { planSymbol } from '@digi/regression/runtime/runtime-plan.ts';
import { allFinite, peak, readCapture, tone } from '../../../../modules/machine/digikit/shot/tests/shot-support.ts';
import { verifyFrozenFile } from './frozen-file.ts';
import { failSavedLink } from './save-recovery.ts';
import type { restoreTrial } from './restore-reboot.ts';
import { fullMapCount, preloadCount, residentTone } from './resident-card.ts';
import { liveProbe, residentLimit } from './sketchbook-layout.ts';

type Recording = Parameters<typeof restoreTrial>[0] & {
  move(key: string, field: number, value: number): Promise<void>;
};

// The native menu can disappear before either the scanner or the
// DSP has finished. Record actual progress, including failures before
// any take was published. Only the published A01 route is playable.
export async function waitForBank(options: Recording, tag: string, count: number) {
  const { session, plan, live, until, artifacts } = options;
  const state = planSymbol(plan, 'sb_persist');
  const counters = planSymbol(plan, 'sb_project_probe');
  const route = planSymbol(plan, 'sb_route_probe');
  const read = (addr: number) => word(session, addr);
  const sample = async () => {
    const stats = async (base: number, n: number) =>
      Promise.all(Array.from({ length: n }, (_, i) => read(base + 4 * i)));
    return {
      frame: await dspFrames(session),
      epoch: await read(live),
      status: await stats(state, 8),
      counters: await stats(counters, 8),
      transition: await stats(planSymbol(plan, 'sb_transition_probe'), 6),
      arena: await stats(live + liveProbe + 48, 7),
      route: await read(route),
    };
  };
  const progress = [await sample()];
  try {
    // Check the two halves separately on larger banks. Each bounded
    // wait must see its own milestone and a failed restore stops both.
    const failed = async () =>
      (await read(state)) === 6 && (await read(planSymbol(plan, 'sb_transition_probe') + 16)) === 0;
    for (let n = 64; n < count; n += 64) {
      await until(
        async () => (await read(counters + 12)) >= n || (await failed()),
        20,
        'restore first ' + n + ' recordings',
      );
      progress.push(await sample());
      expect(progress.at(-1)!.status[0], 'restore failed before halfway').not.toBe(6);
    }
    await until(
      async () => ((await read(state)) === 5 && (await read(route)) === 1) || (await failed()),
      20,
      'full A01 ready',
    );
    expect(await read(state), 'restore failed before route publication').toBe(5);
  } finally {
    progress.push(await sample());
    record(artifacts, tag + '-progress', progress);
  }
}

// A01 and A02 share the original T2 and T9 takes. A live assignment
// detaches A01 T9. A freeze replaces A01 T2. Both old files must survive.
async function verifyLinks(
  { session, artifacts, card }: Recording,
  image: string,
  file: string,
  frames: number,
  full: boolean,
) {
  const device = session.options.device;
  const maps = async (base: string) => {
    const { entries } = await storeList(base, device);
    const names = entries
      .filter((e) => !e.dir && e.path.startsWith('sketchbook/links/'))
      .map((e) => e.path)
      .sort();
    expect(names).toHaveLength(full ? fullMapCount : preloadCount === 32 ? 3 : 2);
    const pages = names.map((name) =>
      execFileSync(plusdriveBinary(), ['store', 'ls', base, ...overlayArgs(base), '--device', device, '--cat', name]),
    );
    return { names, pages };
  };
  const before = await maps(card),
    after = await maps(image);
  expect(after.names).toEqual(before.names);
  const a = after.pages[0]!,
    b = after.pages[1]!;
  const ids = (bytes: Buffer) => Array.from({ length: 16 }, (_, i) => bytes.readUInt32BE(64 + 28 * i));
  const audio = execFileSync(plusdriveBinary(), ['fs', 'cat', image, file, ...overlayArgs(image)]);
  const hash = parseInt(fileHashHex(audio).slice(0, 8), 16);
  record(artifacts, 'resident-links', { names: after.names, a01: ids(a), a02: ids(b), file, hash });
  expect(b.equals(before.pages[1]!), 'unchanged A02').toBe(true);
  for (let i = 2; i < before.pages.length; i++)
    expect(after.pages[i]!.equals(before.pages[i]!), before.names[i]).toBe(true);
  const id = (full ? residentLimit : preloadCount) + 1;
  expect(a.readUInt32BE(16)).toBe(id);
  expect(a.readUInt32BE(20)).toBeGreaterThan(before.pages[0]!.readUInt32BE(20));
  const expected = Buffer.from(before.pages[0]!);
  a.copy(expected, 16, 16, 24); // high-water mark and revision checked above
  expected.fill(0, 64 + 28 * 8, 64 + 28 * 9);
  // The original and replacement on T2 both originate on A01 BUF 1.
  expected.writeUInt32BE(id, 92);
  expected.writeUInt32BE(frames, 96);
  expected.writeUInt32BE(hash, 100);
  expect(a.equals(expected), 'only T2 and T9 change in A01').toBe(true);
  const files = (source: string) =>
    execFileSync(plusdriveBinary(), ['fs', 'ls', source, ...overlayArgs(source)])
      .toString()
      .split('\n')
      .filter((x) => x.startsWith('Sketchbook/'));
  const original = files(card);
  const saved = files(image);
  expect(saved).toHaveLength(original.length + 1);
  expect(saved).toEqual(expect.arrayContaining(original));
}

/** Starts stopped on A01 with the panel closed. The full-card case
 * replaces the exclusive T2 link created by the first recording. */
export async function residentRecording(options: Recording, full = false) {
  const { session, plan, artifacts, card, live, panel, press, phase, slots, until, move, save, listen } = options;
  const sym = (name: string) => planSymbol(plan, name);
  const read = (p: number) => word(session, p);
  const words = (p: number, n: number) => Promise.all(Array.from({ length: n }, (_, i) => read(p + 4 * i)));
  const state = sym('sb_persist'),
    pins = sym('_sb_pins'),
    route = sym('sb_route_probe');
  const count = full ? residentLimit : preloadCount;
  const resident = () => dspWords(session, pins + 16 * 32, count * 8);
  if (full) await waitForBank(options, 'resident-write', count);
  const previous = await resident();
  const report = async (tag: string) => {
    const status = await words(state, 24);
    const bytes = Buffer.alloc(64);
    status.slice(8).forEach((n, i) => bytes.writeUInt32BE(n, 4 * i));
    const info = {
      phase: await phase(),
      result: (await read(live + 16)) | 0,
      error: (await read(panel + 76)) | 0,
      buffer: await read(live + 20),
      frozen: await read(live + 48),
      snapshots: await read(live + 36),
      save: status.slice(0, 8),
      file: bytes.toString('ascii').split('\0')[0]!,
      arena: await words(live + liveProbe + 48, 7),
      routes: await words(route, 8),
      counters: await words(sym('sb_project_probe'), 8),
      slots: [await slots(2), await slots(9)],
      descriptor: await dspWords(session, pins, 8),
      live: await dspWords(session, sym('_ex_live'), 8),
    };
    record(artifacts, 'resident-' + tag, info);
    return info;
  };
  const before = await report('before-record');
  try {
    if (full) {
      expect(before.counters).toEqual([128, count, expect.any(Number), count, 1, 6, 0, count]);
      expect(before.arena[0]).toBe(count);
      expect(await read(panel + 72)).toBe(0);
      expect(new Set(previous.filter((_, i) => i % 8 === 7)).size).toBe(count);
      const { wav, frames } = residentTone(32);
      const last = previous.slice(-8);
      expect(last.slice(2, 5)).toEqual([frames, 48000, 1]);
      for (const ch of [0, 1]) {
        const tag = 'full-h16-' + ch;
        await save(tag, last[ch]!, frames);
        const plane = fs.readFileSync(path.join(artifacts, tag + '.s16le'));
        expect(plane.length).toBe(frames * 2);
        for (let i = 0; i < frames; i++) expect(plane.readInt16LE(2 * i)).toBe(wav.readInt16BE(64 + 4 * i + 2 * ch));
      }
    }
    await press('SONG');
    await move('ENC C', panel + 84, 0); // preserve both test tones independently
    await move('ENC D', panel + 88, 2); // four steps
    await move('ENC F', panel + 96, 1); // NOW
    await press('SRC');
    // Starting transport during a capture cancels it. Record an entire
    // loop from the running sequencer, including the outgoing last step.
    await press('PLAY');
    await press('SONG', 'FUNC');
    expect(await phase()).toBe(2);
    await until(async () => (await phase()) === 0, 10, 'MAIN published');
    const captured = await report('captured');
    await press('STOP');
    await press('STOP');
    const hdr = captured.live,
      frames = hdr[2]!;
    expect(captured.buffer).toBeGreaterThan(0);
    expect(frames).toBe(24000);
    expect(captured.arena[0]).toBe(count + 1);
    expect(captured.buffer).toBe(count + 1);
    const levels = [];
    for (const ch of [0, 1]) {
      await save('recorded' + ch, hdr[ch]!, frames);
      const pcm = fs.readFileSync(path.join(artifacts, 'recorded' + ch + '.s16le'));
      const x = Float32Array.from({ length: frames }, (_, i) => pcm.readInt16LE(2 * i) / 32768);
      const strongest = (hz: number) => {
        let level = 0;
        for (let i = 0; i + 1024 <= frames; i += 512) level = Math.max(level, tone(x, hz, i, i + 1024));
        return level;
      };
      levels.push({ t16: strongest(ch ? 562.5 : 375), t15: strongest(ch ? 2250 : 1875) });
    }
    record(artifacts, 'resident-main-tones', levels);
    for (const level of levels) expect(Math.min(level.t15, level.t16)).toBeGreaterThan(0.0001);
    const trigger = async (track: number, tag: string) => {
      const voices = await listen(track, tag);
      const { l, r } = readCapture(path.join(artifacts, tag + '.wav'));
      const peaks = [l, r].map((x) => peak(x, 0, x.length));
      record(artifacts, tag + '-audio', { voices, peaks });
      for (const ch of [0, 1]) expect(voices[ch]).toMatchObject({ ptr: hdr[ch], frames });
      expect(allFinite(l) && allFinite(r)).toBe(true);
      expect(Math.min(...peaks)).toBeGreaterThan(0.0001);
    };
    await press('SONG');
    await press('YES');
    await press('TRIG 9');
    await report('assigned');
    await press('SRC');
    await trigger(9, 'resident-live-t9');
    await press('SONG');
    await press('YES', 'FUNC');
    await until(async () => (await phase()) === 0, 10, 'freeze acknowledged');
    const held = await report('held');
    expect(held.descriptor).toEqual(hdr);
    expect(held.frozen).toBe(captured.buffer);
    await press('TRIG 2');
    await report('placed');
    if (full && process.env.SKETCHBOOK_SAVE_CUT === 'link') await failSavedLink(options, hdr[7]!, frames, count + 1);
    await until(
      async () => {
        const s = await read(state);
        return (s === 4 && ((await read(state + 12)) & 2) !== 0) || s >= 6;
      },
      20,
      'A01 T2 committed',
    );
    const saved = await report('saved');
    const id = count + 1;
    expect(saved.save.slice(0, 3)).toEqual([4, 0, id]);
    expect(saved.file).toMatch(/^Sketchbook\/[A-Z0-9_]+-A01-BUF1-[0-9A-F]{8}$/);
    expect(saved.file.slice(-8)).toBe(id.toString(16).toUpperCase().padStart(8, '0'));
    const image = await verifyFrozenFile(session, card, artifacts, hdr[7]!, frames, saved.file, 'resident-saved-card');
    await verifyLinks(options, image, saved.file, frames, full);
    await press('SRC');
    for (const i of [1, 0]) {
      await press('TRIG ' + (i + 1), 'PTN');
      await until(async () => (await read(route)) === i + 1, 10, 'resident pattern ' + (i + 1));
    }
    await trigger(2, 'resident-frozen-t2');
    if (full) {
      // T2 was the second file restored. The replacement reuses the
      // directory entry but must keep its separate live descriptor.
      await until(async () => (await read(live + liveProbe + 48)) === count, 10, 'exclusive T2 released');
      expect(await read(live + liveProbe + 41 * 4)).toBe(previous[15]);
      previous.fill(0, 8, 16);
    }
    const back = await report('returned');
    expect(back.descriptor).toEqual(hdr);
    expect(back.snapshots).toBe(1);
    expect(back.slots).toEqual([0, 0]);
    expect(back.arena.slice(0, 2)).toEqual((full ? before : captured).arena.slice(0, 2));
    expect(back.arena.slice(5)).toEqual(before.arena.slice(5));
    expect(await resident()).toEqual(previous);
  } finally {
    await report('write-final');
  }
}
