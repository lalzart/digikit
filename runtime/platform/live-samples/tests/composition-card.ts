import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { expect } from 'vitest';
import { fileHashHex } from '@digi/dk-session';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { readSectors } from '@digi/regression/runtime/card-record.ts';
import { overlayArgs, plusdriveBinary, storeList } from '@digi/regression/runtime/card-store.ts';
import { SLOT0 } from '@digi/regression/runtime/project-slot.ts';
import { cardAfter } from '@digi/regression/runtime/write-safety.ts';
import type { restoreTrial } from './restore-reboot.ts';

type SessionTrial = Parameters<typeof restoreTrial>[0];

export async function captureCard({ session, card, artifacts }: SessionTrial, name: string) {
  const overlay = path.join(artifacts, name + '.overlay');
  await session.client.call('card.overlay', { path: overlay });
  return cardAfter(card, overlay, path.join(artifacts, name + '-card'));
}

// Read both native kits and both Sketchbook maps from the guest's own
// writes. Two filenames are insufficient evidence: the wrong pattern can
// point at an otherwise perfectly valid recording.
export async function checkCompositionCard(
  { session, artifacts }: SessionTrial,
  image: string,
  first: string,
  stage: 'pasted' | 'composition' | 'cold' | 'resaved' | 'repasted' | 'switched',
  previous?: string,
) {
  const device = session.options.device;
  const read = (tag: string) => JSON.parse(fs.readFileSync(path.join(first, tag + '.json'), 'utf8'));
  const files = [read('saved'), read('quick-saved')];
  const args = [image, ...overlayArgs(image)];
  const run = (...cmd: string[]) => execFileSync(plusdriveBinary(), cmd);
  const names = run('fs', 'ls', ...args)
    .toString()
    .split('\n')
    .map((x) => x.split('\t')[0]!)
    .filter((x) => x.startsWith('Sketchbook/') && !x.endsWith('/'))
    .sort();
  expect(names).toEqual(files.map((f) => f.file).sort());
  const hashes = files.map(({ file }) =>
    parseInt(fileHashHex(run('fs', 'cat', image, file, ...overlayArgs(image))).slice(0, 8), 16),
  );
  const { entries } = await storeList(image, device);
  const maps = entries
    .filter((e) => !e.dir && e.path.startsWith('sketchbook/links/'))
    .map((e) => e.path)
    .sort();
  const native = readSectors(image, SLOT0, 1);
  const stamp = native.readUInt32BE(24);
  const owner = native.subarray(8, 24);
  const result = maps.map((name) => {
    const page = run('store', 'ls', ...args, '--device', device, '--cat', name);
    expect(page.length).toBe(512);
    expect(page.toString('ascii', 0, 4)).toBe('SBL2');
    return {
      name,
      page,
      pattern: page.readUInt32BE(12),
      revision: page.readUInt32BE(20),
      stamp: page.readUInt32BE(4),
      ids: Array.from({ length: 16 }, (_, t) => page.readUInt32BE(64 + t * 28)),
    };
  });
  const kits = [0, 1].map((p) => {
    const kit = readSectors(image, SLOT0 + (0xae0200 + p * 0x5800) / 512, 0x5800 / 512);
    return [2, 9, 16].map((t) => {
      const sound = 0x3c + (t - 1) * 0x455;
      return { t, slot: kit.readUInt16BE(sound + 0x64), machine: kit[sound + 0xd2] };
    });
  });
  record(artifacts, stage + '-storage', { names, hashes, stamp, kits, maps: result.map(({ page, ...rest }) => rest) });
  expect(owner.toString('ascii').split('\0')[0]).toBe(read('native-active').name);
  // An ordinary SAVE after LOAD can replace the original directory stamp
  // with the current in-memory stamp. Both maps must follow the project
  // together. Keep all previous sectors intact, including on the next edit.
  const current = result.filter((m) => m.stamp === stamp);
  expect(current.map((m) => m.pattern)).toEqual([0, 1]);
  expect(result.length).toBe(previous ? 4 : 2);
  if (previous) {
    const was = readSectors(previous, SLOT0, 1).readUInt32BE(24);
    expect(stamp).not.toBe(was);
    const live = JSON.parse(fs.readFileSync(path.join(artifacts, 'native-active.json'), 'utf8'));
    expect(stamp).toBe(live.stamp);
    const oldMaps = result.filter((m) => m.stamp === was);
    expect(oldMaps.map((m) => m.pattern)).toEqual([0, 1]);
    for (const old of oldMaps) {
      const page = run('store', 'ls', previous, ...overlayArgs(previous), '--device', device, '--cat', old.name);
      expect(old.page.equals(page), 'old mapping preserved on SAVE').toBe(true);
      const next = current[old.pattern]!;
      const prefix = stamp.toString(16).toUpperCase().padStart(8, '0');
      expect(next.name).toBe(old.name.replace(/links\/[0-9A-F]{8}-/, 'links/' + prefix + '-'));
      if (stage === 'resaved' || !old.pattern) {
        expect(next.page.subarray(64).equals(page.subarray(64)), 'all track references preserved').toBe(true);
        expect(next.page.readUInt32BE(16)).toBe(page.readUInt32BE(16));
      }
    }
  }
  const original = current[0]!.page;
  for (const { page, pattern, ids } of current) {
    expect(page.readUInt32BE(4), 'map must belong to the project revision on disk').toBe(stamp);
    expect(page.readUInt32BE(8)).toBe(0x101 + pattern);
    expect(page.subarray(24, 40).equals(owner)).toBe(true);
    const expected = Array(16).fill(0);
    expected[1] = files[pattern && stage !== 'pasted' && stage !== 'repasted' ? 1 : 0].id;
    expected[8] = files[1].id;
    expected[15] = files[0].id;
    expect(ids).toEqual(expected);
    for (const t of [1, 8, 15]) {
      const i = expected[t] === files[0].id ? 0 : 1;
      const pos = 64 + t * 28;
      expect(page.readUInt32BE(pos + 4)).toBe(files[i].frames);
      expect(page.readUInt32BE(pos + 8)).toBe(hashes[i]);
      const ref = 64 + (i ? 8 : 1) * 28;
      expect(page.subarray(pos, pos + 28).equals(original.subarray(ref, ref + 28))).toBe(true);
    }
    if (stage !== 'pasted') {
      expect(kits[pattern]!.map((k) => k.slot)).toEqual([0, 0, 0]);
      expect(kits[pattern]!.map((k) => k.machine)).toEqual([0, 0, 3]);
    }
  }
  return original;
}
