import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { expect } from 'vitest';
import type { Session } from '@digi/test-support';
import { overlayArgs, plusdriveBinary } from '@digi/regression/runtime/card-store.ts';
import { cardAfter } from '@digi/regression/runtime/write-safety.ts';
import { record } from '@digi/regression/runtime/artifacts.ts';

/** Compare every interleaved sample in the guest's committed file against
 * the planes captured before the second recording began. */
export async function verifyFrozenFile(
  session: Session, card: string, artifacts: string, token: number, frames: number,
  file = 'Sketchbook/Proof-' + token, directory = 'frozen-card', channels = 2,
) {
  const overlay = path.join(artifacts, 'frozen.overlay');
  await session.client.call('card.overlay', { path: overlay });
  const image = cardAfter(card, overlay, path.join(artifacts, directory));
  const stored = execFileSync(plusdriveBinary(), ['fs', 'cat', image, file, ...overlayArgs(image)]);
  expect([1, 2]).toContain(channels);
  const stride = 2 * channels;
  expect(stored.length).toBe(64 + frames * stride + 16);
  expect(stored[1]).toBe(channels - 1);
  expect(stored.readUInt32BE(4)).toBe(frames * stride);
  expect(stored.readUInt32BE(8)).toBe(48000);
  const pcm = stored.subarray(64, -16);
  const expected = Buffer.alloc(frames * stride);
  for (let channel = 0; channel < channels; ++channel) {
    const plane = fs.readFileSync(path.join(artifacts, 'recorded' + channel + '.s16le'));
    expect(plane.length).toBe(frames * 2);
    expect(plane.some(byte => byte !== 0)).toBe(true);
    for (let frame = 0; frame < frames; ++frame)
      expected.writeInt16BE(plane.readInt16LE(2 * frame), stride * frame + 2 * channel);
  }
  const firstMismatch = pcm.findIndex((byte, i) => byte !== expected[i]);
  record(artifacts, 'frozen-file', {file, frames, channels, bytes: pcm.length, physical: stored.length, firstMismatch});
  expect(firstMismatch, 'saved PCM differs from frozen audio').toBe(-1);
  return image;
}
