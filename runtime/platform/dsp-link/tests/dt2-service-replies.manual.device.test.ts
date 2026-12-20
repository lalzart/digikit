import fs from 'node:fs';
import path from 'node:path';
import { describe, expect, test } from 'vitest';
import { repoRoot } from '@digi/test-support';
import { withReusablePatchedSession } from '@digi/regression/reusable-session.ts';
import { expectRuntimeBoot } from '@digi/regression/runtime-boot.ts';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { buildCard } from '@digi/regression/runtime/card-store.ts';
import { daemonBinary } from '@digi/regression/runtime/devices.ts';
import { bootInfoLoaded } from '@digi/regression/runtime/guest-mailbox.ts';
import { loadCode, stateName } from '@digi/regression/runtime/load-states.ts';
import { withPausedFxProtocol } from '@digi/regression/runtime/paused-fx-protocol.ts';
import { type RuntimePlan, validateRuntimePlan } from '@digi/regression/runtime/runtime-plan.ts';

// Run the "runtime" regression project for this filename with the stock-audio image and
// a fresh run directory. SKETCHBOOK_COMPANIONS contains the DT2 port, samples, machines,
// FX, SHOT and Freqshift packages. A second run can substitute only the two older services.
const image = process.env.CORE_AUDIO_IMAGE;
const runDir = process.env.CORE_AUDIO_RUN;
const companions = process.env.SKETCHBOOK_COMPANIONS;
// Supply the machine and FX service packages built before the DT2 reply extension to test refusal.
const legacyDir = process.env.DT2_LEGACY_SERVICES;
const enabled = Boolean(image && runDir && companions);

describe.skipIf(!enabled)('DT2 versioned DSP reply imports', () => {
  let plan: RuntimePlan;
  const fixture = withReusablePatchedSession(
    {
      device: 'dt2',
      firmware: '1.17',
      dsp: 'sharc',
      startEmpty: true,
      binary: enabled ? daemonBinary('dt2') : undefined,
      runDir,
    },
    {
      prepareBaseline: async (session) => {
        const base = image!.replace(/\.syx$/, '');
        plan = JSON.parse(fs.readFileSync(base + '.plan.json', 'utf8'));
        if (!plan.output) throw new Error('image plan must include its output hash');
        const selection = ['modules/shot.dkm', 'modules/freqshift.dkm'];
        const cardImage = await buildCard('dt2', {
          dir: session.runDir,
          syx: path.join(repoRoot(), 'firmware/Digitakt_II_OS1.17.syx'),
          systemPackage: false,
          modules: [
            { name: 'digikit/system.dksp', file: base + '.dksp' },
            ...['ports/dt2-1.17.dkport', 'services/samples.dks', ...selection].map((name) => ({
              name,
              file: path.join(companions!, path.basename(name)),
            })),
            ...['machines.dks', 'fx.dks'].map((name) => ({
              name: 'services/' + name,
              file: path.join(legacyDir ?? companions!, name),
            })),
          ],
          selection,
        });
        return {
          cardImage,
          relaxedReady: true,
          guard: { protect: [], allow_pc: [] },
          preparedImage: {
            syx: image!,
            baseSha256: plan.base.syx_sha256,
            syxSha256: plan.output.syx_sha256,
            modules: plan.modules.map((id) => id.split('@')[0]!),
          },
        };
      },
      finishCase: async ({ session }) => {
        record(session.runDir, 'final-status', await session.status());
      },
    },
    'DT2 service reply compatibility',
  );
  test(
    legacyDir
      ? 'refuses both modules with previous machine and FX services'
      : 'loads both modules with matching services',
    async () => {
      const runtime = fixture.runtime;
      const { session } = runtime;
      await expectRuntimeBoot(runtime);
      validateRuntimePlan(plan, session);
      await session.client.call('run.mode', { mode: 'paused' });
      const boot = await bootInfoLoaded(session, plan, 2);
      const modules = await withPausedFxProtocol(runtime, (dk) => dk.modules());
      const states = boot.states.map(stateName);
      record(session.runDir, 'service-replies', { boot, states, modules });
      expect(boot).toMatchObject({ safe: 0, coreCause: 0, loaded: legacyDir ? 0 : 2 });
      expect(states).toEqual(legacyDir ? ['REFUSED', 'REFUSED'] : ['ACTIVE', 'ACTIVE']);
      expect(boot.results).toEqual(legacyDir ? [loadCode('E_MISSING'), loadCode('E_MISSING')] : [0, 0]);
      expect(modules.map((m) => m.name).sort()).toEqual(legacyDir ? [] : ['digikit/freqshift', 'digikit/shot']);
    },
  );
});
