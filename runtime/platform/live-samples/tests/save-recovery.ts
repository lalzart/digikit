import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { expect } from 'vitest';
import { word } from '@digi/test-support';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { overlayArgs, plusdriveBinary, storeList } from '@digi/regression/runtime/card-store.ts';
import { pokeKnob } from '@digi/regression/runtime/guest-mailbox.ts';
import { planSymbol } from '@digi/regression/runtime/runtime-plan.ts';
import { dspBytes, dspWords } from '@digi/regression/runtime/dsp-state.ts';
import { allFinite, peak, readCapture } from '../../../../modules/machine/digikit/shot/tests/shot-support.ts';
import { verifyFrozenFile } from './frozen-file.ts';
import { fullMapCount } from './resident-card.ts';
import { residentLimit } from './sketchbook-layout.ts';
import type { residentRecording } from './resident-recording.ts';

type Recording = Parameters<typeof residentRecording>[0];

// The store's existing test switch blocks SBL2 writes, leaving the separate
// +Drive writer free to finish. Snapshot the card before allowing a retry.
export async function failSavedLink(options: Recording, token: number, frames: number, id: number) {
  const { session, plan, artifacts, card, press, until } = options;
  const state = planSymbol(plan, 'sb_persist');
  const writer = planSymbol(plan, 'live_export');
  const read = (addr: number) => word(session, addr);
  const device = session.options.device;
  const entries = async (image: string) =>
    (await storeList(image, device)).entries
      .filter((e) => !e.dir && e.path.startsWith('sketchbook/links/'))
      .map((e) => e.path)
      .sort();
  const page = (image: string, name: string) =>
    execFileSync(plusdriveBinary(), ['store', 'ls', image, ...overlayArgs(image), '--device', device, '--cat', name]);
  const audio = (image: string, file: string) =>
    execFileSync(plusdriveBinary(), ['fs', 'cat', image, file, ...overlayArgs(image)]);
  await until(async () => (await read(writer + 36)) > 0 && (await read(writer + 40)) > 64, 10, 'export started');
  expect(await read(state + 20)).toBe(3);
  const writes = await read(planSymbol(plan, 'DKRT_UPLOAD_WRITES'));
  expect(writes).toBeGreaterThan(0);
  await pokeKnob(session, plan, 'DKRT_UPLOAD_CUT', writes);
  try {
    await until(async () => (await read(state)) >= 4, 20, 'failed link save');
    const status = await Promise.all(Array.from({ length: 8 }, (_, i) => read(state + i * 4)));
    record(artifacts, 'link-failure', { status, writes, writer: await read(writer), result: await read(writer + 16) });
    expect(status[0]).toBe(7); // RETRYABLE
    expect(status[1]! | 0).toBe(-57); // DK_E_WRITE
    expect(await read(writer + 16)).toBe(0);
    expect(await read(writer + 36)).toBe(0);
    const names = await entries(card);
    expect(names).toHaveLength(fullMapCount);
    const original = page(card, names[0]!);
    expect(original.readUInt32BE(8)).toBe(0x101);
    const filename = (n: number) =>
      'Sketchbook/' +
      original.toString('ascii', 106, 119).split('\0')[0] +
      '-A01-BUF1-' +
      n.toString(16).toUpperCase().padStart(8, '0');
    const oldId = original.readUInt32BE(92);
    expect(oldId).toBeGreaterThan(0);
    expect(id).toBeGreaterThan(oldId);
    const image = await verifyFrozenFile(session, card, artifacts, token, frames, filename(id), 'before-retry');
    expect(await entries(image)).toEqual(names);
    expect(audio(image, filename(oldId)).equals(audio(card, filename(oldId)))).toBe(true);
    for (const name of names) {
      const expected = page(card, name);
      if (name === names[0]) {
        expected.writeUInt32BE(id, 16);
        expected.writeUInt32BE(expected.readUInt32BE(20) + 1, 20);
      }
      expect(page(image, name).equals(expected), name).toBe(true);
    }
    record(artifacts, 'link-preserved', { oldId, id, maps: names.length, file: filename(id) });
  } finally {
    await pokeKnob(session, plan, 'DKRT_UPLOAD_CUT', 0);
  }
  await press('RIGHT', 'FUNC');
}

// Restart from a separate copy of the guest's writes taken *before* retry.
// The verified replacement already exists on +Drive but only the old link
// was durable. A successful reopen must use the old file, even at capacity.
export async function reopenPreviousLink(options: Recording, savedCard: string) {
  const { session, plan, artifacts, card, panel, live, listen } = options;
  const prior = path.dirname(path.dirname(path.resolve(savedCard)));
  const { oldId, id, file } = JSON.parse(fs.readFileSync(path.join(prior, 'link-preserved.json'), 'utf8'));
  const device = session.options.device;
  const read = (p: number) => word(session, p);
  const sym = (name: string) => planSymbol(plan, name);
  const maps = (await storeList(card, device)).entries.filter((e) => !e.dir && e.path.startsWith('sketchbook/links/'));
  expect(maps).toHaveLength(fullMapCount);
  const a01 = maps.find((m) => m.path.includes('-00000101-00-'))!;
  const args = [card, ...overlayArgs(card)];
  const map = execFileSync(plusdriveBinary(), ['store', 'ls', ...args, '--device', device, '--cat', a01.path]);
  expect(map.readUInt32BE(16)).toBe(id);
  expect(map.readUInt32BE(92)).toBe(oldId);
  const old = file.slice(0, -8) + oldId.toString(16).toUpperCase().padStart(8, '0');
  const audio = (name: string) => execFileSync(plusdriveBinary(), ['fs', 'cat', ...args, name]);
  const pcm = audio(old);
  expect(audio(file).length).toBeGreaterThan(80);
  expect(await read(panel + 72)).toBe(0);
  for (let i = 0; i < 4; i++) expect(await read(live + 20 + 4 * i)).toBe(0);
  expect(await read(sym('sb_project_probe') + 12)).toBe(residentLimit);
  const source = (await read(sym('sb_kit') + 9)) >>> 24;
  expect(source).toBeGreaterThan(20);
  expect(source).toBeLessThanOrEqual(20 + residentLimit);
  const row = await dspWords(session, sym('_sb_pins') + (source - 5) * 32, 8);
  const frames = map.readUInt32BE(96);
  expect(pcm.length).toBe(80 + frames * 4);
  expect(row[2]).toBe(frames);
  for (const ch of [0, 1]) {
    const plane = await dspBytes(session, row[ch]!, frames * 2);
    const expected = Buffer.alloc(frames * 2);
    for (let i = 0; i < frames; i++) expected.writeInt16LE(pcm.readInt16BE(64 + 4 * i + ch * 2), i * 2);
    expect(plane.equals(expected), 'previous file channel ' + ch).toBe(true);
  }
  const tag = 'previous-t2';
  const voices = await listen(2, tag);
  const { l, r } = readCapture(path.join(artifacts, tag + '.wav'));
  const peaks = [l, r].map((ch) => peak(ch, 0, ch.length));
  record(artifacts, 'previous-link', { old, oldId, unlinked: file, id, frames, source, voices, peaks });
  expect(voices.map((v) => v.ptr)).toEqual(row.slice(0, 2));
  expect(allFinite(l) && allFinite(r)).toBe(true);
  expect(Math.min(...peaks)).toBeGreaterThan(0.0001);
}
