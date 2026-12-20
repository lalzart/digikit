import { nativeProject } from './restore-project.ts';
import { shot } from '@digi/regression/runtime/fx-shot.ts';
import { planeCount } from './sketchbook-layout.ts';
// Cold boot the combined candidate using a disposable card.
// Read the real MAIN tap and both private planes. No firmware writes or recorder fixture.
import fs from 'node:fs';
import path from 'node:path';
import { describe, expect, test } from 'vitest';
import { encoder, MS, repoRoot, stepWithProgress, word } from '@digi/test-support';
import { withReusablePatchedSession } from '@digi/regression/reusable-session.ts';
import { expectRuntimeBoot } from '@digi/regression/runtime-boot.ts';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { buildCard } from '@digi/regression/runtime/card-store.ts';
import { bootInfoLoaded } from '@digi/regression/runtime/guest-mailbox.ts';
import { daemonBinary } from '@digi/regression/runtime/devices.ts';
import { dspBytes, dspWords } from '@digi/regression/runtime/dsp-state.ts';
import { drainInputs } from '@digi/regression/runtime/input-drain.ts';
import { sampleWav } from '@digi/regression/runtime/fixtures.ts';
import { readPcm } from '@digi/regression/runtime/pcm-files.ts';
import { withPausedFxProtocol } from '@digi/regression/runtime/paused-fx-protocol.ts';
import { planSymbol, rememberShipMap, validateRuntimePlan, type RuntimePlan } from '@digi/regression/runtime/runtime-plan.ts';

const { SKETCHBOOK_TEST_IMAGE: image, SKETCHBOOK_RUN: runDir, SKETCHBOOK_DKM: dkm } = process.env;

// Align a complete capture to the independent tap without fitting gain or changing any samples.
function compare(tap: Float32Array, left: Buffer, right: Buffer, channel: number) {
  const count = left.length / 2;
  const mixed = (i: number, side: number) => {
    const l = tap[2 * i]!, r = tap[2 * i + 1]!;
    return channel === 3 ? (l + r) * 0.5 : channel === 1 ? l : channel === 2 ? r : side ? r : l;
  };
  let bestError = Infinity, offset = -1, delta = 0, peak = 0;
  for (let start = 0; start <= tap.length / 2 - count; start += 32) {
    let error = 0;
    for (let i = 0; i < count && error < bestError; i++) {
      error = Math.max(error, Math.abs(mixed(start + i, 0) * 32768 - left.readInt16LE(2 * i)),
        Math.abs(mixed(start + i, 1) * 32768 - right.readInt16LE(2 * i)));
    }
    if (error < bestError) { bestError = error; offset = start; }
  }
  for (let i = 0; i < count && offset >= 0; ++i) {
    delta = Math.max(delta, Math.abs(tap[2 * (offset + i)]! - tap[2 * (offset + i) + 1]!));
    peak = Math.max(peak, Math.abs(left.readInt16LE(2 * i)), Math.abs(right.readInt16LE(2 * i)));
  }
  return { channel, count, offset, delta, peak, bestError, equal: left.equals(right) };
}

