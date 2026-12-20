import fs from 'node:fs';
import path from 'node:path';
import { expect } from 'vitest';
import { MS, stepWithProgress, word } from '@digi/test-support';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { dspBytes, dspWords } from '@digi/regression/runtime/dsp-state.ts';
import { shot } from '@digi/regression/runtime/fx-shot.ts';
import { readPcm } from '@digi/regression/runtime/pcm-files.ts';
import { planSymbol } from '@digi/regression/runtime/runtime-plan.ts';
import { planeCount } from './sketchbook-layout.ts';
import type { restoreTrial } from './restore-reboot.ts';

// No warm-up note or forced refresh. Compare the first recording with itself
// after moving the selector and then after actually recording a second BUF.
export async function firstBuffer(options: Parameters<typeof restoreTrial>[0]) {
  const { session, plan, panel, live, artifacts, press, move, phase, until, save, listen } = options;
  const sym = (name: string) => planSymbol(plan, name);
  const read = (address: number) => word(session, address);
  const advance = (ms: number) => stepWithProgress(session.client, ms * MS);
  const header = (index: number) => dspWords(session, sym('_ex_live') + 32 * index, 8);
  // Private rows bypass live_preview. RIGHT goes through the direct DSP cue.
  const dspWord = async (name: string) => (await dspWords(session, sym(name), 1))[0]!;
  async function gains(h: number[]) {
    if (!h[0]) return [];
    const rows = await dspBytes(session, sym('_dv_buf_planes'), planeCount * 12);
    const midpoint = (h[6]! & ~1) - h[5]!;
    const values = [];
    for (let i = 0; i < rows.length; i += 12) {
      if (rows.readUInt32LE(i) === h[0] && rows.readUInt32LE(i + 4) === h[0] + midpoint)
        values.push(rows.readFloatLE(i + 8));
    }
    return values;
  }
  const peak = (label: string) => {
    const samples = readPcm(path.join(artifacts, label + '.wav'));
    const result = [0, 0];
    for (let i = 0; i < samples.length; i++) result[i % 2] = Math.max(result[i % 2]!, Math.abs(samples[i]!));
    return result;
  };
  async function state(tag: string) {
    const first = await header(0);
    const info = {
      epoch: await read(live), phase: await phase(), selected: await read(panel + 4),
      error: (await read(panel + 76)) | 0, project: await read(sym('sb_persist')),
      route: await read(sym('sb_route_probe')), bind: (await read(sym('sb_kit') + 16)) >>> 24,
      gen: [await read(live + 20), await read(live + 24)], first, second: await header(1),
      gains: await gains(first), last: (await read(live + 16)) | 0, mode: await read(panel),
      cue: await dspWord('_sb_cue_id'), frames: await dspWord('_sb_cue_pos'), ack: await dspWord('_sb_cue_ack'),
    };
    record(artifacts, tag, info);
    return info;
  }
  async function capture(index: number) {
    await move('ENC D', panel + 88 + 20 * index, 1);
    await move('ENC F', panel + 96 + 20 * index, 1);
    await press('SRC');
    await press('SONG', 'FUNC');
    const active = await state('armed-' + index);
    expect(active, 'record request').toMatchObject({ phase: 2, selected: index, error: 0 });
    await press('TRIG 1');
    await until(async () => (await phase()) === 0, 10, 'capture completed');
    const result = await state('recorded-' + index);
    await press('SONG');
    await shot(session, artifacts, 'ready-' + index);
    expect(result.gen[index], 'published BUF ' + (index + 1)).toBeGreaterThan(0);
  }
  await press('SONG');
  await state('first-open');
  await capture(0);
  const original = await header(0);
  expect(original[2]).toBeGreaterThan(0);
  expect(original[2]).toBeLessThanOrEqual(48000);
  // 0.6 defaults to stereo. The newer MAIN default is centered mono.
  const channels = [0, 1];
  async function planes(label: string) {
    const data = [];
    for (const ch of channels) {
      const tag = label + '-' + ch;
      await save(tag, original[ch]!, original[2]!);
      data.push(fs.readFileSync(path.join(artifacts, tag + '.s16le')));
    }
    return data;
  }
  const source = await planes('original');
  // The cue mixes at unity. Check all frames so a residual stock note
  // alone cannot satisfy the preview assertion.
  const expected = Buffer.alloc(original[2]! * 8);
  for (let i = 0; i < original[2]!; i++) {
    for (const ch of channels)
      expected.writeFloatLE(source[ch]!.readInt16LE(i * 2) / 32768, i * 8 + 4 * ch);
  }
  await press('YES');
  await press('TRIG 9');
  const assigned = await state('first-assigned');
  const results = [];
  for (const stage of ['first', 'selected', 'recorded']) {
    if (stage !== 'first') {
      await move('ENC A', panel + 4, 1);
      if (stage === 'recorded') await capture(1);
      await move('ENC A', panel + 4, 0);
    }
    await press('SRC');
    const voices = await listen(9, stage + '-track');
    await press('SONG');
    const audition = stage + '-preview';
    const before = await dspWord('_sb_cue_id');
    await session.client.call('pcm.tap', { action: 'start' });
    await session.client.call('pcm.tap', { action: 'capture', path: path.join(artifacts, audition + '.wav') });
    try {
      await press('RIGHT');
      await state(stage + '-cue');
      await advance(Math.ceil(original[2]! / 48) + 80);
    } finally {
      await session.client.call('pcm.tap', { action: 'capture_stop' });
    }
    const status = await state(stage + '-status');
    const copy = await planes(stage + '-source');
    const same = copy.every((bytes, ch) => bytes.equals(source[ch]!));
    const pcm = readPcm(path.join(artifacts, audition + '.wav'));
    const normalized = Buffer.alloc(pcm.byteLength);
    for (let i = 0; i < pcm.length; i++) normalized.writeFloatLE(pcm[i] || 0, i * 4); // canonicalize -0
    const offset = normalized.indexOf(expected);
    results.push({ stage, before, voices, same, status, previewFrame: offset / 8,
      track: peak(stage + '-track'), preview: peak(audition) });
    record(artifacts, 'first-buffer', { original, assigned, results });
    await press('STOP');
  }
  for (const plane of source) expect(plane.some((b) => b !== 0), 'non-silent original').toBe(true);
  expect(assigned).toMatchObject({ bind: 1, error: 0 });
  for (const r of results) {
    expect(r.status.first).toEqual(original);
    expect(r.same).toBe(true);
    expect(r.previewFrame, r.stage + ' complete preview').toBeGreaterThanOrEqual(0);
    expect(Number.isInteger(r.previewFrame)).toBe(true);
    expect(r.status.gen[1]! > 0).toBe(r.stage === 'recorded');
    expect(r.status).toMatchObject({ error: 0, bind: 1, selected: 0, frames: original[2], ack: r.status.cue });
    expect(r.status.cue).toBeGreaterThan(r.before);
    expect(r.status.gen[0]).toBe(assigned.gen[0]);
    expect(r.status.gains).toEqual(assigned.gains);
    expect(r.status.gains).toHaveLength(1);
    expect(r.status.gains[0]).toBeGreaterThan(0);
    for (const [ch, v] of r.voices.entries()) {
      expect(v.ptr).toBe(original[ch]);
      expect(v.frames).toBe(original[2]);
    }
    expect(Math.min(...r.track, ...r.preview), r.stage).toBeGreaterThan(0.0001);
  }
  await session.expectNoFault('first live buffer');
}
