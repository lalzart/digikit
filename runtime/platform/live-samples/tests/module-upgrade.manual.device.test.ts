import { createHash } from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import type { DkSession } from '@digi/dk-session';
import { describe, expect, test } from 'vitest';
import { encoder, MS, repoRoot, stepWithProgress, word, type Session } from '@digi/test-support';
import { withReusablePatchedSession } from '@digi/regression/reusable-session.ts';
import { expectRuntimeBoot } from '@digi/regression/runtime-boot.ts';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { buildCard } from '@digi/regression/runtime/card-store.ts';
import { daemonBinary } from '@digi/regression/runtime/devices.ts';
import { dspBytes, dspWords } from '@digi/regression/runtime/dsp-state.ts';
import { sampleWav } from '@digi/regression/runtime/fixtures.ts';
import { shot } from '@digi/regression/runtime/fx-shot.ts';
import { bootInfoLoaded } from '@digi/regression/runtime/guest-mailbox.ts';
import { loadCode } from '@digi/regression/runtime/load-states.ts';
import { providerFailures } from '@digi/regression/runtime/runtime-menu.ts';
import { drainInputs } from '@digi/regression/runtime/input-drain.ts';
import { captureNote, pausedTrigger } from '@digi/regression/runtime/note-capture.ts';
import { selectDt2 } from '@digi/regression/runtime/panel-project.ts';
import { withPausedFxProtocol } from '@digi/regression/runtime/paused-fx-protocol.ts';
import { pcmStats } from '@digi/regression/runtime/pcm-files.ts';
import { trackType } from '@digi/regression/runtime/project-slot.ts';
import { validateRuntimePlan, type RuntimePlan } from '@digi/regression/runtime/runtime-plan.ts';
import { servicePath } from '@digi/regression/runtime/service-files.ts';

const { CAPI_PACKAGE: base, CAPI_RUN: runDir, CAPI_SCENARIO: scenario } = process.env;
const selected = scenario === 'selected' || scenario === 'live-retire';
const missingHost = scenario === 'missing-bridge';
const selectModule = selected || missingHost;
// Native frames of the November 22 OS 1.17 bespoke image, also captured in digikit-stretch-117-03/switch.
// The top eight pixels contain the transient encoder message. All controls below it must match.
const srcDigest = {
  'capi-off': '9db161274d9742fcc3d3a3006f493aaa2660c12137b23e8a1d71bc798091cd76',
  'capi-on': 'd1fa7cff3a29b9ab9a626fac041df653c1355b42d374832b1e1f3288b6d089fb',
};
async function checkStretchPage(session: Session, state: keyof typeof srcDigest) {
  await shot(session, session.runDir, state);
  const frame = fs.readFileSync(path.join(session.runDir, state + '.oled'));
  const controls = frame.filter((_, i) => i % 8 !== 7);
  expect(createHash('sha256').update(controls).digest('hex'), state + ' STRETCH controls').toBe(srcDigest[state]);
}

const renderer = [
  {
    region: 'hot',
    address: 0x2d7570,
    size: 26870,
    sha: 'a77c759a5d744312d43fe72427c7470d206c3a907ea4819d0c11298bca05803e',
  },
  {
    region: 'cold',
    address: 0x200b0000,
    size: 33234,
    sha: '5efff72c5f074ad9816909e0cb5682b49286799173ad3b38ad060fda70c8ba8a',
  },
] as const;

