import fs from 'node:fs';
import path from 'node:path';
import { expect } from 'vitest';
import { encoder, MS, stepWithProgress, word } from '@digi/test-support';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { dspBytes, dspWords } from '@digi/regression/runtime/dsp-state.ts';
import { shot } from '@digi/regression/runtime/fx-shot.ts';
import { planSymbol } from '@digi/regression/runtime/runtime-plan.ts';
import { savePanelProject } from '@digi/regression/runtime/project-menus.ts';
import type { Rt } from '@digi/regression/runtime/panel-waits.ts';
import { allFinite, peak, readCapture } from '../../../../modules/machine/digikit/shot/tests/shot-support.ts';
import { captureCard, checkCompositionCard } from './composition-card.ts';
import { waitForBank } from './resident-recording.ts';
import { verifyMachineTile } from './source-display.ts';
import type { restoreTrial } from './restore-reboot.ts';

type Trial = Parameters<typeof restoreTrial>[0];

// Each guest uses only panel actions and its own card. On the second boot
// the captured samples are expectations on the host, never playback input.
function controls({ session, plan, artifacts, press, until, listen }: Trial) {
  const read = (p: number) => word(session, p);
  const sym = (name: string) => planSymbol(plan, name);
  const advance = (ms: number) => stepWithProgress(session.client, ms * MS);
  const binding = async (t: number) => (await read(sym('sb_kit') + 7 + t)) >>> 24;
  const mode = () => read(sym('sb_persist'));
  const active = () => read(sym('sb_route_probe'));
  const machine = async (track: number) => (await read((await read(0x43165028)) + (track - 1) * 0x450 + 0xd6)) >>> 24;
  const snapshot = async (tag: string) => {
    const state = {
      active: await active(),
      kit: await read(0x43165028),
      pattern: await read(0x4316501c),
      status: await Promise.all(Array.from({ length: 8 }, (_, i) => read(sym('sb_persist') + i * 4))),
      clipboard: await Promise.all(Array.from({ length: 8 }, (_, i) => read(sym('sb_pattern_probe') + i * 4))),
      links: await Promise.all([2, 9, 16].map(binding)),
      machines: await Promise.all([2, 9, 16].map(machine)),
    };
    record(artifacts, tag, state);
    await shot(session, artifacts, tag);
    return state;
  };
  const select = async (pattern: 1 | 2, tag: string) => {
    await press('TRIG ' + pattern, 'PTN');
    const project = await read(0x44f370a0);
    await until(async () => (await read(project + 0x138)) === pattern - 1 && (await active()) === pattern, 20, tag);
    await snapshot(tag);
  };
  // When D opens on A, LEFT enters BUF. A linked track reopens at its
  // starred row. Move to the top in either case to use the same file order.
  const choose = async (index: 0 | 1, tag: string) => {
    await session.client.inputTurn(encoder('ENC D'), 1);
    await advance(70);
    await press('LEFT');
    for (let i = 0; i < 5; ++i) await press('UP');
    for (let i = 0; i < 4 + index; ++i) await press('DOWN');
    await advance(60);
    await shot(session, artifacts, tag + '-picker');
    await press('YES');
    await advance(65);
    await snapshot(tag + '-confirmed');
    await until(async () => (await mode()) === 4 || (await mode()) === 6, 20, tag + ' link');
    expect(await mode()).toBe(4);
  };
  const play = async (t: number, take: 0 | 1, tag: string, first: string) => {
    const source = await binding(t);
    expect(source).toBe(21 + take);
    const row = await dspWords(session, sym('_sb_pins') + (source - 5) * 32, 8);
    for (const ch of [0, 1]) {
      const original = fs.readFileSync(path.join(first, take ? 'quick' : '', 'recorded' + ch + '.s16le'));
      expect(row[2]! * 2).toBe(original.length);
      const actual = await dspBytes(session, row[ch]!, original.length);
      expect(actual.equals(original), tag + ' original PCM channel ' + ch).toBe(true);
    }
    const voices = await listen(t, tag);
    const { l, r } = readCapture(path.join(artifacts, tag + '.wav'));
    const peaks = [l, r].map((ch) => peak(ch, 0, ch.length));
    record(artifacts, tag + '-audio', { row, voices, peaks });
    expect(voices.map((v) => v.ptr)).toEqual(row.slice(0, 2));
    expect(allFinite(l) && allFinite(r)).toBe(true);
    expect(Math.min(...peaks)).toBeGreaterThan(0.0001);
  };
  return { read, sym, advance, binding, mode, machine, snapshot, select, choose, play };
}

