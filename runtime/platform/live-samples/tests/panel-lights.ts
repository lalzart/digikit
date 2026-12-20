import { expect } from 'vitest';
import { MS, stepWithProgress, word, type Session } from '@digi/test-support';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { shot } from '@digi/regression/runtime/fx-shot.ts';

// Capture the firmware's panel stream alongside each OLED. The color byte
// alone cannot establish brightness on a physical Digitakt.
export async function verifyPanelLights(p: {
  session: Session;
  artifacts: string;
  panel: number;
  live: number;
  press: (key: string, held?: string) => Promise<void>;
  move: (key: string, field: number, target: number) => Promise<void>;
}) {
  const { session, artifacts, panel, live, press, move } = p;
  const wait = (ms: number) => stepWithProgress(session.client, ms * MS);
  const snap = async (tag: string, ms = 90) => {
    await wait(ms);
    const led = Buffer.from((await session.leds()).leds, 'hex');
    const result = {
      sampling: led[7], record: led[9], trigs: [...led.subarray(25, 41)],
      mode: await word(session, panel), phase: await word(session, live + 12),
      error: (await word(session, panel + 76)) | 0,
      frame: await shot(session, artifacts, tag),
    };
    record(artifacts, tag, result);
    return result;
  };
  const idle = await snap('idle');
  await press('YES');
  const empty = await snap('destinations');
  await press('TRIG 9');
  const assigned = await snap('assigned');
  await press('YES');
  const linked = await snap('linked');
  await press('NO');
  const cancelled = await snap('cancelled');
  await move('ENC F', panel + 96, 1);
  await press('SONG', 'FUNC');
  const rec = await snap('capture', 160);
  const progress = await snap('progress', 300);
  await press('SONG', 'FUNC');
  const ready = await snap('ready', 280);
  await press('SRC');
  const exit = await snap('exit');
  await press('RECORD');
  const grid = await snap('grid');
  await press('RECORD');
  const released = await snap('released');
  expect(idle.phase).toBe(0);
  expect(empty.mode).toBe(3);
  expect(empty.trigs).toContain(0x7a);
  expect(assigned).toMatchObject({ mode: 0, error: 0 });
  expect(linked.trigs[8]).toBe(0x21);
  expect(linked.frame).not.toBe(empty.frame);
  expect(cancelled.trigs).toEqual(idle.trigs);
  for (const sample of [rec, progress])
    expect(sample).toMatchObject({ phase: 2, sampling: 0x11, record: idle.record, error: 0 });
  expect(progress.frame).not.toBe(rec.frame);
  // Untouched keys start at zero in the decoder. The firmware explicitly
  // writes 0x01 (off) when a pulse expires or the stock grid closes.
  expect([0, 1]).toContain(idle.sampling);
  expect(ready).toMatchObject({ phase: 0, sampling: 1, error: 0 });
  expect(exit.sampling).toBe(1);
  expect(grid.record).toBe(0x11);
  expect(released).toMatchObject({ sampling: 1, record: 1 });
}
