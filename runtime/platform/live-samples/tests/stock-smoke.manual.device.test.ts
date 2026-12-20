import fs from 'node:fs';
import path from 'node:path';
import { describe, expect, test } from 'vitest';
import { cloneFile, repoRoot, word } from '@digi/test-support';
import { withReusablePatchedSession } from '@digi/regression/reusable-session.ts';
import { expectRuntimeBoot } from '@digi/regression/runtime-boot.ts';
import { expectStockTone } from './stock-tone.ts';
import { exerciseReplyHold } from './dspi-reply-hold.ts';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { buildCard } from '@digi/regression/runtime/card-store.ts';
import { daemonBinary } from '@digi/regression/runtime/devices.ts';
import { dspWords, frames, runToFrame } from '@digi/regression/runtime/dsp-state.ts';
import { sampleWav } from '@digi/regression/runtime/fixtures.ts';
import { bootInfoLoaded } from '@digi/regression/runtime/guest-mailbox.ts';
import { drainInputs } from '@digi/regression/runtime/input-drain.ts';
import { captureNote, pausedTrigger } from '@digi/regression/runtime/note-capture.ts';
import { withPausedFxProtocol } from '@digi/regression/runtime/paused-fx-protocol.ts';
import { pcmStats } from '@digi/regression/runtime/pcm-files.ts';
import { planSymbol, validateRuntimePlan, type RuntimePlan } from '@digi/regression/runtime/runtime-plan.ts';

const image = process.env.CORE_AUDIO_IMAGE;
const parent = process.env.CORE_AUDIO_RUN;
const savedCard = process.env.CORE_AUDIO_FAULT_CARD;

async function stockContrast(session: Parameters<typeof captureNote>[0], prefix = '') {
  const capture = async (tag: string, noPress: boolean) => {
    const file = path.join(session.runDir, prefix + tag + '.wav');
    const { trigger } = await pausedTrigger(session);
    await captureNote(session, { file, trigger, tag, length: 600, noPress });
    return pcmStats(file);
  };
  return { quiet: await capture('untriggered', true), note: await capture('triggered', false) };
}

// Uses the supplied image verbatim and its matching companion. Both the test sample and the
// empty selection are on a new emulated card. The recorder peer is never enabled.
describe.skipIf(!image || !parent)('DT2 Core with an empty module selection', () => {
  let plan: RuntimePlan;
  const fixture = withReusablePatchedSession(
    {
      device: 'dt2',
      firmware: '1.17',
      dsp: 'sharc',
      startEmpty: true,
      binary: image && parent ? daemonBinary('dt2') : undefined,
      runDir: parent,
    },
    {
      prepareBaseline: async (session) => {
        const base = image!.replace(/\.syx$/, '');
        plan = JSON.parse(fs.readFileSync(base + '.plan.json', 'utf8'));
        if (!plan.output) throw new Error('image plan must include its output hash');
        let cardImage: string;
        if (savedCard) {
          const dir = path.join(session.runDir, 'card');
          fs.mkdirSync(dir, { recursive: true });
          cardImage = path.join(dir, 'card.img');
          cloneFile(path.join(savedCard, 'card.img'), cardImage);
          fs.copyFileSync(path.join(savedCard, 'overlay.bin'), path.join(dir, 'overlay.bin'));
        } else {
          const sample = path.join(session.runDir, 'reference.wav');
          fs.writeFileSync(sample, sampleWav(1));
          cardImage = await buildCard('dt2', {
            dir: session.runDir,
            syx: path.join(repoRoot(), 'firmware/Digitakt_II_OS1.17.syx'),
            systemPackage: false,
            modules: [{ name: 'digikit/system.dksp', file: base + '.dksp' }],
            drive: [{ name: 'reference.wav', file: sample }],
            selection: [],
          });
        }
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
    'Core stock audio',
  );
  test('the DSP heartbeat advances and a stock track plays the seeded sample', async () => {
    const runtime = fixture.runtime;
    const { session } = runtime;
    await expectRuntimeBoot(runtime);
    validateRuntimePlan(plan, session);
    await drainInputs(session);
    await session.client.call('run.mode', { mode: 'paused' });
    const boot = await bootInfoLoaded(session, plan, 0);
    record(session.runDir, 'boot', boot);
    expect(boot).toMatchObject({ safe: 0, reason: 0, loaded: 0, count: 0, coreCause: 0 });
    const info = await withPausedFxProtocol(runtime, (dk) => dk.info());
    record(session.runDir, 'runtime-info', info);
    expect(info.safe_mode).toBe(false);
    expect(info.boot).toMatchObject({ loaded: 0, selected: 0, coreCause: 0 });
    const address = planSymbol(plan, '_dl_beat');
    const beat = async () => (await dspWords(session, address, 1))[0]!;
    const first = await beat();
    // 250 ms heartbeat smoke only. This case does not measure stable-boot time.
    const startedAt = await frames(session);
    await runToFrame(session, startedAt + 375);
    const afterIdle = await beat();
    const stopped = await word(session, planSymbol(plan, 'DKRT_DSP_STOPPED'));
    const settled = await withPausedFxProtocol(runtime, (dk) => dk.info());
    record(session.runDir, 'after-idle', {
      startedAt,
      frame: await frames(session),
      first,
      afterIdle,
      stopped,
      settled,
    });
    expect(stopped).toBe(0);
    expect(settled.safe_mode).toBe(false);
    expect(settled.fault_found).toBe(false);
    expect(settled.boot).toMatchObject({ selected: 0, loaded: 0, coreCause: 0 });
    expect(afterIdle).toBeGreaterThan(first);
    const { quiet, note } = await stockContrast(session);
    const last = await beat();
    record(session.runDir, 'audio', { first, last, quiet, note });
    expect(last).toBeGreaterThan(afterIdle);
    expect(note.peak).toBeGreaterThan(Math.max(0.001, 8 * quiet.peak));
    record(session.runDir, 'reference-energy', expectStockTone(session.runDir, 'triggered.wav', note.peak));
  });
});