export async function finishComposition(options: Trial, rt: Rt) {
  const { press, until, artifacts } = options;
  const { advance, binding, mode, machine, select, snapshot, choose, play } = controls(options);
  // The rolling run left T16 on the first saved take. The machine chooser
  // must keep it without a second visit to the source picker.
  await press('TRIG 16', 'TRK');
  await press('SRC', 'FUNC');
  await advance(70);
  for (let i = 0; i < 3; i++) await press('DOWN');
  await press('YES');
  await press('YES');
  await advance(80);
  await snapshot('repitch');
  expect(await machine(16)).toBe(3);
  verifyMachineTile(artifacts, 'repitch', 21);
  await play(16, 0, 'repitch-original', artifacts);

  await press('RECORD', 'FUNC');
  const copy = await snapshot('pattern-copied');
  expect(copy.clipboard[2], 'native whole-kit copy accepted').toBe(1);
  await select(2, 'paste-destination');
  await press('STOP', 'FUNC');
  try {
    await until(
      async () =>
        (await mode()) === 6 ||
        ((await binding(2)) === 21 &&
          (await binding(9)) === 22 &&
          (await binding(16)) === 21 &&
          [4, 5].includes(await mode())),
      20,
      'persist the pasted kit',
    );
  } finally {
    const paste = await snapshot('pattern-pasted');
    expect(paste.clipboard.slice(2, 6)).toEqual([1, 1, 1, 0]);
  }
  expect(await machine(16)).toBe(3);
  const before = await checkCompositionCard(options, await captureCard(options, 'pasted'), artifacts, 'pasted');
  await play(2, 0, 'shared-a02', artifacts);

  await press('TRIG 2', 'TRK');
  await press('AMP');
  await press('SRC');
  await choose(1, 'copy-second');
  await play(2, 1, 'edited-a02', artifacts);
  await select(1, 'original-after-edit');
  await play(2, 0, 'original-a01', artifacts);
  await savePanelProject(rt);
  await snapshot('saved-project');
  const card = await captureCard(options, 'composition');
  const after = await checkCompositionCard(options, card, artifacts, 'composition');
  expect(after.equals(before), 'editing A02 left the complete A01 map intact').toBe(true);
}

// Cold boot immediately after two freezes, before a native Save Project.
// Only the missing-file copy has T2's file renamed. Never supply guest PCM.
export async function reopenFreezePair(options: Trial, savedCard: string, missing: boolean) {
  const { artifacts, panel, live, press, session } = options;
  const { read, play, snapshot, advance, sym } = controls(options);
  const first = path.dirname(path.dirname(path.resolve(savedCard)));
  await waitForBank(options, 'auto', 2);
  expect(await read(panel + 72)).toBe(0);
  for (let i = 0; i < 4; i++) expect(await read(live + 20 + 4 * i)).toBe(0);
  const loaded = await snapshot('auto-loaded');
  expect(loaded).toMatchObject({ active: 1, links: [missing ? 0 : 21, 22, 0] });
  expect(await read(sym('sb_project_probe') + 12)).toBe(missing ? 1 : 2);
  for (const [track, take] of [[2, 0], [9, 1]] as const) {
    if (missing && track === 2) continue;
    await press('TRIG ' + track, 'TRK');
    await press('AMP');
    await press('SRC');
    await advance(70);
    await snapshot('auto-src-t' + track);
    await play(track, take, 'auto-t' + track, first);
  }
  expect(await read(panel + 72)).toBe(0);
  if (missing) {
    await press('SONG');
    await advance(100);
    await shot(session, artifacts, 'missing-warning');
  }
  record(artifacts, 'auto-complete', { saved: 2, restored: missing ? 1 : 2, links: loaded.links });
}