describe.skipIf(!image || !runDir || !dkm || process.env.SB_MODE !== 'duet')('Sketchbook recorder inputs', () => {
  let plan: RuntimePlan, artifacts: string;
  const fixture = withReusablePatchedSession({
    device: 'dt2', firmware: '1.17', dsp: 'sharc', startEmpty: true, runDir,
    get binary() { return daemonBinary('dt2'); },
  }, {
    prepareBaseline: async (session) => {
      artifacts = path.join(session.runDir, 'timing');
      fs.mkdirSync(artifacts, {recursive: true});
      const syx = image!, planPath = syx.replace(/\.syx$/, '.plan.json');
      plan = JSON.parse(fs.readFileSync(planPath, 'utf8'));
      rememberShipMap(plan, planPath);
      const file = (name: string) => path.join(path.dirname(syx), name);
      const reference = path.join(artifacts, 'reference.wav');
      if (process.env.QUALITY_WAV) fs.copyFileSync(process.env.QUALITY_WAV, reference);
      else fs.writeFileSync(reference, sampleWav(2));
      const cardImage = await buildCard('dt2', {
        dir: session.runDir, syx: path.join(repoRoot(), 'firmware/Digitakt_II_OS1.17.syx'),
        systemPackage: false,
        modules: process.env.SKETCHBOOK_BUNDLED ? [] : [
          {name: 'digikit/system.dksp', file: syx.replace(/\.syx$/, '.dksp')},
          {name: 'modules/sketchbook.dkm', file: dkm!},
          {name: 'modules/capicola.dkm', file: file('capicola.dkm')},
          {name: 'services/stretch-renderer.dks', file: file('stretch-renderer.dks')},
          {name: 'ports/dt2-1.17.dkport', file: file('dt2-1.17.dkport')},
        ],
        selection: process.env.SKETCHBOOK_BUNDLED ? null : ['modules/capicola.dkm', 'modules/sketchbook.dkm'],
        drive: [{name: 'reference.wav', file: reference}],
      });
      return {cardImage, preparedImage: {syx, baseSha256: plan.base.syx_sha256,
        syxSha256: plan.output!.syx_sha256, modules: plan.modules.map(id => id.split('@')[0]!)},
        guard: {protect: [], allow_pc: []}, relaxedReady: true};
    },
    finishCase: async ({session}) => {
      record(artifacts, 'status-final', await session.status());
      record(artifacts, 'diagnostics-final', await session.client.call('diagnostics'));
    },
  }, 'Sketchbook MAIN channels');
  const name = process.env.SKETCHBOOK_KEY_INPUTS
    ? 'KEY waits for the first played TRIG and selects T1, MAIN or silent T16'
    : 'L R, L, R and L+R from the same native stereo source';
  test(name, async () => {
    const runtime = fixture.runtime, {session} = runtime;
    await expectRuntimeBoot(runtime);
    validateRuntimePlan(plan, session);
    await drainInputs(session);
    await session.client.call('run.mode', {mode: 'paused'});
    const boot = await bootInfoLoaded(session, plan, 2);
    record(artifacts, 'boot', boot);
    const modules = await withPausedFxProtocol(runtime, (dk) => dk.modules());
    record(artifacts, 'modules', modules);
    expect(boot.safe).toBe(0);
    expect(boot.results).toEqual([0, 0]);
    expect(modules.map(m => m.name).sort()).toEqual(['machine-lab/capicola', 'machine-lab/sketchbook']);
    const read = (address: number) => word(session, address);
    const panel = await read(await read(planSymbol(plan, 'tool_view_client') + 4) + 8);
    const live = planSymbol(plan, 'live_state');
    const advance = (ms: number) => stepWithProgress(session.client, ms * MS);
    const press = async (key: string, func = false) => {
      if (func) { await session.client.inputButton(session.key('FUNC'), true); await advance(5); }
      await session.client.inputTap(session.key(key), 20 * MS);
      await advance(25);
      if (func) { await session.client.inputButton(session.key('FUNC'), false); await advance(5); }
    };
    const move = async (key: string, field: number, desired: number) => {
      // An encoder turn can be consumed without a change of choice.
      // Allow several detents per step, including a full MAIN to T16 sweep.
      for (let i = 0; i < 64; ++i) {
        const current = await read(panel + field);
        if (current === desired) return;
        await session.client.inputTurn(encoder(key), Math.sign(desired - current) * 12);
        await advance(40);
      }
      expect(await read(panel + field), key).toBe(desired);
    };
    await press('SRC');
    if (process.env.SKETCHBOOK_NATIVE_PROJECT) {
      await nativeProject(runtime, artifacts);
      await press('SRC');
    }
    await press('SONG');
    if (process.env.SKETCHBOOK_NATIVE_PROJECT) {
      const phase = planSymbol(plan, 'sb_persist');
      for (let i = 0; i < 150 && await read(phase) !== 2; ++i) await advance(20);
      await shot(session, artifacts, 'project-ready');
      expect(await read(phase)).toBe(2);
    }
    await move('ENC D', 88, 0);
    if (process.env.SKETCHBOOK_KEY_INPUTS) {
      expect(await read(panel + 84)).toBe(3);
      await move('ENC F', 96, 3);
      const frames = Math.ceil(86400000 / await read(0x402b67fc));
      const results = [];
      for (const source of [1, 0, 16]) {
        await move('ENC B', 80, source);
        if (source === 0) await press('SRC'); // arm from the instrument too
        await press('SONG', true);
        await advance(160);
        await shot(session, artifacts, 'armed-' + source);
        expect(await read(live + 12)).toBe(1);
        await press('TRIG 1');
        // A KEY take keeps the view when armed from Sketch and leaves
        // the main screen alone when armed from the instrument.
        const view = planSymbol(plan, 'tool_view_client') + 8;
        expect(Boolean(await read(view))).toBe(source !== 0);
        await shot(session, artifacts, 'playing-' + source);
        await advance(Math.ceil(frames / 48) + 90);
        const state = await dspWords(session, planSymbol(plan, '_sb_state'), 10);
        const h = await dspWords(session, planSymbol(plan, '_ex_live'), 8);
        record(artifacts, 'key-' + source, {state, h, phase: await read(live + 12), error: (await read(panel + 76)) | 0});
        expect(state.slice(2, 5)).toEqual([3, frames, 0]);
        expect(state[9]).toBe(source * 4 + 3);
        expect(h[1], 'two playback readers share the mono PCM').toBe(h[0]);
        expect(h[6]! & 1).toBe(1);
        const left = await dspBytes(session, h[0]!, frames * 2);
        const right = await dspBytes(session, h[1]!, frames * 2);
        expect(left.equals(right)).toBe(true);
        let peak = 0, first = -1;
        for (let i = 0; i < frames; ++i) {
          peak = Math.max(peak, Math.abs(left.readInt16LE(2 * i)));
          if (first < 0 && peak > 20) first = i;
        }
        results.push({source, peak, first, frames});
        record(artifacts, 'key-results', results);
        await press('SRC');
        await press('SONG');
        await shot(session, artifacts, 'ready-' + source);
      }
      await session.expectNoFault('selected track and MAIN on first key');
      expect(results[0]!.peak).toBeGreaterThan(20);
      expect(results[1]!.peak).toBeGreaterThan(20);
      expect(results[2]!.peak).toBe(0);
      return;
    }
    await move('ENC F', 96, 1);
    const frames = Math.ceil(86400000 / await read(0x402b67fc));
    let oldToken = 0;
    const results = [];
    for (let channel = 0; channel < 4; ++channel) {
      await move('ENC C', 84, channel);
      await press('SRC');
      const file = path.join(artifacts, 'main-' + channel + '.wav');
      await session.client.call('pcm.tap', {action:'start'});
      await session.client.call('pcm.tap', {action:'capture', path:file});
      try {
        await press('SONG', true);
        await press('TRIG 1');
        await advance(Math.ceil(frames / 48) + 40);
      } finally { await session.client.call('pcm.tap', {action:'capture_stop'}); }
      const state = await dspWords(session, planSymbol(plan, '_sb_state'), 10);
      const h = await dspWords(session, planSymbol(plan, '_ex_live'), 8);
      record(artifacts, 'recorded-' + channel, {state, h, phase: await read(live + 12), error: (await read(panel + 76)) | 0});
      expect(await read(live + 12)).toBe(0);
      expect(state.slice(2, 5)).toEqual([3, frames, 0]);
      expect(state[9]).toBe(channel);
      expect(h[7]).toBeGreaterThan(oldToken);
      oldToken = h[7]!;
      expect(h.slice(2, 5)).toEqual([frames, 48000, 1]);
      expect(h[0] === h[1]).toBe(channel !== 0);
      expect(h[6]! & 1).toBe(channel ? 1 : 0);
      const planes = await Promise.all(h.slice(0, 2).map(async (addr, i) => {
        const bytes = await dspBytes(session, addr, frames * 2);
        fs.writeFileSync(path.join(artifacts, 'ch' + channel + '-' + i + '.s16le'), bytes);
        return bytes;
      }));
      const [dspPeak] = await dspWords(session, planSymbol(plan, '_sb_peak'), 1);
      const rows = await dspBytes(session, planSymbol(plan, '_dv_buf_planes'), planeCount * 12);
      // The gain row retains the allocation midpoint for project drain.
      const midpoint = (h[6]! & ~1) - h[5]!;
      const extent = 2 * midpoint;
      expect(extent).toBe(Math.ceil((frames * (channel ? 2 : 4) + 96) / 8192) * 8192);
      const gains = [];
      for (let off = 0; off < rows.length; off += 12) {
        if (rows.readUInt32LE(off) === h[0] && rows.readUInt32LE(off + 4) === h[0]! + midpoint)
          gains.push(rows.readFloatLE(off + 8));
      }
      const result = { ...compare(readPcm(file), planes[0]!, planes[1]!, channel), dspPeak, gains, extent };
      results.push(result);
      record(artifacts, 'channels', results);
      await press('SONG');
    }
    await session.expectNoFault('record all MAIN channels');
    for (const r of results) {
      expect(r.delta, 'distinct stereo input').toBeGreaterThan(0.001);
      expect(r.peak, 'nonzero stored take').toBeGreaterThan(20);
      expect(r.dspPeak, 'capture peak matches both stored planes').toBe(r.peak);
      expect(r.gains, 'one playback gain per held allocation').toHaveLength(1);
      expect(r.gains[0], 'positive playback gain').toBeGreaterThan(0);
      expect(r.equal, 'only single-channel modes should be centered').toBe(r.channel !== 0);
      expect(r.bestError, 'within signed PCM16 rounding').toBeLessThanOrEqual(0.501);
    }
    // The last recording is MONO. Stop any tails, then audition via RIGHT.
    await press('STOP');
    await press('STOP');
    await advance(200);
    await shot(session, artifacts, 'mono-before-preview');
    const preview = path.join(artifacts, 'mono-preview.wav');
    await session.client.call('pcm.tap', {action:'start'});
    await session.client.call('pcm.tap', {action:'capture', path:preview});
    try {
      await press('RIGHT');
      await shot(session, artifacts, 'mono-preview');
      await advance(Math.ceil(frames / 48) + 80);
    } finally { await session.client.call('pcm.tap', {action:'capture_stop'}); }
    const samples = readPcm(preview);
    let peakL = 0, peakR = 0, difference = 0;
    for (let i = 0; i < samples.length; i += 2) {
      peakL = Math.max(peakL, Math.abs(samples[i]!));
      peakR = Math.max(peakR, Math.abs(samples[i + 1]!));
      difference = Math.max(difference, Math.abs(samples[i]! - samples[i + 1]!));
    }
    record(artifacts, 'mono-preview-level', {peakL, peakR, difference});
    expect(Math.min(peakL, peakR)).toBeGreaterThan(0.0001);
    expect(difference).toBeLessThan(0.0001);
    await session.expectNoFault('RIGHT on a mono buffer');
  }, 1_200_000);
});
