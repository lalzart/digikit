import path from 'node:path';
import { expect } from 'vitest';
import { MS, stepWithProgress, word, type Session } from '@digi/test-support';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { dspBytes, dspWords } from '@digi/regression/runtime/dsp-state.ts';
import { planSymbol, type RuntimePlan } from '@digi/regression/runtime/runtime-plan.ts';
import { allFinite, peak, readCapture, tone } from '../../../../modules/machine/digikit/shot/tests/shot-support.ts';

interface PlaybackCase {
  session: Session;
  plan: RuntimePlan;
  artifacts: string;
  press(key: string, held?: string): Promise<void>;
  until(check: () => Promise<boolean>, ms: number, label: string): Promise<void>;
}

// All fixture tones occupy distinct bins in a 256-frame window at 48 kHz.
// Estimate onset against the local sustained level so the other track's
// ringing tail cannot be mistaken for a new note by a peak detector.
const notes = [
  [375, 562.5],
  [937.5, 1312.5],
] as const;
const tail = [1875, 2250] as const;
function measure(x: Float32Array, edge: number, pattern: 0 | 1, ch: 0 | 1) {
  const hz = notes[pattern][ch];
  const other = notes[pattern ^ 1]![ch];
  const level = (frequency: number) => tone(x, frequency, edge + 1024, edge + 2048);
  const amplitude = level(hz);
  let onsetFrames: number | null = null;
  let staleAttack = 0;
  for (let t = Math.max(edge - 960, 128); t <= edge + 1440; t += 16) {
    staleAttack = Math.max(staleAttack, tone(x, other, t - 128, t + 128));
    if (onsetFrames === null && tone(x, hz, t - 128, t + 128) > amplitude * 0.5) {
      onsetFrames = t - edge;
    }
  }
  return {
    hz,
    amplitude,
    referenceFrame: edge,
    onsetFrame: onsetFrames === null ? null : edge + onsetFrames,
    onsetFrames,
    wrongPattern: level(other),
    staleAttack,
    oppositeChannel: level(notes[pattern][ch ^ 1]!),
    tailBefore: tone(x, tail[ch], edge - 2048, edge - 1024),
    tailAfter: level(tail[ch]),
  };
}

/** One uninterrupted PLAY. Queue with the panel, then observe the very next
 * wrap regardless of whether the new kit arrived. Waiting for the desired
 * routing before measuring would let a missed first trig pass. */