// Exercise the public module-file and module-selection paths on one native firmware image.
describe.skipIf(!base || !runDir)('loadable Capicola on the stock STRETCH SRC page', () => {
  let plan: RuntimePlan;
  const rig = withReusablePatchedSession(
    {
      device: 'dt2',
      firmware: '1.17',
      dsp: 'sharc',
      startEmpty: true,
      runDir,
      binary: runDir ? daemonBinary('dt2') : undefined,
    },
    {
      async prepareBaseline(session) {
        expect(['selected', 'deselected', 'baseline', 'missing-bridge', 'live-retire', 'transfer']).toContain(
          scenario,
        );
        const pkg = (name: string) => path.join(base!, name);
        plan = JSON.parse(fs.readFileSync(pkg('runtime.plan.json'), 'utf8'));
        const sample = path.join(session.runDir, 'tone.wav');
        fs.writeFileSync(sample, sampleWav(1));
        const service = process.env.CAPI_PROVIDER ?? pkg('stretch-renderer.dks');
        const port = process.env.CAPI_PORT ?? pkg('dt2-1.17.dkport');
        const modules = [
          { name: 'digikit/system.dksp', file: pkg('runtime.dksp') },
          { name: 'modules/sketchbook.dkm', file: path.join(process.env.OLD_KIT!, 'sketchbook.dkm') },
        ];
        if (scenario !== 'transfer')
          modules.push({ name: 'modules/capicola.dkm', file: process.env.CAPI_DKM ?? pkg('capicola.dkm') });
        if (scenario !== 'baseline') {
          modules.push(
            { name: servicePath('stretch-renderer'), file: service },
            { name: 'ports/dt2-1.17.dkport', file: port },
          );
        }
        const selection: string[] = [];

        const cardImage = await buildCard('dt2', {
          dir: session.runDir,
          syx: path.join(repoRoot(), 'firmware/Digitakt_II_OS1.17.syx'),
          systemPackage: false,
          drive: [{ name: 'tone.wav', file: sample }],
          modules,
          selection,
        });
        return {
          cardImage,
          relaxedReady: true,
          guard: { protect: [], allow_pc: [] },
          preparedImage: {
            syx: pkg('runtime.syx'),
            baseSha256: plan.base.syx_sha256,
            syxSha256: plan.output!.syx_sha256,
            modules: plan.modules.map((id) => id.split('@')[0]!),
          },
        };
      },
      async finishCase({ session }) {
        await session.expectNoFault('Capicola module selection and playback');
      },
    },
    'Loadable Capicola',
  );

  test('upgrade only Sketchbook on the existing card files', async () => {
    const rt = rig.runtime;
    const { session } = rt;
    await expectRuntimeBoot(rt);
    validateRuntimePlan(plan, session);
    await drainInputs(session);
    await session.client.call('run.mode', { mode: 'paused' });

    const boot=await bootInfoLoaded(session,plan,0);
    expect(boot).toMatchObject({safe:0,count:0,loaded:0});
    const result = await withPausedFxProtocol(rt, async dk => {
      const info=await dk.info();
      expect(info.image_id).toBe('26d451e047db0806');
      expect(info.safe_mode).toBe(false);
      const dest='modules/sketchbook.dkm';
      const oldBytes=fs.readFileSync(path.join(process.env.OLD_KIT!,'sketchbook.dkm'));
      const newBytes=fs.readFileSync(path.join(base!,'sketchbook.dkm'));
      const keep=[
        ['modules/capicola.dkm','capicola.dkm'],
        ['services/stretch-renderer.dks','stretch-renderer.dks'],
        ['ports/dt2-1.17.dkport','dt2-1.17.dkport'],
        ['digikit/system.dksp','runtime.dksp'],
      ];
      expect(await dk.verifyFile(dest,oldBytes)).toBe(true);
      const write=async (bytes:Buffer)=>{
        let acknowledged=0;
        await dk.put(dest,bytes,n=>{acknowledged=n;});
        expect(acknowledged).toBe(bytes.length);
        expect(await dk.verifyFile(dest,bytes)).toBe(true);
        const data=Buffer.alloc(bytes.length);
        for (let offset=0;offset<bytes.length;offset+=768){
          const part=await dk.read(dest,offset,Math.min(768,bytes.length-offset));
          expect(part.size).toEqual(bytes.length);
          data.set(part.bytes,offset);
        }
        expect(data.equals(bytes)).toBe(true);
        return createHash('sha256').update(data).digest('hex');
      };
      const updated=await write(newBytes);
      for (const [key,file] of keep) expect(await dk.verifyFile(key!,fs.readFileSync(path.join(process.env.OLD_KIT!,file!))),key).toBe(true);
      await dk.select([dest,'modules/capicola.dkm']);
      return {image:info.image_id,updated,unchanged:keep.map(k=>k[0]),bytes:newBytes.length};
    });
    record(session.runDir,'upgrade',result);
  },600_000);
});
