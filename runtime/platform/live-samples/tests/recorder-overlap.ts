import { takeAddress } from './sketchbook-layout.ts';
import fs from 'node:fs';
import path from 'node:path';
import { createHash } from 'node:crypto';
import { expect } from 'vitest';
import type { DkSession } from '@digi/dk-session';
import { emulatorClock, word, stepWithProgress, MS } from '@digi/test-support';
import type { PatchedSession } from '@digi/regression/test-runtime.ts';
import { record } from '@digi/regression/runtime/artifacts.ts';
import type { RuntimePlan } from '@digi/regression/runtime/runtime-plan.ts';
import { withPausedFxProtocol } from '@digi/regression/runtime/paused-fx-protocol.ts';
import { serviceSymbol } from '@digi/regression/runtime/service-symbols.ts';
import { dspBytes } from '@digi/regression/runtime/dsp-state.ts';
import {
  wav,
  trackApi,
  trackRecord,
  readCapture,
  tone,
} from '../../../../modules/machine/digikit/shot/tests/shot-support.ts';

export function overlapCard(artifacts: string) {
  const dir = process.env.SKETCHBOOK_COMPANIONS;
  if (!dir) throw new Error('SKETCHBOOK_COMPANIONS must contain the packed modules, services and DT2 port');
  const selection = ['modules/shot.dkm', 'modules/track-select.dkm'];
  const names = [...selection, 'services/machines.dks', 'services/samples.dks', 'ports/dt2-1.17.dkport'];
  const modules = names.map((name) => ({ name, file: path.join(dir, path.basename(name)) }));
  const file = path.join(artifacts, 'companion.wav');
  fs.writeFileSync(file, wav(0.05, [1500, 2250]));
  const inputs = [...modules, { name: 'modules/sketchbook.dkm', file: process.env.SKETCHBOOK_DKM! }];
  record(
    artifacts,
    'module-inputs',
    Object.fromEntries(
      inputs.map(({ name, file }) => [name, createHash('sha256').update(fs.readFileSync(file)).digest('hex')]),
    ),
  );
  return { modules, selection, drive: [{ name: 'companion.wav', file }] };
}

