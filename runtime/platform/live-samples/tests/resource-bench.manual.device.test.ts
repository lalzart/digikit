import { nativeProject } from './restore-project.ts';
import fs from 'node:fs';
import path from 'node:path';
import { describe, expect, test } from 'vitest';
import { encoder, MS, Session, repoRoot, stepWithProgress, word } from '@digi/test-support';
import { withReusablePatchedSession } from '@digi/regression/reusable-session.ts';
import { expectRuntimeBoot } from '@digi/regression/runtime-boot.ts';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { buildCard } from '@digi/regression/runtime/card-store.ts';
import { bootInfoLoaded } from '@digi/regression/runtime/guest-mailbox.ts';
import { daemonBinary } from '@digi/regression/runtime/devices.ts';
import { dspWords, frames, runToFrame } from '@digi/regression/runtime/dsp-state.ts';
import { drainInputs } from '@digi/regression/runtime/input-drain.ts';
import { sampleWav } from '@digi/regression/runtime/fixtures.ts';
import { pcmStats } from '@digi/regression/runtime/pcm-files.ts';
import { withPausedFxProtocol } from '@digi/regression/runtime/paused-fx-protocol.ts';
import {
  planSymbol,
  rememberShipMap,
  validateRuntimePlan,
  type RuntimePlan,
} from '@digi/regression/runtime/runtime-plan.ts';

const { SB_BENCH: mode, SB_BENCH_IMAGE: image, SB_BENCH_DIR: runDir } = process.env;

async function card(dir: string) {
  const reference = path.join(dir, 'reference.wav');
  if (process.env.QUALITY_WAV) fs.copyFileSync(process.env.QUALITY_WAV, reference);
  else fs.writeFileSync(reference, sampleWav(2));
  return buildCard('dt2', {
    dir,
    syx: path.join(repoRoot(), 'firmware/Digitakt_II_OS1.17.syx'),
    systemPackage: false,
    modules: [],
    selection: mode === 'disabled' ? [] : null,
    drive: [{ name: 'reference.wav', file: reference }],
  });
}

// The SHARC worker publishes cumulative counters every 150 blocks. Starting on
// a partial interval would include unrelated work in a short capture.
const reportBlocks = 150;
const blocks = reportBlocks * 3;

async function snapshot(session: Session, tag: string) {
  // The worker hands off a completed block before publishing its tier totals.
  // If the last block arrived first, advance past the handoff by one block.
  let status = await session.status();
  const counters = () => status.audio?.dsp_tiers as Record<string, number>;
  if (Number(status.dsp_frames) - Math.round(Number(counters().audio_s) * 1500) >= reportBlocks) {
    await runToFrame(session, Number(status.dsp_frames) + 1);
    status = await session.status();
  }
  record(session.runDir, tag, status);
  const tiers = counters();
  const block = Number(status.dsp_frames);
  const reported = Math.round(Number(tiers.audio_s) * 1500);
  // The controller can finish a few blocks beyond an absolute frame request.
  expect(Math.abs(block - reported), 'DSP report lag').toBeLessThanOrEqual(8);
  const cfBusy = Number(status.cf.interpreted_instructions);
  const cfTotal =
    cfBusy +
    Number(status.cf.idle_fast_forwarded_instructions) +
    Number(status.cf.ram_clear_fast_forwarded_instructions);
  return {
    block,
    reported,
    cfBusy,
    cfTotal,
    dspBusy: Number(tiers.instructions) - Number(tiers.idle_skip),
    missing: Number(status.audio?.missing_blocks),
    underruns: Number(status.heartbeat.underrun_count),
    stalls: status.heartbeat.stall_count,
    hits: status.heartbeat.mainloop_hits,
  };
}

async function measure(session: Session, tag: string, note: boolean) {
  const file = path.join(session.runDir, tag + '.wav');
  const now = await frames(session);
  const start = Math.ceil((now - 8) / reportBlocks) * reportBlocks;
  await runToFrame(session, start);
  const before = await snapshot(session, tag + '-before');
  await session.client.call('pcm.tap', { action: 'start' });
  await session.client.call('pcm.tap', { action: 'capture', path: file });
  let after: typeof before;
  try {
    if (note) await session.client.inputButton(session.key('TRIG 1'), true);
    await runToFrame(session, start + blocks);
    after = await snapshot(session, tag + '-after');
  } finally {
    await session.client.call('pcm.tap', { action: 'capture_stop' });
    if (note) await session.client.inputButton(session.key('TRIG 1'), false);
  }
  await session.expectNoFault(tag);
  const pcm = pcmStats(file);
  const delta = (key: keyof typeof before) => after[key] - before[key];
  const result = {
    mode,
    tag,
    pcm,
    blocks: delta('block'),
    dspBlocks: delta('reported'),
    cfBusyPerBlock: delta('cfBusy') / delta('block'),
    cfBusyPercent: (delta('cfBusy') * 100) / delta('cfTotal'),
    dspBusyPerBlock: delta('dspBusy') / delta('reported'),
    missing: delta('missing'),
    underruns: delta('underruns'),
    stalls: delta('stalls'),
    mainloop: delta('hits'),
  };
  record(session.runDir, tag + '-result', result);
  expect(result).toMatchObject({ dspBlocks: blocks, missing: 0, underruns: 0, stalls: 0 });
  expect(result.mainloop).toBeGreaterThan(0);
  expect(result.cfBusyPercent).toBeGreaterThan(0);
  expect(result.dspBusyPerBlock).toBeGreaterThan(0);
  expect(pcm.samples).toBe(2 * 32 * result.blocks);
  if (note) expect(pcm.peak).toBeGreaterThan(0.0001);
  else expect(pcm.peak).toBe(0);
}

