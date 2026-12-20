import { takeAddress } from './sketchbook-layout.ts';
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { expect } from 'vitest';
import { MS, stepWithProgress, word, type Session } from '@digi/test-support';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { overlayArgs, plusdriveBinary } from '@digi/regression/runtime/card-store.ts';
import { planSymbol, type RuntimePlan } from '@digi/regression/runtime/runtime-plan.ts';
import { replyDiagnostics } from './reply-diagnostics.ts';
import { cardAfter } from '@digi/regression/runtime/write-safety.ts';
import {
  expectSplitPair,
  onset,
  readCapture,
  wav,
} from '../../../../modules/machine/digikit/shot/tests/shot-support.ts';

interface ReadbackCase {
  session: Session;
  plan: RuntimePlan;
  card: string;
  artifacts: string;
  live: number;
  panel: number;
  press(key: string, held?: string): Promise<void>;
  move(key: string, address: number, value: number): Promise<void>;
  until(check: () => Promise<boolean>, ms: number, label: string): Promise<void>;
}

/** Exercise both users of the extended reply through the Sketchbook panel. */
export async function testReadbackClients({
  session,
  plan,
  card,
  artifacts,
  live,
  panel,
  press,
  move,
  until,
}: ReadbackCase) {
  const read = (address: number) => word(session, address);
  const advance = (ms: number) => stepWithProgress(session.client, ms * MS);
  const diagWord = await replyDiagnostics(session, plan);
  const diagnostic = async () => {
    expect((await diagWord(0)) & 0xffff).toBe(0xd1a6);
    return diagWord(1);
  };
  const heartbeats = [await diagnostic()];
  const frames = 12000;
  const pcm = Buffer.from(wav(frames / 48000, [375, 750]).subarray(44)).swap16();
  const source = path.join(artifacts, 'readback-input.pcm');
  fs.writeFileSync(source, pcm);
  await session.client.call('recorder.model', { file: source });
  await move('ENC D', panel + 88, 1); // LEN 2
  await move('ENC F', panel + 96, 1); // NOW
  await press('SONG', 'FUNC');
  expect(await read(live + 12)).toBe(2);
  await until(async () => (await read(live + 12)) === 0, 20, 'publish take');
  const generation = await read(live + 20);
  expect(generation).toBeGreaterThan(0);
  const take = takeAddress(live, generation);
  expect(await read(take + 52)).toBe(frames);

  await press('DOWN'); // Sketchbook, BUF1
  await press('YES'); // actions
  await press('YES'); // native text editor
  await press('YES'); // accept default "Take"
  const exporting = planSymbol(plan, 'live_export');
  const preview = planSymbol(plan, 'live_preview');
  const rb = planSymbol(plan, 'live_readback');
  await until(async () => (await read(rb)) === 1, 2, 'active export readback');
  heartbeats.push(await diagnostic());
  await until(
    async () => (await read(exporting)) === 6 && (await read(exporting + 36)) === 0,
    30,
    'complete native export',
  );
  expect((await read(exporting + 16)) | 0).toBe(0);
  expect(await read(take + 64)).toBe(1);
  expect(await read(rb)).toBe(5); // received actual DSP CLOSE
  expect(await read(rb + 40)).toBe(0); // request released
  heartbeats.push(await diagnostic());

  const overlay = path.join(artifacts, 'export.overlay');
  await session.client.call('card.overlay', { path: overlay });
  const writtenCard = cardAfter(card, overlay, path.join(artifacts, 'exported-card'));
  const stored = execFileSync(plusdriveBinary(), [
    'fs',
    'cat',
    writtenCard,
    'Sketchbook/Take',
    ...overlayArgs(writtenCard),
  ]);
  expect(stored.length).toBe(64 + pcm.length + 16);
  expect(stored.readUInt32BE(4)).toBe(pcm.length);
  expect(stored.readUInt32BE(8)).toBe(48000);
  expect(stored.subarray(64, -16).equals(pcm), 'every exported stereo sample matches the recorder input').toBe(true);

  const previewCapture = path.join(artifacts, 'preview.wav');
  await session.client.call('pcm.tap', { action: 'start' });
  await session.client.call('pcm.tap', { action: 'capture', path: previewCapture });
  await press('YES'); // actions
  await press('DOWN');
  await press('YES'); // preview
  await until(async () => (await read(rb)) === 1, 2, 'active preview readback');
  heartbeats.push(await diagnostic());
  await until(async () => (await read(preview + 80)) === 1, 10, 'stock reader opens the preview');
  const previewSource = await read(preview + 76);
  expect(previewSource).toBeGreaterThan(0);
  // Check both channels in the preview buffer across readback chunks, including the final frame.
  for (const offset of [0, 80, 84, 220, 224, 4092, 4096, pcm.length - 4])
    expect(await read(previewSource + 64 + offset)).toBe(pcm.readUInt32BE(offset));
  expect(await read(rb)).toBe(5);
  await advance(150);
  const audio = await session.client.call<{ peak: number; non_finite: number }>('pcm.tap', { action: 'report' });
  await session.client.call('pcm.tap', { action: 'capture_stop' });
  expect(audio.non_finite).toBe(0);
  const capture = readCapture(previewCapture);
  const first = onset(capture);
  expect(first).toBeGreaterThanOrEqual(0);
  expect(capture.l.length - first).toBeGreaterThanOrEqual(4096);
  const previewTones = expectSplitPair('native preview', capture, first, first + 4096, 375, 750);
  await press('SRC');
  await until(async () => (await read(preview + 80)) === 0 && (await read(preview + 76)) === 0, 20, 'retire preview');
  heartbeats.push(await diagnostic());
  for (let i = 1; i < heartbeats.length; i++) expect(heartbeats[i]!).toBeGreaterThan(heartbeats[i - 1]!);
  record(artifacts, 'readback-result', {
    runtime: plan.output!.syx_sha256,
    frames,
    pcmBytes: pcm.length,
    pcmSha256: createHash('sha256').update(stored.subarray(64, -16)).digest('hex'),
    heartbeats,
    previewPeak: audio.peak,
    previewTones,
  });
}
