import { expect } from 'vitest';
import { encoder, MS, stepWithProgress, word, type Session } from '@digi/test-support';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { shot } from '@digi/regression/runtime/fx-shot.ts';
import { planSymbol, type RuntimePlan } from '@digi/regression/runtime/runtime-plan.ts';
import { verifySourceDisplay } from './source-display.ts';

export interface SelectorTrial {
  session: Session;
  artifacts: string;
  plan: RuntimePlan;
  slots(track: number): Promise<number>;
  press(key: string, held?: string): Promise<void>;
  phase(): Promise<number>;
  until(check: () => Promise<boolean>, ms: number, label: string): Promise<void>;
}

// Use a disposable ONESHOT track with an existing link, on the SRC page.
// This runs after the audio and map checks because it deliberately clears
// this track's assignment. Here we check that a held step stays in the
// native picker and leaves the default intact. Lock playback needs a trig.
export async function verifyNativeSourceEdits(
  {session, artifacts, plan, slots, press}: Omit<SelectorTrial, 'phase' | 'until'>,
  track: number, binding: number,
) {
  const advance = (ms: number) => stepWithProgress(session.client, ms * MS);
  const inspect = async (name: string) => {
    await advance(55);
    const state = {
      slot: await slots(track),
      bind: (await word(session, planSymbol(plan, 'sb_kit') + 7 + track)) >>> 24,
    };
    await shot(session, artifacts, name);
    record(artifacts, name + '-track', state);
    return state;
  };
  const open = async () => {
    await session.client.inputTurn(encoder('ENC D'), 1);
    await advance(65);
  };
  const linked = {slot: 0, bind: binding};
  expect(await inspect('src-default')).toEqual(linked);
  await open();
  for (let n = 0; n < 7; ++n) await press('RIGHT');
  const last = await inspect('src-bank-h');
  expect(last.slot >>> 7).toBe(7);
  await press('NO');
  expect(await inspect('src-return')).toEqual(linked);

  await press('RECORD');
  const step = session.key('TRIG 1');
  await session.client.inputButton(step, true);
  try {
    await advance(70);
    await open();
    await press('LEFT');
    await inspect('src-step-picker');
    await press('DOWN');
    await inspect('src-step-choice');
    await press('YES');
    await inspect('src-step-lock');
  } finally {
    await session.client.inputButton(step, false);
    await advance(65);
  }
  await session.client.inputButton(step, true);
  try {
    await advance(70);
    await open();
    await inspect('src-step-reopened');
    await press('NO');
  } finally {
    await session.client.inputButton(step, false);
    await advance(65);
  }
  await press('RECORD');
  expect(await inspect('src-after-step')).toEqual(linked);
  await open();
  await inspect('src-off-row');
  await press('YES');
  expect(await inspect('src-off')).toEqual({slot: 0, bind: 0});
  verifySourceDisplay(artifacts, binding > 20);
}

export async function verifySourcePicker({session, artifacts, plan, slots, press, phase, until}: SelectorTrial) {
  const read = (address: number) => word(session, address);
  const advance = (ms: number) => stepWithProgress(session.client, ms * MS);
  let track = 9;
  const selector = planSymbol(plan, 'live_selector');
  const inspect = async (name: string) => {
    await advance(48);
    const state = {
      slot: await slots(track),
      bind: (await read(planSymbol(plan, 'sb_kit') + 7 + track)) >>> 24,
      selectorError: (await read(selector + 20)) | 0,
    };
    await shot(session, artifacts, name);
    record(artifacts, name + '-track', state);
    return state;
  };
  const browse = async (tag: string) => {
    await session.client.inputTurn(encoder('ENC D'), 1);
    await advance(65);
    await inspect(tag + '-a');
    await press('LEFT');
    await inspect(tag + '-buf');
  };
  await press('SONG');
  await press('YES');
  await press('TRIG 9');
  await press('YES', 'FUNC');
  await until(async () => (await phase()) === 0, 10, 'pin committed');
  await press('TRIG 2');
  await press('SRC');
  await press('TRIG 9', 'TRK');
  expect(await inspect('before')).toMatchObject({slot: 0, bind: 1});
  await browse('cancel');
  await press('DOWN');
  await inspect('cancel-row');
  await press('NO');
  expect(await inspect('cancelled')).toMatchObject({slot: 0, bind: 1});
  await browse('assign');
  await press('DOWN');
  await inspect('assign-row');
  await press('YES');
  expect(await inspect('linked')).toMatchObject({slot: 0, bind: 2, selectorError: 0});
  await browse('frozen');
  for (let i = 0; i < 3; ++i) await press('DOWN');
  await inspect('frozen-row');
  await press('YES');
  expect(await inspect('kept')).toMatchObject({slot: 0, bind: 5, selectorError: 0});
  // Reopen on the frozen source. The active marker should stay on F1
  // while the highlight moves. Returning to A and NO must retain F1.
  await browse('kept');
  await press('UP');
  expect(await inspect('kept-moved')).toMatchObject({slot: 0, bind: 5});
  await press('RIGHT');
  await press('NO');
  expect(await inspect('kept-return')).toMatchObject({slot: 0, bind: 5, selectorError: 0});
  await verifyNativeSourceEdits({session, artifacts, plan, slots, press}, track, 5);

  // Start from a regular sample, move the provisional A cursor and cancel.
  // Crossing into BUF and back should leave native rollback intact.
  track = 1;
  await press('TRIG 1', 'TRK');
  const original = await slots(track);
  expect(original).toBeGreaterThan(0);
  expect(original).toBeLessThan(127);
  await session.client.inputTurn(encoder('ENC D'), 1);
  await advance(65);
  await press('DOWN');
  const moved = await inspect('ordinary-moved');
  expect(moved.slot).not.toBe(original);
  await press('LEFT');
  expect(await inspect('ordinary-buf')).toMatchObject({slot: moved.slot, bind: 0});
  await press('RIGHT');
  expect(await inspect('ordinary-return')).toMatchObject({slot: moved.slot, bind: 0});
  await press('NO');
  expect(await inspect('ordinary-cancelled')).toMatchObject({slot: original, bind: 0});

  await browse('from-stock');
  await press('YES');
  expect(await inspect('ordinary-linked')).toMatchObject({slot: 0, bind: 1, selectorError: 0});
  await session.client.inputTurn(encoder('ENC D'), 1);
  await advance(65);
  await press('DOWN');
  const selected = await slots(track);
  expect(selected).toBeGreaterThan(0);
  await press('YES');
  expect(await inspect('ordinary-restored')).toMatchObject({slot: selected, bind: 0});
}