async function common(session: Session) {
  await session.client.call('run.mode', { mode: 'paused' });
  expect(await frames(session)).toBeLessThan(900);
  await runToFrame(session, 900);
  await measure(session, 'quiet', false);
  await measure(session, 'note', true);
}

describe.skipIf(!mode || !runDir || (!image && mode !== 'stock'))('DT2 Sketchbook guest workload', () => {
  if (mode === 'stock') {
    test('stock project', async () => {
      const session = await Session.start({
        device: 'dt2',
        firmware: '1.17',
        dsp: 'sharc',
        runDir,
        binary: daemonBinary('dt2'),
        cardImage: () => card(runDir!),
      });
      try {
        await common(session);
      } finally {
        await session.close();
      }
    }, 520000);
    return;
  }
  let plan: RuntimePlan, artifacts: string;
  const fixture = withReusablePatchedSession(
    {
      device: 'dt2',
      firmware: '1.17',
      dsp: 'sharc',
      startEmpty: true,
      runDir,
      get binary() {
        return daemonBinary('dt2');
      },
    },
    {
      prepareBaseline: async (session) => {
        artifacts = path.join(session.runDir, 'timing');
        fs.mkdirSync(artifacts, { recursive: true });
        const syx = image!,
          planPath = syx.replace(/\.syx$/, '.plan.json');
        plan = JSON.parse(fs.readFileSync(planPath, 'utf8'));
        rememberShipMap(plan, planPath);
        const cardImage = await card(session.runDir);
        return {
          cardImage,
          preparedImage: {
            syx,
            baseSha256: plan.base.syx_sha256,
            syxSha256: plan.output!.syx_sha256,
            modules: plan.modules.map((id) => id.split('@')[0]!),
          },
          guard: { protect: [], allow_pc: [] },
          relaxedReady: true,
        };
      },
      finishCase: async ({ session }) => {
        record(artifacts, 'status-final', await session.status());
        record(artifacts, 'diagnostics-final', await session.client.call('diagnostics'));
      },
    },
    'Sketchbook guest counters',
  );
  test('bundled image', async () => {
    expect(['disabled', 'enabled']).toContain(mode);
    const runtime = fixture.runtime,
      { session } = runtime;
    await expectRuntimeBoot(runtime);
    validateRuntimePlan(plan, session);
    await drainInputs(session);
    await session.client.call('run.mode', { mode: 'paused' });
    const boot = await bootInfoLoaded(session, plan, mode === 'enabled' ? 2 : 0);
    record(artifacts, 'boot', boot);
    const modules = await withPausedFxProtocol(runtime, (dk) => dk.modules());
    record(artifacts, 'modules', modules);
    expect(boot.safe).toBe(0);
    expect(modules.map((m) => m.name).sort()).toEqual(
      mode === 'enabled' ? ['machine-lab/capicola', 'machine-lab/sketchbook'] : [],
    );
    await common(session);
    if (mode !== 'enabled') return;
    const read = (address: number) => word(session, address);
    const panel = await read((await read(planSymbol(plan, 'tool_view_client') + 4)) + 8);
    const live = planSymbol(plan, 'live_state');
    const advance = (ms: number) => stepWithProgress(session.client, ms * MS);
    const press = async (key: string, func = false) => {
      if (func) {
        await session.client.inputButton(session.key('FUNC'), true);
        await advance(5);
      }
      await session.client.inputTap(session.key(key), 20 * MS);
      await advance(25);
      if (func) {
        await session.client.inputButton(session.key('FUNC'), false);
        await advance(5);
      }
    };
    await advance(300);
    await press('SRC');
    // Use a named project. A scratch-slot trial stayed idle at the record gesture.
    await nativeProject(runtime, artifacts);
    await press('SRC');
    await press('SONG');
    const persist = planSymbol(plan, 'sb_persist');
    for (let i = 0; i < 150 && (await read(persist)) !== 2; ++i) await advance(20);
    expect(await read(persist)).toBe(2);
    for (let i = 0; i < 8 && (await read(panel + 96)) !== 1; ++i) {
      await session.client.inputTurn(encoder('ENC F'), Math.sign(1 - (await read(panel + 96))) * 12);
      await advance(40);
    }
    expect(await read(panel + 96)).toBe(1);
    await press('SRC');
    expect(await read(live + 12)).toBe(0);
    await press('STOP');
    await press('STOP');
    await advance(180);
    await measure(session, 'inactive', true);
    await press('STOP');
    await press('STOP');
    await advance(180);
    await press('SONG', true);
    const state = async (tag: string) => {
      const phase = await read(live + 12);
      const dsp = await dspWords(session, planSymbol(plan, '_sb_state'), 10);
      record(session.runDir, tag, { phase, dsp });
      expect(phase).toBe(2);
      expect(dsp[2]).toBe(2);
      expect(dsp[4]).toBe(0);
      expect(dsp[9]).toBe(3);
      return dsp[3]!;
    };
    const position = await state('active-start');
    await measure(session, 'active', true);
    expect(await state('active-end')).toBeGreaterThan(position);
  }, 520000);
});
