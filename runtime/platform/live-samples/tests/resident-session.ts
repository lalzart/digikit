import { expect } from 'vitest';
import { word } from '@digi/test-support';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { dspWords } from '@digi/regression/runtime/dsp-state.ts';
import { planSymbol } from '@digi/regression/runtime/runtime-plan.ts';
import { preloadCount } from './resident-card.ts';
import { liveProbe } from './sketchbook-layout.ts';
import { projectPlayback } from './project-playback.ts';

export async function residentSession(options: Parameters<typeof projectPlayback>[0]) {
  const { session, plan, artifacts, press, until } = options;
  const sym = (name: string) => planSymbol(plan, name);
  const state = sym('sb_persist');
  const live = sym('live_state');
  const kit = await word(session, 0x43165028);
  const read = (p: number) => word(session, p);
  const words = (p: number) => Promise.all(Array.from({ length: 8 }, (_, i) => read(p + i * 4)));
  const report = async (tag: string) => {
    const result = {
      state: await words(state),
      counters: await words(sym('sb_project_probe')),
      routes: await words(sym('sb_route_probe')),
      snapshots: await read(live + 36),
      arena: await words(live + liveProbe + 48),
      descriptors: await dspWords(session, sym('_sb_pins') + 16 * 32, preloadCount * 8),
      slots: await Promise.all(
        Array.from(
          { length: 32 },
          async (_, i) => (await read(kit + (i >> 4) * 0x5574 + (i % 16) * 0x450 + 0x80)) >>> 16,
        ),
      ),
    };
    record(artifacts, tag, result);
    return result;
  };
  try {
    await until(async () => (await read(state)) >= 5, 20, 'project preload');
    const ready = await report('resident-ready');
    expect(ready.state.slice(0, 3)).toEqual([5, 0, preloadCount]);
    expect(ready.counters).toEqual([128, preloadCount, expect.any(Number), preloadCount, 1, 6, 0, preloadCount]);
    expect(ready.arena[0]).toBe(preloadCount);
    expect(ready.snapshots).toBe(0);
    expect(ready.slots).toEqual(Array(32).fill(0));
    const planes = new Set<number>();
    for (let i = 0; i < preloadCount; ++i) {
      const row = ready.descriptors.slice(i * 8, (i + 1) * 8);
      expect(row[7]).toBe(i + 1);
      expect(row.slice(3, 5)).toEqual([48000, 1]);
      planes.add(row[0]!);
      planes.add(row[1]!);
    }
    expect(planes.has(0)).toBe(false);
    expect(planes.size).toBe(2 * preloadCount);
    await press('SRC');
    await projectPlayback(options);
    const done = await report('resident-done');
    expect(done.counters).toEqual(ready.counters);
    expect(done.descriptors).toEqual(ready.descriptors);
    expect(done.slots).toEqual(ready.slots);
    expect(done.snapshots).toBe(0);
    expect(done.arena.slice(0, 7)).toEqual(ready.arena.slice(0, 7));
  } finally {
    await report('resident-final');
  }
}