export async function reopenComposition(options: Trial, savedCard: string, resave?: Rt) {
  const { artifacts, panel, live, press } = options;
  const { read, play, select, snapshot, advance } = controls(options);
  const first = path.dirname(path.dirname(path.resolve(savedCard)));
  await waitForBank(options, 'composition', 2);
  expect(await read(panel + 72), 'Sketchbook stays closed').toBe(0);
  for (let b = 0; b < 4; b++) expect(await read(live + 20 + b * 4)).toBe(0);
  await checkCompositionCard(options, savedCard, first, 'cold');
  if (process.env.SKETCHBOOK_SWITCH === '1') {
    const { sym } = controls(options);
    await press('TRIG 2', 'TRK');
    await press('AMP');
    await press('SRC');
    await advance(70);
    const start = await snapshot('switch-before');
    expect(start).toMatchObject({ active: 1, links: [21, 22, 21], machines: [0, 0, 3] });
    await press('SRC', 'FUNC');
    await advance(70);
    for (let i = 0; i < 3; ++i) await press('DOWN');
    await press('YES');
    await press('YES');
    await advance(80);
    const changed = await snapshot('switch-repitch');
    expect(changed).toMatchObject({ active: 1, links: [21, 22, 21], machines: [3, 0, 3] });
    verifyMachineTile(artifacts, 'switch-before', 21);
    verifyMachineTile(artifacts, 'switch-repitch', 21);
    // sb_binding holds 16 one-byte source IDs on the 128-take profile.
    const renderer = (await read(sym('sb_kit') + 24 + 1)) >>> 24;
    const route = { renderer, slot: await options.slots(2) };
    record(artifacts, 'switch-route', route);
    expect(route).toEqual({ renderer: 3, slot: 0 });
    await play(2, 0, 'switch-direct', first);
    await select(2, 'switch-other');
    await play(2, 1, 'switch-other-t2', first);
    await select(1, 'switch-return');
    await play(2, 0, 'switch-return-t2', first);
    const image = await captureCard(options, 'switched');
    await checkCompositionCard(options, image, first, 'switched');
    expect(await read(panel + 72)).toBe(0);
    return;
  }
  if (resave) {
    // The OS rewrites the stamp on the first ordinary SAVE after LOAD.
    // Use the guest's own listing and card, then make another real edit.
    const { mode } = controls(options);
    await press('TRIG 2', 'TRK');
    await press('SRC');
    await advance(70);
    await snapshot('before-resave');
    await savePanelProject(resave);
    const trace = async (tag: string) => {
      const base = planSymbol(options.plan, 'sb_slot_save_probe');
      const values = await Promise.all(Array.from({ length: 8 }, (_, i) => read(base + 4 * i)));
      record(artifacts, tag, { values, mode: await mode() });
    };
    const hasTrace = Object.keys(options.plan.symbols).some((k) => k.endsWith('sb_slot_save_probe'));
    if (hasTrace) await trace('resave-start');
    try {
      await options.until(async () => (await mode()) !== 3, 20, 'finish updating pattern links after SAVE');
    } finally {
      if (hasTrace) await trace('resave-finish');
      await snapshot('after-resave');
    }
    const saved = await captureCard(options, 'resaved');
    const original = await checkCompositionCard(options, saved, first, 'resaved', savedCard);
    await press('RECORD', 'FUNC');
    expect((await snapshot('recopied')).clipboard[2]).toBe(1);
    await select(2, 'repaste-destination');
    await press('STOP', 'FUNC');
    await options.until(async () => [4, 6].includes(await mode()), 20, 'save pasted references after LOAD and SAVE');
    const placed = await snapshot('repasted');
    expect(placed.clipboard.slice(2, 6)).toEqual([1, 1, 1, 0]);
    expect(placed.links).toEqual([21, 22, 21]);
    const pasted = await captureCard(options, 'repasted');
    const after = await checkCompositionCard(options, pasted, first, 'repasted', savedCard);
    expect(after.equals(original), 'repaste changed the source map').toBe(true);
    await play(2, 0, 'repasted-t2', first);
    expect(await read(panel + 72)).toBe(0);
    return;
  }
  for (const p of [1, 2] as const) {
    if (p === 2) await select(2, 'cold-switch');
    await press('TRIG 2', 'TRK');
    await press('AMP');
    await press('SRC');
    await advance(70);
    const label = 'cold-a0' + p;
    expect(await snapshot(label)).toMatchObject({ active: p, links: [p === 1 ? 21 : 22, 22, 21], machines: [0, 0, 3] });
    await play(2, p === 1 ? 0 : 1, label + '-t2', first);
    await play(9, 1, label + '-t9', first);
    await play(16, 0, label + '-t16', first);
  }
  await select(1, 'cold-return');
  await play(2, 0, 'cold-return-t2', first);
  expect(await read(panel + 72)).toBe(0);
  record(artifacts, 'composition-complete', { patterns: 2, savedTakes: 2, checks: 7 });
}
