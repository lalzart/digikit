import { captureTempo, takeAddress } from './sketchbook-layout.ts';
import { selectDt2 } from '@digi/regression/runtime/panel-project.ts';
import { trackType } from '@digi/regression/runtime/project-slot.ts';
import { sampleWav } from '@digi/regression/runtime/fixtures.ts';
import fs from 'node:fs';
import path from 'node:path';
import { createHash } from 'node:crypto';
import { describe, expect, test } from 'vitest';
import { encoder, MS, repoRoot, stepWithProgress, word, type Session } from '@digi/test-support';
import { withReusablePatchedSession } from '@digi/regression/reusable-session.ts';
import { expectRuntimeBoot } from '@digi/regression/runtime-boot.ts';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { buildCard } from '@digi/regression/runtime/card-store.ts';
import { bootInfoLoaded } from '@digi/regression/runtime/guest-mailbox.ts';
import { daemonBinary } from '@digi/regression/runtime/devices.ts';
import { dspBytes } from '@digi/regression/runtime/dsp-state.ts';
import { drainInputs } from '@digi/regression/runtime/input-drain.ts';
import { shot } from '@digi/regression/runtime/fx-shot.ts';
import { withPausedFxProtocol } from '@digi/regression/runtime/paused-fx-protocol.ts';
import { planSymbol, rememberShipMap, validateRuntimePlan, type RuntimePlan } from '@digi/regression/runtime/runtime-plan.ts';
import { prepareRuntimePlanModulesOffline } from '@digi/regression/runtime/runtime-plan-modules.ts';
import { overlapCard, testRecorderOverlap } from './recorder-overlap.ts';
import { testAssignment as normalAssignment } from './capicola-active.ts';
import { testAssignment as fullAssignment } from './assignment.ts';
const testAssignment = process.env.SB_ACTIVE_STRETCH === '1' ? fullAssignment : normalAssignment;
import { testReadbackClients } from './readback-clients.ts';

const roots = ['core/live-samples', 'core/tool-view', 'core/ui', 'core/health', 'core/input'];
const hash = (b: Buffer) => createHash('sha256').update(b).digest('hex');
const advance = (s: Session, ms: number) => stepWithProgress(s.client, ms * MS);
async function tap(s: Session, key: string, settle: number, held?: string) {
  if (held) await s.client.inputButton(s.key(held), true);
  try {
    if (held) await advance(s, 5);
    await s.client.inputTap(s.key(key), 20 * MS);
    await advance(s, 25);
  } finally {
    if (held) {
      await s.client.inputButton(s.key(held), false);
      await advance(s, 5);
    }
  }
  if (settle) await advance(s, settle);
}

