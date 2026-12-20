import fs from 'node:fs';

// The trial includes extra panel code. Check the actual packed module against
// the running instance so neither variant needs a hard-coded compiler size.
export function sketchbookBytes(file: string): number {
  const image = fs.readFileSync(file);
  if (image.toString('ascii', 0, 4) !== 'DKMF' || image.readUInt32BE(52) !== 0x700)
    throw new Error('Expected a packed Sketchbook 0.7.0 module');
  return image.readUInt32BE(100) + image.readUInt32BE(104);
}

// Mirrors struct lv_state in live.h in the matching Core.
const capacity = process.env.SKETCHBOOK_CAPACITY_TRIAL;
export const residentLimit = capacity === '128' ? 128 : capacity === '64' ? 64 : capacity === '1' ? 48 : 32;
export const planeCount = capacity === '128' ? 160 : capacity === '64' ? 96 : capacity === '1' ? 64 : 32;
const takes = 48 + 16 * 8;
const takeSize = 84;
export const liveProbe = takes + planeCount * takeSize;
export const captureTempo = liveProbe + 48 * 4 + 48;
export function takeAddress(live: number, generation: number): number {
  if (generation < 1 || generation > planeCount) throw new Error('Invalid live generation ' + generation);
  return live + takes + (generation - 1) * takeSize;
}