interface OverlapCase {
  runtime: Pick<PatchedSession, 'session'>;
  plan: RuntimePlan;
  artifacts: string;
  live: number;
  clock: number;
  panel: number;
  press(key: string, held?: string): Promise<void>;
  move(key: string, address: number, value: number): Promise<void>;
  until(check: () => Promise<boolean>, ms: number, label: string): Promise<void>;
}
export async function testRecorderOverlap({
  runtime,
  plan,
  artifacts,
  live,
  clock,
  panel,
  press,
  move,
  until,
}: OverlapCase) {
  const { session } = runtime;
  const sdk = (dk: DkSession) => trackApi({ dk, clock: emulatorClock(session) });
  expect(await withPausedFxProtocol(runtime, (dk) => sdk(dk).add('/companion'))).toBe(0);
  await until(
    async () => {
      const state = await withPausedFxProtocol(runtime, (dk) => sdk(dk).status(0));
      expect(state.state).toBeGreaterThanOrEqual(0);
      return state.state === 3;
    },
    25,
    'SHOT pool entry loads',
  );
  const records = await serviceSymbol(runtime, plan, 'samples', 'DKRT_SMP_RECORDS');
  const companionSource = fs.readFileSync(path.join(artifacts, 'companion.wav')).subarray(44);
  const read = (address: number) => word(session, address);
  const phase = () => read(live + 12);
  const generation = () => read(live + 20);
  const rawStep = async () => (await read(0x43164f98)) >>> 16;
  const advance = (ms: number) => stepWithProgress(session.client, ms * MS);
  const atStep = (number: number) => until(async () => (await rawStep()) === number, 5, 'reach step ' + number);
  const sha = (b: Buffer) => createHash('sha256').update(b).digest('hex');

  async function verifyPlanes(bases: number[], pcm: Buffer, bigEndian: boolean) {
    const hashes: string[] = [];
    for (const [ch, base] of bases.entries()) {
      const expected = Buffer.alloc(pcm.length / 2);
      for (let i = 0; i < expected.length / 2; ++i) {
        const offset = i * 4 + ch * 2;
        expected.writeInt16LE(bigEndian ? pcm.readInt16BE(offset) : pcm.readInt16LE(offset), i * 2);
      }
      for (let i = 0; i < expected.length; i += 32768) {
        const chunk = expected.subarray(i, i + 32768);
        expect((await dspBytes(session, base + i, chunk.length)).equals(chunk), 'DSP sample bytes').toBe(true);
      }
      hashes.push(sha(expected));
    }
    return hashes;
  }
  async function companion(label: string) {
    const row = await trackRecord(session, records, 0);
    expect(row).toMatchObject({ unknown: 0, ready: 1, frames: 2400, channels: 2, rate: 48000 });
    const bases = [row.baseL!, row.baseR!].map((n) => 0x80000000 + 4 * (n - 0x10000000));
    const value = { row, bases, hashes: await verifyPlanes(bases, companionSource, false) };
    record(artifacts, 'companion-' + label, value);
    return value;
  }
  const independent = await companion('before');
  const swapped = process.env.SKETCHBOOK_SWAP_TAKES === '1';
  const low = [375, 562.5],
    high = [937.5, 1312.5];
  const aHz = swapped ? high : low,
    bHz = swapped ? low : high;
  async function source(label: string, frames: number, hz: number[]) {
    const pcm = Buffer.from(wav(frames / 48000, hz).subarray(44)).swap16();
    const file = path.join(artifacts, label + '.pcm');
    fs.writeFileSync(file, pcm);
    await session.client.call('recorder.model', { file });
    return pcm;
  }
  async function take(id: number, pcm: Buffer) {
    const at = takeAddress(live, id);
    expect(await read(at)).toBe(2); // LV_READY
    const slot = await read(at + 16);
    const frames = await read(at + 52);
    expect(frames).toBe(pcm.length / 4);
    const header = await dspBytes(session, 0x257810 + slot * 20, 20);
    const bases = [0, 4].map((i) => 0x8422b9c8 + header.readUInt32LE(i));
    return { id, slot, frames, bases, hashes: await verifyPlanes(bases, pcm, true) };
  }
  async function readers(label: string, bases: number[]) {
    const rows = [];
    for (let lane = 0; lane < 2; ++lane) {
      const v = await dspBytes(session, 0x2412cc + lane * 0x1d8, 0x1bc);
      const work = Array.from({ length: 64 }, (_, i) => v.readFloatLE(4 + i * 4));
      rows.push({
        pointer: v.readUInt32LE(0),
        active: v[0x1b8],
        phase: v.readUInt32LE(0x1b4),
        finite: work.every(Number.isFinite),
        nonzero: work.some((x) => x !== 0),
      });
    }
    record(artifacts, 'readers-' + label, { bases, rows });
    expect(rows.map((r) => r.pointer)).toEqual(bases);
    expect(rows.every((r) => r.active && r.finite && r.nonzero)).toBe(true);
    return rows;
  }
  // Keep A long enough for the very same note to span the recording and publication of B.
  const a = await source('take-a', 48000, aHz);
  await move('ENC D', panel + 88, 3); // LEN 8
  await move('ENC F', panel + 96, 1); // NOW
  await press('SONG', 'FUNC');
  expect(await phase()).toBe(2);
  await until(async () => (await phase()) === 0, 50, 'publish A');
  expect(await read(live + 40)).toBe(1);
  const first = await take(await generation(), a);
  record(artifacts, 'take-a', first);
  await press('YES');
  await press('TRIG 1'); // assign BUF1 to stock ONESHOT on T1
  expect((await read(panel + 76)) | 0).toBe(0);
  const b = await source('take-b', 6000, bHz);
  await move('ENC D', panel + 88, 0); // LEN 1
  await move('ENC F', panel + 96, 2);
  await move('ENC G', panel + 214, 13);
  await press('PLAY');
  await until(async () => (await read(clock + 8)) === 1, 20, 'native sequencer clock');
  await atStep(4);
  await press('SONG', 'FUNC');
  expect(await phase()).toBe(1);
  await press('SRC'); // close Sketch and send the following presses to the stock track
  const oldPointers = first.bases;
  const file = path.join(artifacts, 'replacement-output.wav');
  await session.client.call('pcm.tap', { action: 'start' });
  await session.client.call('pcm.tap', { action: 'capture', path: file });
  const floats = async () => (await session.client.call<{ samples: number }>('pcm.tap', { action: 'report' })).samples;
  const start = await floats();
  const frame = async () => ((await floats()) - start) / 2;
  const mark: Record<string, number> = {};
  let second: Awaited<ReturnType<typeof take>>;
  const key = session.key('TRIG 1');
  try {
    await atStep(12);
    expect(await phase()).toBe(1);
    mark.note = await frame();
    await session.client.inputButton(key, true);
    await advance(35);
    const old = await readers('before', oldPointers);
    await until(async () => (await phase()) === 2, 3, 'STEP starts B');
    expect(await rawStep()).toBe(13);
    mark.record = await frame();
    expect(await generation()).toBe(first.id);
    expect(await companion('during')).toEqual(independent);
    await advance(55);
    expect(await phase()).toBe(2);
    const during = await readers('during', oldPointers);
    expect(during[0]!.phase).not.toBe(old[0]!.phase);
    mark.during = await frame();
    await until(async () => (await phase()) === 0, 5, 'publish B');
    mark.published = await frame();
    expect(await read(live + 40)).toBe(2);
    expect(await generation()).not.toBe(first.id);
    second = await take(await generation(), b);
    record(artifacts, 'take-b', second);
    expect(second.slot).not.toBe(first.slot);
    // Intervals of all six sample planes must be disjoint.
    const ranges = [first, second, { bases: independent.bases, frames: independent.row.frames! }]
      .flatMap(({ bases, frames }) => bases.map((base) => [base, base + frames * 2] as const))
      .sort((x, y) => x[0] - y[0]);
    for (let i = 1; i < ranges.length; ++i) expect(ranges[i]![0]).toBeGreaterThanOrEqual(ranges[i - 1]![1]);
    expect(await take(first.id, a)).toEqual(first);
    await advance(55);
    const after = await readers('after-publish', oldPointers);
    expect(after[0]!.phase).not.toBe(during[0]!.phase);
    mark.oldEnd = await frame();
    await session.client.inputButton(key, false);
    await advance(20);
    mark.retrigger = await frame();
    await session.client.inputButton(key, true);
    await advance(40);
    await readers('after-retrigger', second.bases);
    await advance(40);
    mark.end = await frame();
  } finally {
    await session.client.call('pcm.tap', { action: 'capture_stop' });
    await session.client.inputButton(key, false);
    record(artifacts, 'audio-markers', mark);
  }
  expect(await companion('after')).toEqual(independent);
  const capture = readCapture(file);
  expect(capture.l.every(Number.isFinite) && capture.r.every(Number.isFinite)).toBe(true);
  const levels = (from: number, to: number) =>
    [...aHz, ...bHz].map((hz) => Math.max(tone(capture.l, hz, from, to), tone(capture.r, hz, from, to)));
  const measurements = [
    { name: 'recording B', values: levels(mark.record! + 256, mark.during!), which: 0 },
    { name: 'B published, held A', values: levels(mark.published! + 256, mark.oldEnd!), which: 0 },
    { name: 'retrigger B', values: levels(mark.retrigger! + 960, mark.end!), which: 2 },
  ];
  record(artifacts, 'output-tones', measurements);
  for (const { name, values, which } of measurements) {
    const wanted = Math.min(values[which]!, values[which + 1]!);
    const other = (which + 2) % 4;
    expect(wanted, name).toBeGreaterThan(0.002);
    expect(Math.max(values[other]!, values[other + 1]!), name).toBeLessThan(wanted * 0.15);
  }
  const events = await session.client.call<{ events: { event: string; tick: number }[] }>('recorder.report');
  const starts = events.events.filter((e) => e.event === 'record');
  expect(starts.length).toBe(1);
  record(artifacts, 'overlap-result', {
    runtime: plan.output!.syx_sha256,
    aHz,
    bHz,
    first,
    second,
    independent,
    starts,
    mark,
    measurements,
  });
}