export async function projectPlayback(
  { session, plan, artifacts, press, until }: PlaybackCase,
  rows: readonly [number, number, number] = [14, 15, 16],
) {
  const read = (address: number) => word(session, address);
  const advance = (ms: number) => stepWithProgress(session.client, ms * MS);
  const project = await read(0x44f370a0);
  const kit = await read(0x43165028);
  const pattern = await read(0x4316501c);
  const clock = planSymbol(plan, 'live_clock');
  const route = planSymbol(plan, 'sb_route_probe');
  const pins = planSymbol(plan, '_sb_pins') + 16 * 32;
  const descriptors = await Promise.all(rows.map((i) => dspWords(session, pins + 32 * i, 8)));
  const rawStep = async () => (await read(0x43164f98)) >>> 16;
  const transitions: unknown[] = [];
  // A second pass through the pattern cannot rescue a missed event. Bound
  // each wait well below the following occurrence of that same step.
  const step = (value: number, pollMs: number, limitMs: number, label: string, trace = false) => {
    let elapsed = 0;
    return until(
      async () => {
        if (elapsed > limitMs) throw new Error('Missed ' + label);
        elapsed += pollMs;
        if (trace) transitions.push({ label, tick: await read(0x40966500), ...(await native()) });
        return (await rawStep()) === value && (await read(clock + 8)) === 1;
      },
      pollMs,
      label,
    );
  };
  const native = async () => ({
    index: await read(project + 0x138),
    pattern: await read(0x4316501c),
    kit: await read(0x43165028),
    step: await rawStep(),
    probe: await Promise.all(Array.from({ length: 8 }, (_, i) => read(route + i * 4))),
  });
  const slots = async (k: number) => Promise.all([14, 15].map(async (t) => (await read(k + t * 0x450 + 0x80)) >>> 16));
  const setup = {
    initial: await native(),
    descriptors,
    lengths: await Promise.all([0, 1].map(async (i) => (await read(pattern + 0x1db8c * i + 0x1db74)) >>> 16)),
    slots: await Promise.all([slots(kit), slots(kit + 0x5574)]),
  };
  record(artifacts, 'project-setup', setup);
  expect(setup.initial.index).toBe(0);
  expect(setup.lengths).toEqual([4, 4]);
  expect(setup.slots).toEqual([
    [0, 0],
    [0, 0],
  ]);

  const file = path.join(artifacts, 'project-playback.wav');
  const floats = async () => (await session.client.call<{ samples: number }>('pcm.tap', { action: 'report' })).samples;
  await session.client.call('pcm.tap', { action: 'start' });
  await session.client.call('pcm.tap', { action: 'capture', path: file });
  const base = await floats();
  const snapshot = async (expected: 0 | 1, label: string) => {
    const frame = Math.floor(((await floats()) - base) / 2);
    // The observer's native sample tick gives the actual step edge even
    // when the panel tap or the wait below ends between DSP blocks.
    const edgeTick = await read(clock + 32);
    const age = ((await read(0x40966500)) - edgeTick) >>> 0;
    const voices = await dspBytes(session, 0x2412cc + 28 * 0x1d8, 4 * 0x1d8);
    const voice = (i: number) => ({
      ptr: voices.readUInt32LE(i * 0x1d8),
      frames: voices.readUInt32LE(i * 0x1d8 + 392),
      phase: voices.readUInt32LE(i * 0x1d8 + 436),
    });
    const hit = {
      expected,
      label,
      frame,
      edgeTick,
      age,
      edge: frame - age,
      ...(await native()),
      t15: [voice(0), voice(1)],
      t16: [voice(2), voice(3)],
    };
    record(artifacts, 'project-' + label, hit);
    return hit;
  };
  const hits: Awaited<ReturnType<typeof snapshot>>[] = [];
  try {
    await press('PLAY');
    await step(1, 5, 150, 'PLAY step 1');
    hits.push(await snapshot(0, 'a01-start'));
    for (const target of [1, 0] as const) {
      await press('TRIG ' + (target + 1), 'PTN');
      for (const kind of ['first', 'steady']) {
        const label = 'a0' + (target + 1) + '-' + kind;
        // At 120 BPM the last step lasts 125 ms. Native 0 means panel 4.
        const trace = kind === 'first';
        await step(0, trace ? 8 : 30, 450, label + ' last step', trace);
        await step(1, 4, 180, label + ' downbeat', trace);
        // The OS can prepare step 1 ~20 ms ahead of its audible attack.
        if (trace) {
          for (let ms = 0; ms < 35; ms += 5) {
            await advance(5);
            transitions.push({ label, tick: await read(0x40966500), ...(await native()) });
          }
        } else await advance(35);
        hits.push(await snapshot(target, label));
      }
    }
    await advance(45);
  } catch (error) {
    record(artifacts, 'project-interrupted', { hits, state: await native() });
    throw error;
  } finally {
    await session.client.call('pcm.tap', { action: 'capture_stop' });
    record(artifacts, 'project-transitions', transitions);
    await press('STOP');
    await press('STOP');
  }

  const { l, r } = readCapture(file);
  // The first native step starts immediately, but subsequent native edges
  // can lead the audio clock. Anchor each channel to its first PCM attack,
  // never to the switch itself. The fixture plays 4 sixteenths at 120 BPM.
  const start = hits[0]!.edge;
  const first = [measure(l, start, 0, 0), measure(r, start, 0, 1)];
  const results = hits.map((hit, i) => ({
    ...hit,
    channels: [l, r].map((signal, ch) =>
      measure(signal, (first[ch]!.onsetFrame ?? start) + 24000 * i, hit.expected, ch as 0 | 1),
    ),
  }));
  record(artifacts, 'project-playback', { frames: l.length, peaks: [l, r].map((x) => peak(x, 0, x.length)), results });
  expect(allFinite(l) && allFinite(r)).toBe(true);
  for (const [i, hit] of results.entries()) {
    const { label, expected } = hit;
    expect(hit, label).toMatchObject({
      index: expected,
      pattern: pattern + expected * 0x1db8c,
      kit: kit + expected * 0x5574,
      step: 1,
    });
    expect(hit.age, label).toBeLessThan(6000);
    expect(hit.probe[0], label).toBe(expected + 1);
    const descriptor = descriptors[expected + 1]!;
    for (const [ch, m] of hit.channels.entries()) {
      const channel = label + (ch ? ' R' : ' L');
      expect(hit.t16[ch], channel).toMatchObject({ ptr: descriptor[ch], frames: descriptor[2] });
      expect(m.amplitude, channel).toBeGreaterThan(Math.max(0.0001, 5 * m.wrongPattern, 5 * m.oppositeChannel));
      expect(m.staleAttack, channel + ' wrong note at the attack').toBeLessThan(m.amplitude * 0.5);
      expect(m.onsetFrames, channel).not.toBeNull();
      expect(Math.abs(m.onsetFrames!), channel + ' within 2 ms of expected downbeat').toBeLessThanOrEqual(96);
      if (!i) continue;
      expect(m.tailBefore, channel + ' outgoing T15').toBeGreaterThan(0.00005);
      expect(m.tailAfter, channel + ' ringing T15').toBeGreaterThan(m.tailBefore * 0.3);
      if (label.endsWith('-first')) {
        const steady = results[i + 1]!.channels[ch]!;
        expect(
          Math.abs(m.onsetFrames! - steady.onsetFrames!),
          channel + ' onset within 2 ms of repeat',
        ).toBeLessThanOrEqual(96);
        expect(Math.abs(m.amplitude / steady.amplitude - 1), channel + ' first hit level').toBeLessThan(0.25);
      }
    }
  }
}
