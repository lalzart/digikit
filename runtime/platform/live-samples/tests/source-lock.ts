import { expect } from 'vitest';
import { encoder, MS, stepWithProgress, word } from '@digi/test-support';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { shot } from '@digi/regression/runtime/fx-shot.ts';
import { dspBytes, dspWords } from '@digi/regression/runtime/dsp-state.ts';
import { planSymbol } from '@digi/regression/runtime/runtime-plan.ts';

import type { SelectorTrial } from './source-picker.ts';
import { verifyLockPlayback, expectSampleOne } from './source-display.ts';

// ONESHOT T9, factory kit on the disposable reference card. First prove
// step 1 triggers the live buffer, then lock a different native sample.
// A short tap on a trig can toggle it, so enter the held edit first.
export async function verifySourceLock({ session, artifacts, plan, slots, press }: SelectorTrial) {
  const read = (addr: number) => word(session, addr);
  const wait = (ms: number) => stepWithProgress(session.client, ms * MS);
  const inspect = async (tag: string) => {
    await wait(66);
    await shot(session, artifacts, tag);
    record(artifacts, tag + '-track', {
      bind: (await read(planSymbol(plan, 'sb_kit') + 16)) >>> 24,
      slot: await slots(9),
    });
  };
  const voices = async (tag: string) => {
    const v = await Promise.all(
      [0, 1].map(async (ch) => {
        const m = await dspBytes(session, 0x2412cc + (16 + ch) * 0x1d8, 444);
        return {
          ptr: m.readUInt32LE(0),
          frames: m.readUInt32LE(392),
          flags: m.readUInt32LE(440),
          phase: m.readUInt32LE(436),
        };
      }),
    );
    record(artifacts, tag, v);
  };
  const live = await dspWords(session, planSymbol(plan, '_ex_live'), 8);
  const stock = await dspWords(session, 0x257810 + 20, 5);
  record(artifacts, 'references', { live, stock });
  await press('SONG');
  await press('YES');
  await press('TRIG 9');
  await press('SRC');
  await press('TRIG 9', 'TRK');
  await inspect('src-default');
  await press('RECORD');
  await press('PLAY', 'FUNC');
  await press('TRIG 1');
  await press('TRIG 3');
  await press('RECORD');
  await press('STOP');
  await press('STOP');
  await press('PLAY');
  await wait(12);
  await voices('baseline');
  await press('STOP');
  await press('STOP');
  await press('RECORD');
  const step = session.key('TRIG 1');
  await session.client.inputButton(step, true);
  try {
    await wait(610);
    await inspect('long-hold');
    await session.client.inputTurn(encoder('ENC D'), 1);
    await inspect('opened');
    await press('DOWN');
    await inspect('choice');
    expectSampleOne(artifacts, 'choice');
    await press('YES');
    await inspect('accepted');
  } finally {
    await session.client.inputButton(step, false);
    await wait(65);
  }
  await press('RECORD');
  await inspect('closed');
  await press('STOP');
  await press('STOP');
  await press('PLAY');
  await voices('step-one');
  await wait(36);
  await voices('step-one-later');
  await wait(260);
  await voices('step-three');
  await press('STOP');
  await press('STOP');
  await press('RECORD');
  await session.client.inputButton(step, true);
  try {
    await inspect('held-again');
    await session.client.inputTurn(encoder('ENC D'), 1);
    await inspect('reopened');
    await press('NO');
  } finally {
    await session.client.inputButton(step, false);
    await wait(65);
  }
  await press('RECORD');
  await inspect('restored');
  verifyLockPlayback(artifacts);
  expect(await slots(9)).toBe(0);
  expect((await read(planSymbol(plan, 'sb_kit') + 16)) >>> 24).toBe(1);
}
