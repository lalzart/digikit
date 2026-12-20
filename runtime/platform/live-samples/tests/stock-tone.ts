import path from 'node:path';
import { expect } from 'vitest';
import { readPcm } from '@digi/regression/runtime/pcm-files.ts';

/** Fraction of the captured energy at 440 Hz in the first strong 50 ms of each channel.
 * The seeded sample lasts 100 ms; 50 ms contains 22 whole periods at the DSP's 48 kHz. */
export function expectStockTone(dir: string, filename: string, peak: number) {
  expect(peak).toBeGreaterThan(0.001);
  const samples = readPcm(path.join(dir, filename));
  return [0, 1].map((channel) => {
    let start = channel;
    while (start < samples.length && Math.abs(samples[start]!) < peak * 0.2) start += 2;
    const frames = 2400;
    expect(start + 2 * frames).toBeLessThanOrEqual(samples.length + 1);
    let re = 0, im = 0, energy = 0;
    for (let i = 0; i < frames; ++i) {
      const value = samples[start + 2 * i]!;
      const phase = (2 * Math.PI * 440 * i) / 48000;
      re += value * Math.cos(phase);
      im += value * Math.sin(phase);
      energy += value * value;
    }
    const fraction = (2 * (re * re + im * im)) / (frames * energy);
    expect(fraction, '440 Hz reference in each DSP channel').toBeGreaterThan(0.95);
    return fraction;
  });
}
