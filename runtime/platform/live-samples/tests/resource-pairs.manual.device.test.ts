// Offline check of completed resource-bench runs. Stock boots a different
// project, so it cannot serve as the T1 reference for either comparison.
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { describe, expect, test } from 'vitest';
import { alignedCompare, readPcm } from '@digi/regression/runtime/pcm-files.ts';

const root = process.env.SB_BENCH_PAIRS;

function windowData(mode: 'disabled' | 'enabled', tag: string) {
  const dir = join(root!, mode);
  const json = (name: string) => JSON.parse(readFileSync(join(dir, name + '.json'), 'utf8'));
  const result = json(tag + '-result');
  expect(result).toMatchObject({ mode, tag, dspBlocks: 450, missing: 0, underruns: 0, stalls: 0 });
  for (const n of [result.cfBusyPercent, result.dspBusyPerBlock]) {
    expect(Number.isFinite(n)).toBe(true);
    expect(n).toBeGreaterThan(0);
  }
  const before = json(tag + '-before');
  const after = json(tag + '-after');
  const image = before.firmware.syx_sha256;
  expect(image).toMatch(/^[0-9a-f]{64}$/);
  expect(after.firmware.syx_sha256).toBe(image);
  expect(after.dsp_frames - before.dsp_frames).toBe(result.blocks);
  if (tag === 'active') {
    // The recorder is started before alignment. Its position must advance
    // by at least the complete measured PCM window, within the same take.
    const start = json('active-start');
    const end = json('active-end');
    expect(start.phase).toBe(2);
    expect(end.phase).toBe(2);
    expect(end.dsp[3] - start.dsp[3]).toBeGreaterThanOrEqual(result.blocks * 32);
  }
  const samples = readPcm(join(dir, tag + '.wav'));
  expect(samples.length).toBe(result.blocks * 32 * 2);
  expect(samples.length).toBe(result.pcm.samples);
  const onset = samples.findIndex((x) => Math.abs(x) > 1e-6);
  expect(onset).toBeGreaterThanOrEqual(0);
  return { image, samples, onset, result };
}

describe.skipIf(!root)('Sketchbook matched T1 windows', () => {
  test.each([
    ['loaded tools', 'disabled', 'note', 'note'],
    ['recording MAIN', 'enabled', 'inactive', 'active'],
  ] as const)('%s', (label, mode, first, second) => {
    const a = windowData(mode, first);
    const b = windowData('enabled', second);
    expect(b.image).toBe(a.image);
    const { shift, differ } = alignedCompare(a.samples, b.samples);
    expect(shift).not.toBeNull();
    expect(Math.abs(shift!)).toBeLessThanOrEqual(256); // 128 stereo frames
    expect(Math.abs(shift!) % 2).toBe(0);
    expect(differ).toBe(0);
    const common = Math.min(a.samples.length - a.onset, b.samples.length - b.onset);
    // A short overlap at the end of two windows would be a poor control.
    expect(common).toBeGreaterThanOrEqual(0.9 * 450 * 32 * 2);
    console.info({
      label,
      matchedSamples: common,
      shiftFrames: shift! / 2,
      cfBusyPoints: b.result.cfBusyPercent - a.result.cfBusyPercent,
      dspWorkPercent: (b.result.dspBusyPerBlock / a.result.dspBusyPerBlock - 1) * 100,
    });
  });
});
