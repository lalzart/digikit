import { decodeFault, readSettingsRecord, settingsValue } from '@digi/dk-session';
import { word } from '@digi/test-support';
import { replyDiagnostics } from './reply-diagnostics.ts';
import { expect } from 'vitest';
import type { PatchedSession } from '@digi/regression/test-runtime.ts';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { dspWords, frames, runFrames } from '@digi/regression/runtime/dsp-state.ts';
import { bootInfoLoaded } from '@digi/regression/runtime/guest-mailbox.ts';
import { withPausedFxProtocol } from '@digi/regression/runtime/paused-fx-protocol.ts';
import { planSymbol, type RuntimePlan } from '@digi/regression/runtime/runtime-plan.ts';
import { waitForSafeMode, waitForSafeUi } from '../../../core/tests/diag/fault-trace-support.ts';

// An opt-in receive-DMA hold at the board boundary. Neither DSP memory nor the
// firmware image is edited. Even during a hold, the DSP receives each command
// and the CPU gets DMA completions. Only the staged reply fails to refresh.
export async function exerciseReplyHold(runtime: PatchedSession, plan: RuntimePlan): Promise<void> {
  const { session } = runtime;
  await session.client.call('run.mode', { mode: 'paused' });
  const boot = await bootInfoLoaded(session, plan, 0);
  expect(boot).toMatchObject({ safe: 0, reason: 0, loaded: 0, count: 0, coreCause: 0 });
  const readDiagnostic = await replyDiagnostics(session, plan);
  const hold = async (blocks?: number) =>
    (await session.client.call<{ remaining: number }>('dspi2.rx_hold', blocks === undefined ? {} : { blocks })).remaining;
  const sample = async (phase: string) => {
    const result = {
      frame: await frames(session),
      dspBeat: (await dspWords(session, planSymbol(plan, '_dl_beat'), 1))[0]!,
      cpuBeat: await readDiagnostic(1),
      magic: (await readDiagnostic(0)) & 0xffff,
      stopped: await word(session, planSymbol(plan, 'DKRT_DSP_STOPPED')),
      remaining: await hold(),
    };
    record(session.runDir, phase, result);
    expect(result.magic, phase).toBe(0xd1a6);
    return result;
  };

  // The watchdog polls every 1,500 blocks. Establish a moving heartbeat
  // before withholding it; first-boot/no-beat has a different timeout.
  const initial = await sample('hold-initial');
  await runFrames(session, 3600);
  const before = await sample('hold-healthy');
  expect(before.cpuBeat).toBeGreaterThan(initial.cpuBeat);
  expect(before.stopped).toBe(0);

  expect(await hold(600)).toBe(600);
  await runFrames(session, 100);
  const shortStart = await sample('short-start');
  await runFrames(session, 300);
  const shortEnd = await sample('short-late');
  expect(shortEnd.remaining).toBeGreaterThan(0);
  expect(shortEnd.cpuBeat).toBe(shortStart.cpuBeat);
  expect(shortEnd.dspBeat).toBeGreaterThan(shortStart.dspBeat);
  expect(shortEnd.stopped).toBe(0);
  await runFrames(session, 2000);
  const recovered = await sample('short-recovered');
  expect(recovered.remaining).toBe(0);
  expect(recovered.cpuBeat).toBeGreaterThan(shortEnd.cpuBeat);
  expect(recovered.stopped).toBe(0);

  // Leave the long hold armed through the guest's own fault/reset sequence.
  // A new board starts with normal DMA again. Catch the live flag before its
  // persisted fault is read back through the runtime settings protocol.
  expect(await hold(60_000)).toBe(60_000);
  await runFrames(session, 100);
  const longStart = await sample('long-start');
  await runFrames(session, 3500);
  let late = await sample('long-before-timeout');
  for (let i = 0; late.stopped === 0 && i < 14; ++i) {
    await runFrames(session, 250);
    late = await sample('long-watchdog');
  }
  expect(late.stopped).toBe(1);
  expect(late.remaining).toBeGreaterThan(0);
  expect(late.cpuBeat).toBe(longStart.cpuBeat);
  expect(late.dspBeat).toBeGreaterThan(longStart.dspBeat);
  await session.client.call('run.mode', { mode: 'free' });
  await waitForSafeMode(runtime);
  await waitForSafeUi(runtime, plan);
  await session.client.call('run.mode', { mode: 'paused' });
  const safe = await withPausedFxProtocol(runtime, (dk) => dk.info());
  const settings = await withPausedFxProtocol(runtime, readSettingsRecord);
  const fault = decodeFault(settingsValue(settings, 'dk/fault') ?? new Uint8Array());
  record(session.runDir, 'hold-safe-boot', { safe, fault, remaining: await hold() });
  expect(await hold()).toBe(0);
  expect(safe).toMatchObject({ safe_mode: true, boot: { reason: 4, loaded: 0, selected: 0 } });
  expect(fault).toMatchObject({ kind: 'dsp', site: 0, stage: 0, id: 0, step: 0, at: 0 });
  expect(fault?.module || '').toBe('');
}
