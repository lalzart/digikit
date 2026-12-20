import { planeCount } from './sketchbook-layout.ts';
import { nativeProject } from './restore-project.ts';
import { verifyMachineDisplay, verifyMachineTile } from './source-display.ts';
// OS 1.17, combined image, new throwaway project. Only front-panel input, passive
// reads and output taps. In particular the assignment path has no service fallback.
import { createHash } from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { describe, expect, test } from 'vitest';
import { encoder, MS, repoRoot, stepWithProgress, word } from '@digi/test-support';
import { withReusablePatchedSession } from '@digi/regression/reusable-session.ts';
import { expectRuntimeBoot } from '@digi/regression/runtime-boot.ts';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { buildCard } from '@digi/regression/runtime/card-store.ts';
import { daemonBinary } from '@digi/regression/runtime/devices.ts';
import { bootInfoLoaded } from '@digi/regression/runtime/guest-mailbox.ts';
import { dspBytes } from '@digi/regression/runtime/dsp-state.ts';
import { drainInputs } from '@digi/regression/runtime/input-drain.ts';
import { sampleWav } from '@digi/regression/runtime/fixtures.ts';
import { shot } from '@digi/regression/runtime/fx-shot.ts';
import { readPcm } from '@digi/regression/runtime/pcm-files.ts';
import { withPausedFxProtocol } from '@digi/regression/runtime/paused-fx-protocol.ts';
import {
  planSymbol,
  rememberShipMap,
  validateRuntimePlan,
  type RuntimePlan,
} from '@digi/regression/runtime/runtime-plan.ts';

const { SKETCHBOOK_RUN: runDir, SKETCHBOOK_TEST_IMAGE: image, SKETCHBOOK_DKM: dkm } = process.env;
const fromSrc = process.env.SKETCHBOOK_SRC_TRIAL === 'machines';
const carry = process.env.SB_MACHINE_CARRY === '1';
const project = fromSrc && process.env.SKETCHBOOK_RESTORE_TRIAL === '1';
const overlap = process.env.SB_OVERLAP === '1';
const savedBank = project && !overlap;
const frozenBank = !project && (fromSrc || carry) && process.env.SB_FROZEN === '1';
const useCapicola = process.env.SB_STOCK_STRETCH !== '1';
const machines = [
  { name: 'grid', id: 4, downs: 5, track: 2 },
  { name: 'repitch', id: 3, downs: 3, track: 3 },
  { name: 'werp', id: 1, downs: 1, track: 4 },
  { name: 'stretch', id: 2, downs: 2, track: 5 },
];
const selected = process.env.SB_MACHINES?.split(',') ?? machines.map((m) => m.name);
const targets = machines.filter((m) => selected.includes(m.name));