export const recorderTiming = (
  client: { id: string; file: () => string },
  mode?: string,
  runDir?: string,
  suppliedImage?: string,
) => describe.skipIf(!mode)(`Sketchbook on current DT2 Core (${mode})`, () => {
  const both = process.env.SB_MODE === 'duet';
  const comboFile = (name:string) => path.join(path.dirname(suppliedImage!),name);
  const overlap = mode === 'overlap';
  const patternSteps = mode === 'step128' ? 128 : mode === 'step64' ? 64 : 16;
  const long = patternSteps > 16;
  const step = mode === 'step' || long;
  let dkm: string;
  let plan: RuntimePlan;
  let card: string;
  let artifacts: string;
  const fixture = withReusablePatchedSession(
    {
      device: 'dt2', firmware: '1.17', dsp: 'sharc', startEmpty: true, runDir,
      get binary() { return daemonBinary('dt2'); },
    },
    {
      prepareBaseline: async (session) => {
        artifacts = path.join(session.runDir, 'timing');
        dkm = client.file();
        fs.mkdirSync(artifacts, {recursive: true});
        const filePlan: RuntimePlan | undefined = suppliedImage
          ? JSON.parse(fs.readFileSync(suppliedImage.replace(/\.syx$/, '.plan.json'), 'utf8'))
          : undefined;
        if (suppliedImage && !filePlan?.output) throw new Error('supplied image plan lacks its output hash');
        if (suppliedImage && filePlan) rememberShipMap(filePlan, suppliedImage.replace(/\.syx$/, '.plan.json'));
        const prepared = suppliedImage && filePlan?.output ? {
          plan: filePlan, syx: suppliedImage, preparedImage: {
            syx: suppliedImage, baseSha256: filePlan.base.syx_sha256, syxSha256: filePlan.output.syx_sha256,
            modules: filePlan.modules.map(id => id.split('@')[0]!),
          },
        } : await prepareRuntimePlanModulesOffline(session.options, session.runDir, artifacts,
          ['DKRT_BOOT', 'live_state', 'live_clock', 'tool_view_client'], {modules: overlap
            ? [...roots, 'core/rows', 'core/dyndsp', 'core/dynfx', 'core/lfo-table'] : roots});
        plan = prepared.plan;
        const extra = both ? {modules:[
            {name: 'modules/capicola.dkm',file:comboFile('capicola.dkm')},
            {name: 'services/stretch-renderer.dks',file:comboFile('stretch-renderer.dks')},
            {name: 'ports/dt2-1.17.dkport',file:comboFile('dt2-1.17.dkport')},
          ],selection:['modules/capicola.dkm'],drive:[]} : overlap ? overlapCard(artifacts) : {modules: [], selection: [], drive: []};
        const reference = path.join(artifacts, 'reference.wav');
        if (mode === 'assignment') fs.writeFileSync(reference, sampleWav(2));
        const cardImage = await buildCard('dt2', {
          dir: session.runDir, syx: path.join(repoRoot(), 'firmware/Digitakt_II_OS1.17.syx'),
          systemPackage: false,
          modules: [
            {name: 'digikit/system.dksp', file: prepared.syx.replace(/\.syx$/, '.dksp')},
            {name: 'modules/sketchbook.dkm', file: dkm}, ...extra.modules,
          ], selection: ['modules/sketchbook.dkm', ...extra.selection], drive: mode === 'assignment' ? [{name: 'reference.wav', file: reference}] : extra.drive,
        });
        card = cardImage;
        return {cardImage, preparedImage: prepared.preparedImage, guard: {protect: [], allow_pc: []}, relaxedReady: true};
      },
      finishCase: async ({session}) => {
        record(artifacts, 'status-final', await session.status());
        record(artifacts, 'diagnostics-final', await session.client.call('diagnostics'));
      },
    }, 'Sketchbook recorder');
  test('one-shot recorder timing through the loaded tool', async () => {
    expect(['step', 'step64', 'step128', 'legacy', 'overlap', 'readback', 'assignment']).toContain(mode);
    const runtime = fixture.runtime, { session } = runtime;
    await expectRuntimeBoot(runtime);
    validateRuntimePlan(plan, session);
    await drainInputs(session);
    await session.client.call('run.mode', { mode: 'paused' });
    const boot = await bootInfoLoaded(session, plan, both ? 2 : overlap ? 3 : 1);
    record(artifacts, 'boot', boot);
    const modules = await withPausedFxProtocol(runtime, (dk) => dk.modules());
    record(artifacts, 'modules', modules);
    expect(boot.safe).toBe(0);
    if(both) expect(modules.map(m=>m.name)).toContain('machine-lab/capicola');
    expect(boot.results).toEqual(both ? [0,0] : overlap ? [0, 0, 0] : [0]);
    const sketchbook = modules.find(module => module.name === client.id);
    expect(sketchbook).toBeDefined();
    if (overlap) expect(modules.map(module => module.name)).toEqual(expect.arrayContaining(['digikit/shot', 'test/track-select']));
    const live = planSymbol(plan, 'live_state'), clock = planSymbol(plan, 'live_clock');
    const descriptor = await word(session, planSymbol(plan, 'tool_view_client') + 4);
    const panel = await word(session, descriptor + 8);
    expect(panel).toBeGreaterThan(sketchbook!.cf_base);
    const press = (key: string, held?: string) => tap(session, key, 0, held);
    const read = (addr: number) => word(session, addr);
    const phase = () => read(live + 12);
    const rawStep = async () => (await read(0x43164f98)) >>> 16;
    async function until(check: () => Promise<boolean>, ms: number, label: string) {
      for (let elapsed = 0; elapsed <= Math.max(6000, patternSteps * 140); elapsed += ms) {
        if (await check()) return;
        await advance(session, ms);
      }
      throw new Error(label);
    }
    const move = async (key: string, field: number, target: number) => {
      for (let i = 0; i < 40; ++i) {
        const current = await read(field);
        if (current === target) return;
        await session.client.inputTurn(encoder(key), Math.sign(target - current) * 12);
        await advance(session, 40);
      }
      expect(await read(field), key).toBe(target);
    };
    const wave = Buffer.alloc(65536 * 4);
    for (let t = 0; t < 65536; ++t) {
      wave.writeUInt16BE(t, t * 4);
      wave.writeUInt16BE((((t << 5) | (t >>> 11)) & 0xffff) ^ 0x53b9, t * 4 + 2);
    }
    const file = path.join(artifacts, 'timeline.pcm');
    fs.writeFileSync(file, wave);
    await session.client.call('recorder.model', { file, timeline_input: true });
    const starts = async () => (await session.client.call<{events: {event: string; tick: number}[]}>('recorder.report'))
      .events.filter(e => e.event === 'record').map(e => e.tick);

    async function recorderState(label: string) {
      const controller = await read(0x44f370e0);
      const model = controller ? await read(controller + 16) : 0;
      const state = model ? await read(model + 164) : null;
      record(artifacts, label, {controller, model, state, error: (await read(panel + 76)) | 0});
      return state;
    }
    expect(await recorderState('stock-before-controls'), 'native recorder is ready after cold boot').toBe(0);
    await press('RECORD');
    await press('PLAY', 'FUNC');
    await press('PAGE', 'FUNC');
    const pattern = await read(0x4316501c);
    for (let i = 0; i < 8 && (await read(pattern + 0x1db74)) >>> 16 !== patternSteps; ++i)
      await tap(session, 'PAGE', 100);
    expect((await read(pattern + 0x1db74)) >>> 16).toBe(patternSteps);
    expect((await read(pattern + 0x1db78)) & 0x00ffff00).toBe(0x200);
    await press('NO');
    await press('SRC');
    await press('RECORD');
    await selectDt2(runtime,1,2,2);
    await tap(session,'AMP',150);
    await tap(session,'SRC',150);
    expect(await trackType(session,1)).toBe(2);
    const kitNow = await word(session,0x43165028);
    expect(await read(0x4293b9c8)).toBe(0xcc);
    for (let i=0; i<12 && (await read(kitNow+0x7e))>>>16 !== 256; i++) {
       await session.client.inputTurn(encoder('ENC C'),16);
       await advance(session,100);
    }
    const flag = async () => (await dspBytes(session,0x2559ba,2)).readUInt16LE(0);
    await until(async ()=>(await flag())===256,40,'STRETCH switch in DSP');
    expect((await read(kitNow+0x7e))>>>16).toBe(256);
    await shot(session,artifacts,'on');
    await press('SONG');
    await shot(session, artifacts, 'sketch-defaults');
    if (mode === 'assignment') {
      await testAssignment({session, artifacts, live, panel, pattern, press, move, until});
      await session.expectNoFault('Sketchbook assignment');
      return;
    }
    if (mode === 'readback') {
      await testReadbackClients({session, plan, artifacts, card, live, panel, press, move, until});
      await session.expectNoFault('Sketchbook preview and export');
      return;
    }
    if (overlap) {
      await testRecorderOverlap({ runtime, plan, artifacts, live, clock, panel, press, move, until });
      await session.expectNoFault('Sketchbook replacement with a loaded SDK sample');
      return;
    }
    await move('ENC D', panel + 88, 2); // LEN 4
    const target = long ? patternSteps : step ? 13 : 1;
    const rawTarget = target % patternSteps;
    if (step) {
      await move('ENC F', panel + 96, 2);
      // ColdFire aligns the per-BUF step array after the 53-byte filename to two bytes.
      if (long) {
        // Advance by pages, then turn past the upper limit while transport is stopped.
        await session.client.inputButton(session.key('FUNC'), true);
        await advance(session, 5);
        try {
          const positions = [await read(panel + 214)];
          for (let i = 0; i < 40 && positions.at(-1) !== target; ++i) {
            await session.client.inputTurn(encoder('ENC G'), 12);
            await advance(session, 70);
            const current = await read(panel + 214);
            if (current !== positions.at(-1)) positions.push(current);
          }
          // From step 1 these coarse turns pass 64/128 by one, so reaching the exact
          // last step proves an accepted turn was clamped even if the guest batches input.
          expect(positions[0]).toBe(1);
          expect(positions.at(-1)).toBe(target);
          for (const position of positions.slice(0, -1)) expect(position % 16).toBe(1);
          record(artifacts, 'stopped-step-selector', {patternSteps, positions});
          await session.client.inputTurn(encoder('ENC G'), 48);
          await advance(session, 100);
        } finally {
          await session.client.inputButton(session.key('FUNC'), false);
          await advance(session, 20);
        }
        expect(await read(panel + 214), 'stopped pattern length limits STEP').toBe(target);
      } else {
        await move('ENC G', panel + 214, target);
      }
      await shot(session, artifacts, 'step-settings');
      await press('SONG', 'FUNC');
      expect(await phase()).toBe(0);
      await recorderState('stock-stopped-arm');
      expect((await read(panel + 76)) | 0).toBe(-122);
    }
    await press('PLAY');
    await until(async () => (await read(clock + 8)) === 1, 30, 'sequencer clock');
    // The 16-step case arms on the target: only the next occurrence counts.
    // Long patterns arm early enough to pass every earlier 16-step boundary.
    const armPosition = long ? 3 : rawTarget;
    await until(async () => (await rawStep()) === armPosition - 1, 20, 'preceding step');
    await until(async () => (await rawStep()) === armPosition, 5, 'arm position');
    const armSerial = await read(clock + 28);
    await press('SONG', 'FUNC');
    expect(await phase()).toBe(1);
    expect(await rawStep()).toBe(armPosition);
    if (mode === 'step') {
      await shot(session, artifacts, 'step-armed');
      await move('ENC G', panel + 214, 12);
      await move('ENC A', panel + 4, 1);
      await press('SRC');
    }
    const landmarks: number[] = [];
    if (long) {
      for (let page = 16; page < patternSteps; page += 16) {
        for (const raw of [page, page + 1]) {
          await until(async () => (await rawStep()) === raw, 70, `native position ${raw}`);
          expect(await phase()).toBe(1);
          expect(await starts()).toEqual([]);
          landmarks.push(raw);
        }
      }
    }
    await until(async () => (await rawStep()) === (target - 1) % patternSteps, 20, 'target predecessor');
    expect(await starts()).toEqual([]);
    expect(await phase()).toBe(1);
    let before = await read(0x40966500);
    for (let i = 0; i < 220 && (await rawStep()) !== rawTarget; ++i) {
      before = await read(0x40966500);
      await advance(session, 1);
    }
    expect(await rawStep()).toBe(rawTarget);
    const after = await read(0x40966500);
    await until(async () => (await phase()) === 2, 1, 'recorder starts');
    const onset = (await starts())[0]!;
    expect(onset).toBeGreaterThanOrEqual(before);
    expect(onset).toBeLessThanOrEqual(after + 96);
    const distance = long ? target - armPosition : patternSteps;
    expect(await read(clock + 28)).toBe(armSerial + distance);
    const edge = await read(clock + 32);
    expect(onset - edge).toBeGreaterThanOrEqual(0);
    expect(onset - edge).toBeLessThanOrEqual(96);
    if (long) {
      await until(async () => (await rawStep()) === 1, 10, 'native wrap to panel step 1');
      landmarks.push(rawTarget, 1);
    }
    await until(async () => (await phase()) === 0, 50, 'published take');
    expect(await read(live + 40)).toBe(1);
    expect(await read(live + 24)).toBe(0);
    const gen = await read(live + 20);
    expect(gen).toBeGreaterThan(0);
    const take = takeAddress(live, gen);
    const frames = await read(take + 52), slot = await read(take + 16);
    const tempo = await read(live + captureTempo);
    expect(tempo, 'native 120 BPM').toBe(120 * 120);
    expect(frames, 'four sixteenths of 48 kHz audio').toBe(24000);
    const header = await dspBytes(session, 0x257810 + slot * 20, 20);
    const verifyTake = async () => {
      for (let ch = 0; ch < 2; ++ch) {
        const expected = Buffer.alloc(frames * 2);
        for (let i = 0; i < frames; ++i)
          expected.writeUInt16LE(wave.readUInt16BE(((onset + i) & 0xffff) * 4 + ch * 2), i * 2);
        const addr = 0x8422b9c8 + header.readUInt32LE(ch * 4);
        for (let offset = 0; offset < expected.length; offset += 32768) {
          const chunk = expected.subarray(offset, offset + 32768);
          expect((await dspBytes(session, addr + offset, chunk.length)).equals(chunk)).toBe(true);
        }
      }
    };
    await verifyTake();
    await until(async () => (await read(clock + 28)) >= armSerial + distance + (long ? 4 : 17), 70, 'post-capture edges');
    expect(await starts()).toEqual([onset]);
    if (mode === 'step') {
      await press('SONG');
      await move('ENC A', panel + 4, 0);
      for (const key of ['SONG', 'STOP']) {
        await until(async () => (await rawStep()) === 3, 25, 'arm ahead of target');
        await press('SONG', 'FUNC');
        expect(await phase()).toBe(1);
        await press(key, key === 'SONG' ? 'FUNC' : undefined);
        expect(await phase()).toBe(0);
        expect(await read(live + 20)).toBe(gen);
        expect(await starts()).toEqual([onset]);
        if (key === 'SONG') await advance(session, 160);
      }
      await verifyTake();
    } else if (!long) {
      await move('ENC F', panel + 96, 1);
      await until(async () => (await rawStep()) === 4, 20, 'NOW off the bar');
      await press('SONG', 'FUNC');
      expect(await phase()).toBe(2);
      expect(await rawStep()).toBe(4);
      await until(async () => (await phase()) === 0, 60, 'NOW publishes');
      expect(await read(live + 40)).toBe(2);
    }
    record(artifacts, 'timing-result', {mode, patternSteps, frames, target, armPosition, distance, landmarks, onset, edge, before, after,
      starts: await starts(), tempoMilliBpm: tempo * 1000 / 120,
      samplesCompared: frames * 2, stopPreservationChecked: mode === 'step', runtime: plan.output!.syx_sha256, module: hash(fs.readFileSync(dkm))});
    await session.expectNoFault('loaded recorder timing');
  }, long ? 1_800_000 : 1_200_000);
});