describe.skipIf(!image || !runDir || !dkm)('Sketchbook with Capicola', () => {
  let plan: RuntimePlan;
  let artifacts: string;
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
        const planFile = image!.replace(/\.syx$/, '.plan.json');
        plan = JSON.parse(fs.readFileSync(planFile, 'utf8'));
        if (!plan.output) throw new Error('supplied image plan lacks its output hash');
        rememberShipMap(plan, planFile);
        const pkg = (name: string) => path.join(path.dirname(image!), name);
        const sample = path.join(artifacts, 'reference.wav');
        fs.writeFileSync(sample, sampleWav(2));
        const cardImage = await buildCard('dt2', {
          dir: session.runDir,
          syx: path.join(repoRoot(), 'firmware/Digitakt_II_OS1.17.syx'),
          systemPackage: false,
          modules: [
            { name: 'digikit/system.dksp', file: image!.replace(/\.syx$/, '.dksp') },
            { name: 'modules/sketchbook.dkm', file: dkm! },
            { name: 'modules/capicola.dkm', file: pkg('capicola.dkm') },
            { name: 'services/stretch-renderer.dks', file: pkg('stretch-renderer.dks') },
            { name: 'ports/dt2-1.17.dkport', file: pkg('dt2-1.17.dkport') },
          ],
          selection: ['modules/capicola.dkm', 'modules/sketchbook.dkm'],
          drive: [{ name: 'reference.wav', file: sample }],
        });
        return {
          cardImage,
          guard: { protect: [], allow_pc: [] },
          relaxedReady: true,
          preparedImage: {
            syx: image!,
            baseSha256: plan.base.syx_sha256,
            syxSha256: plan.output.syx_sha256,
            modules: plan.modules.map((m) => m.split('@')[0]!),
          },
        };
      },
      finishCase: async ({ session }) => {
        record(artifacts, 'status-final', await session.status());
        record(artifacts, 'diagnostics-final', await session.client.call('diagnostics'));
      },
    },
    'Sketchbook multi-machine playback',
  );

  test('assign and play MAIN from other machines, then return to stock', async () => {
    expect(targets.length).toBe(selected.length);
    const runtime = fixture.runtime;
    const { session } = runtime;
    await expectRuntimeBoot(runtime);
    validateRuntimePlan(plan, session);
    await drainInputs(session);
    await session.client.call('run.mode', { mode: 'paused' });
    const boot = await bootInfoLoaded(session, plan, 2);
    record(artifacts, 'boot', boot);
    const modules = await withPausedFxProtocol(runtime, (dk) => dk.modules());
    record(artifacts, 'modules', modules);
    expect(boot.safe).toBe(0);
    expect(boot.results).toEqual([0, 0]);
    expect(modules.map((m) => m.name)).toEqual(['machine-lab/capicola', 'machine-lab/sketchbook']);
    const read = (a: number) => word(session, a);
    const advance = (ms: number) => stepWithProgress(session.client, ms * MS);
    const tap = async (key: string, held?: string) => {
      if (held) await session.client.inputButton(session.key(held), true);
      try {
        if (held) await advance(5);
        await session.client.inputTap(session.key(key), 20 * MS);
        await advance(25);
      } finally {
        if (held) {
          await session.client.inputButton(session.key(held), false);
          await advance(5);
        }
      }
    };
    const panel = await read((await read(planSymbol(plan, 'tool_view_client') + 4)) + 8);
    if (project) {
      await tap('SRC');
      await nativeProject(runtime, artifacts);
      await tap('SRC');
    }
    const kit = await read(0x43165028);
    const pattern = await read(0x4316501c);
    const live = planSymbol(plan, 'live_state');
    const sb = planSymbol(plan, 'sb_kit');
    const waitForProject = async (phase: number, tag: string) => {
      const status = planSymbol(plan, 'sb_persist');
      for (let i = 0; i < 150; ++i) {
        const state = await read(status);
        if (state === phase || state === 6) break;
        await advance(40);
      }
      const result = {
        phase: await read(status), error: (await read(status + 4)) | 0,
        id: await read(status + 8), tracks: await read(status + 12),
      };
      record(artifacts, tag, result);
      expect(result).toMatchObject({ phase, error: 0 });
      return result;
    };
    const snapshot = async (t: number) => ({
      machine: (await read(kit + (t - 1) * 0x450 + 0xd6)) >>> 24,
      slot: (await read(kit + (t - 1) * 0x450 + 0x80)) >>> 16,
      length: (await read(pattern + (t - 1) * 0x6a5 + 0x481)) >>> 24,
      source: (await read(sb + 8 + t - 1)) >>> 24,
      mode: await read(panel),
      error: (await read(panel + 76)) | 0,
    });
    const hashStock = async () =>
      createHash('sha256')
        .update(await dspBytes(session, 0x257810, 1024 * 20))
        .digest('hex');
    const stock = await hashStock();
    const select = async (t: number) => {
      await tap('TRIG ' + t, 'TRK');
      await advance(40);
    };
    const before = new Map<number, number>();
    await tap('RECORD');
    await tap('PLAY', 'FUNC');
    await tap('RECORD');
    await tap('SRC');
    const changeMachine = async ({ track, id, downs, name }: (typeof targets)[number]) => {
      await select(track);
      expect((await snapshot(track)).machine).toBe(0);
      await tap('SRC', 'FUNC');
      await advance(70);
      for (let n = 0; n < downs; n++) await tap('DOWN');
      await tap('YES');
      await tap('YES');
      await advance(70);
      const state = await snapshot(track);
      record(artifacts, name + '-machine', state);
      expect(state.machine, name + ' machine').toBe(id);
      before.set(track, state.length);
      await tap('AMP');
    };
    if (!carry) for (const target of targets) await changeMachine(target);
    if (carry) expect(fromSrc || overlap).toBe(false);
    await select(1);
    await tap('SRC');
    await tap('SONG');
    if (project) await waitForProject(2, 'project-ready');
    const move = async (key: string, offset: number, target: number) => {
      for (let n = 0; n < 12; n++) {
        const v = await read(panel + offset);
        if (v === target) return;
        await session.client.inputTurn(encoder(key), Math.sign(target - v) * 12);
        await advance(40);
      }
      expect(await read(panel + offset), key).toBe(target);
    };
    await move('ENC D', 88, 2); // four steps: enough for the first GRID slice to contain the note
    await move('ENC F', 96, 1); // NOW
    await tap('SRC');
    const take = async (tag: string) => {
      await tap('SONG', 'FUNC');
      await tap('TRIG 1');
      for (let n = 0; n < 50 && (await read(live + 12)) !== 0; n++) await advance(40);
      const raw = await dspBytes(session, planSymbol(plan, '_ex_live'), 32);
      const hdr = Array.from({ length: 8 }, (_, i) => raw.readUInt32LE(i * 4));
      const frames = Math.ceil((4 * 86400000) / (await read(0x402b67fc)));
      record(artifacts, tag, { hdr, frames, phase: await read(live + 12), error: (await read(panel + 76)) | 0 });
      expect(await read(live + 12)).toBe(0);
      expect(hdr.slice(2, 5)).toEqual([frames, 48000, 1]);
      for (const addr of hdr.slice(0, 2)) {
        expect(addr).toBeGreaterThanOrEqual(0x8422b9c8 + 32);
        expect(addr + frames * 2 + 16).toBeLessThanOrEqual(0x8422b9c8 + 392 * 1024 * 1024);
      }
      return hdr;
    };
    const first = await take('take-1');
    await tap('SONG');
    if (fromSrc) {
      // No spare reference in a live trial. A pin would mask early disposal.
      if (savedBank) {
        await tap('TRIG 8', 'SONG');
        const saved = await waitForProject(4, 'project-handoff');
        expect(saved.tracks).toBe(1 << 7);
      } else if (frozenBank) {
        await tap('YES', 'FUNC');
        await advance(70);
        await tap('TRIG 8');
      }
      if (savedBank || frozenBank) expect(await snapshot(8)).toMatchObject({source: savedBank ? 21 : 5, error: 0});
      await tap('SRC');
    }
    for (const { name, track, id } of targets) {
      if (fromSrc) {
        await tap('AMP');
        await select(track);
        await tap('SRC');
        await advance(70);
        await shot(session, artifacts, name + '-before');
        const open = async (tag: string) => {
          await session.client.inputTurn(encoder('ENC D'), 1);
          await advance(65);
          await tap('LEFT');
          await advance(50);
          await shot(session, artifacts, name + tag);
        };
        const original = await snapshot(track);
        await open('-bank');
        if (savedBank || frozenBank) {
          for (let i = 0; i < 4; i++) await tap('DOWN');
        }
        await tap('YES');
        await advance(70);
        if (savedBank) await waitForProject(4, name + '-saved');
        const linked = await snapshot(track);
        // The stock CLEAR TRACK SEQUENCE confirmation can still cover
        // the first source field in a short single-track run.
        if (targets.length === 1) await advance(650);
        await shot(session, artifacts, name + '-tile');
        record(artifacts, name + '-src', {original, linked});
        expect(linked, name + ' SRC assignment').toMatchObject({
          machine: id, slot: 0, source: savedBank ? 21 : frozenBank ? 5 : 1, length: before.get(track), error: 0,
        });
        await open('-current');
        await tap('NO');
        await advance(60);
        expect(await snapshot(track)).toEqual(linked);
        verifyMachineDisplay(artifacts, name, linked.source);
        continue;
      }
      if (carry && frozenBank) {
        await tap('TRIG ' + track, 'SONG');
        for (let i = 0; i < 12 && (await snapshot(track)).source !== 5; ++i) await advance(25);
        const assigned = await snapshot(track);
        record(artifacts, name + '-freeze', assigned);
        expect(assigned).toMatchObject({ machine: 0, slot: 0, source: 5, mode: 0, error: 0 });
        continue;
      }
      await tap('YES');
      const waiting = await snapshot(track);
      await tap('TRIG ' + track);
      const assigned = await snapshot(track);
      record(artifacts, name + '-assign', { waiting, assigned });
      if (assigned.mode !== 0 || assigned.error !== 0) await shot(session, artifacts, name + '-issue');
      expect(waiting.mode, name + ' prompt').toBe(3);
      if (carry) {
        expect(assigned).toMatchObject({ machine: 0, slot: 0, source: 1, mode: 0, error: 0 });
        continue;
      }
      expect(assigned, name + ' assigned').toMatchObject({
        machine: id,
        slot: 0,
        source: 1,
        mode: 0,
        error: 0,
        length: before.get(track),
      });
    }
    if (!fromSrc) await tap('SRC');
    if (carry) {
      for (const target of targets) {
        await changeMachine(target);
        await tap('SRC');
        // The earlier sequence clear can cover the first target's tile.
        await advance(target === targets[0] ? 750 : 80);
        const { track, id, name } = target;
        const renderer = (await read(sb + 24 + track - 1)) >>> 24;
        const state = { ...(await snapshot(track)), renderer };
        record(artifacts, name + '-carry', state);
        await shot(session, artifacts, name + '-carry');
        expect(state).toMatchObject({ machine: id, renderer: id, slot: 0, source: frozenBank ? 5 : 1, error: 0 });
        verifyMachineTile(artifacts, name + '-carry', state.source);
      }
    }
    const audition = async (t: number, tag: string, hdr: number[]) => {
      const file = path.join(artifacts, tag + '.wav');
      const key = session.key('TRIG ' + t);
      const voices = async () =>
        Promise.all(
          [0, 1].map(async (ch) => {
            const m = await dspBytes(session, 0x2412cc + ((t - 1) * 2 + ch) * 0x1d8, 444);
            return { ptr: m.readUInt32LE(0), frames: m.readUInt32LE(392), active: m[440], phase: m.readUInt32LE(436) };
          }),
        );
      await session.client.call('pcm.tap', { action: 'start' });
      await session.client.call('pcm.tap', { action: 'capture', path: file });
      let voice;
      try {
        await session.client.inputButton(key, true);
        // WERP renders short grains. Sample both lanes around the first
        // grain instead of insisting on an active grain exactly at 18 ms.
        const observations = [];
        let elapsed = 0;
        for (const when of (t === 4 ? [6, 8, 10, 12, 14, 16, 18, 25, 40, 60, 80, 100, 140] : [18])) {
          await advance(when - elapsed);
          elapsed = when;
          observations.push({when, pair: await voices()});
        }
        record(artifacts, tag + '-timing', observations);
        voice = (observations.find(o => o.pair.every(v => v.active === 1)) ?? observations.at(-1)!).pair;
        // At a slow native REPITCH BARS setting the initial recorded
        // silence can outlast a 168 ms pad test.
        if (t === 5) {
          const capi = [];
          for (const lane of [8, 9]) {
            const state = await dspBytes(session, 0x200e0000 + lane * 0x400, 0x400);
            capi.push({playing: state.readUInt32LE(4), ptr: state.readUInt32LE(0x37c)});
          }
          record(artifacts, tag + '-renderer', capi);
          const on = useCapicola && tag !== 'stretch-first';
          for (const [ch, state] of capi.entries()) {
            expect.soft(state, tag + ' Capicola lane ' + ch).toEqual({
              playing: on ? 1 : 0, ptr: on ? hdr[ch] : 0,
            });
          }
        }
        await advance((t === 3 || t === 5 ? 500 : 168) - elapsed);
      } finally {
        await session.client.inputButton(key, false);
        await session.client.call('pcm.tap', { action: 'capture_stop' });
      }
      const data = readPcm(file);
      const peaks = [0, 1].map((ch) => data.reduce((p, v, i) => (i % 2 === ch ? Math.max(p, Math.abs(v)) : p), 0));
      record(artifacts, tag, { voice, peaks, track: await snapshot(t), hdr });
      for (const [ch, v] of voice.entries())
        expect.soft(v, tag + ' ch ' + ch).toMatchObject({ ptr: hdr[ch], active: 1, frames: hdr[2] });
      expect.soft(Math.min(...peaks), tag + ' stereo audio').toBeGreaterThan(0.0001);
      if (t === 5) {
        // This four-step recording peaked below 0.0011 without the
        // private source gain. A readable pointer alone sounded too quiet.
        expect.soft(Math.min(...peaks), tag + ' private source level').toBeGreaterThan(0.005);
      }
      expect.soft(Math.max(...peaks), tag + ' headroom').toBeLessThan(1);
      await tap('STOP');
      await tap('STOP');
    };
    for (const m of targets) await audition(m.track, m.name + '-first', first);
    if (selected.includes('stretch') && useCapicola) {
      await tap('AMP');
      await select(5);
      await tap('SRC');
      await advance(70);
      const flag = async () => (await dspBytes(session, 0x2559ba + 4 * 0x60, 2)).readUInt16LE(0);
      expect(await flag()).toBe(0);
      for (let i = 0; i < 12 && (await flag()) !== 256; ++i) {
        await session.client.inputTurn(encoder('ENC C'), 16);
        await advance(100);
      }
      await shot(session, artifacts, 'stretch-capi');
      expect(await flag()).toBe(256);
      await audition(5, 'stretch-capi', first);
    }
    if (overlap) {
      // Hold exactly one reader over a real replacement. A second track or
      // an F/S alias could hide premature reclamation of the first take.
      expect(targets).toHaveLength(1);
      expect(frozenBank).toBe(false);
      const { track, name } = targets[0]!;
      const key = session.key('TRIG ' + track);
      const inspect = async (ms: number) => {
        const lanes = [];
        for (const lane of [2 * track - 2, 2 * track - 1]) {
          const voice = await dspBytes(session, 0x2412cc + lane * 0x1d8, 444);
          const selector = await dspBytes(session, 0x250738 + lane * 0xdc, 4);
          lanes.push({
            selector: selector.readUInt32LE(0),
            ptr: voice.readUInt32LE(0),
            phase: voice.readUInt32LE(436),
            active: voice[440],
            stopped: voice[441],
            seed: voice[442],
          });
        }
        const rows = await dspBytes(session, planSymbol(plan, '_dv_buf_planes'), planeCount * 12);
        const retained = Array.from({ length: rows.length / 12 }, (_, i) => rows.readUInt32LE(i * 12)).includes(
          first[0]!,
        );
        const liveRow = await dspBytes(session, planSymbol(plan, '_ex_live'), 32);
        const hdr = Array.from({ length: 8 }, (_, i) => liveRow.readUInt32LE(i * 4));
        return { ms, lanes, retained, hdr };
      };
      await tap('SONG', 'FUNC');
      await tap('TRIG 1');
      await advance(445);
      const snapshots: Awaited<ReturnType<typeof inspect>>[] = [];
      const heldFile = path.join(artifacts, name + '-held.wav');
      await session.client.call('pcm.tap', { action: 'start' });
      await session.client.call('pcm.tap', { action: 'capture', path: heldFile });
      await session.client.inputButton(key, true);
      try {
        let elapsed = 0;
        for (const ms of [8, 18, 45, 90, 145, 147, 147.5, 148, 148.5, 149, 149.5, 150, 170, 200, 280, 310, 445, 600]) {
          await advance(ms - elapsed);
          elapsed = ms;
          snapshots.push(await inspect(ms));
          record(artifacts, 'overlap', snapshots);
        }
      } finally {
        await session.client.inputButton(key, false);
        await session.client.call('pcm.tap', { action: 'capture_stop' });
      }
      const replacement = snapshots.at(-1)!.hdr;
      expect(await read(live + 12)).toBe(0);
      expect(replacement[7]).not.toBe(first[7]);
      expect(replacement[2]).toBe(first[2]);
      for (const ch of [0, 1]) expect(replacement[ch]).not.toBe(first[ch]);
      await advance(80);
      record(artifacts, 'released', await inspect(680));
      await tap('STOP');
      await tap('STOP');
      await advance(100);
      record(artifacts, 'stopped', await inspect(870));
      await audition(track, name + '-replaced', replacement);
      const done = await inspect(0);
      record(artifacts, 'retired', done);
      expect(done.retained, 'old audio released after retrigger').toBe(false);
      const held = readPcm(heldFile);
      expect(held.length).toBeGreaterThan(2 * 48000 * 0.59);
      expect(held.every(Number.isFinite)).toBe(true);
      for (const snap of snapshots) {
        expect(snap.retained, 'held recording at ' + snap.ms).toBe(true);
        expect(snap.lanes.map((v) => v.ptr)).toEqual(first.slice(0, 2));
      }
      if (name === 'werp') {
        expect(snapshots.some((s) => s.hdr[7] === replacement[7] && s.lanes.every((v) => !v.active))).toBe(true);
        const late = snapshots.filter((s) => s.hdr[7] === replacement[7]);
        expect(new Set(late.map((s) => s.lanes[0]!.phase)).size).toBeGreaterThan(1);
      }
      expect(await hashStock()).toBe(stock);
      await session.expectNoFault(name + ' across replacement');
      record(artifacts, 'completed', { stock, selected });
      return;
    }
    const second = await take('take-2');
    for (let ch = 0; ch < 2; ch++) expect(second[ch]).not.toBe(first[ch]);
    for (const m of targets)
      await audition(m.track, m.name + '-replaced', savedBank || frozenBank ? first : second);
    expect(await hashStock()).toBe(stock);
    if (selected.includes('grid')) {
      // Enter SRC from another page so a repeated SRC does not toggle GRID to page two.
      await tap('AMP');
      await select(2);
      await tap('SRC');
      await session.client.inputTurn(encoder('ENC D'), 1);
      await advance(65);
      await tap('UP');
      await tap('DOWN');
      await tap('YES');
      await advance(80);
      const reverted = await snapshot(2);
      record(artifacts, 'grid-reverted', reverted);
      expect(reverted.slot).toBe(1);
      const h = await dspBytes(session, 0x257810 + 20, 20);
      const ordinary = [0x8422b9c8 + h.readUInt32LE(0), 0x8422b9c8 + h.readUInt32LE(4), h.readUInt32LE(8) / 2];
      await audition(2, 'grid-stock', ordinary);
      expect(await hashStock()).toBe(stock);
    }
    record(artifacts, 'completed', { stock, selected });
    await session.expectNoFault('Sketchbook machine assignment');
  }, 900_000);
});
