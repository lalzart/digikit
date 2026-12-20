import { arenaReport } from './arena-report.ts';
import { execFileSync } from 'node:child_process';
import path from 'node:path';
import { expect } from 'vitest';
import { bootWindowFacts, emulatorRead, readViewStack, word } from '@digi/test-support';
import { fileHashHex } from '@digi/dk-session';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { overlayArgs, plusdriveBinary, storeList } from '@digi/regression/runtime/card-store.ts';
import { dspWords } from '@digi/regression/runtime/dsp-state.ts';
import { planSymbol } from '@digi/regression/runtime/runtime-plan.ts';
import { cardAfter } from '@digi/regression/runtime/write-safety.ts';
import { shot } from '@digi/regression/runtime/fx-shot.ts';
import { REDRAW, viewChange, type Rt } from '@digi/regression/runtime/panel-waits.ts';
import { stackKey } from '@digi/regression/runtime/ui.ts';
import { pokeKnob } from '@digi/regression/runtime/guest-mailbox.ts';
import { verifyFrozenFile } from './frozen-file.ts';
import { waitForBank, type residentRecording } from './resident-recording.ts';
import { fullMapCount } from './resident-card.ts';
import { liveProbe, residentLimit } from './sketchbook-layout.ts';

type Recording = Parameters<typeof residentRecording>[0];

async function placeLongTake({ session, plan, panel, press, until, move, phase }: Recording, expectedFrames = 48000) {
  const sym = (name: string) => planSymbol(plan, name);
  await press('SONG');
  await move('ENC C', panel + 84, 0); // preserve the stereo write window during LOAD
  await move('ENC D', panel + 88, 3);
  await move('ENC F', panel + 96, 1); // NOW
  await press('SRC');
  await press('PLAY');
  await press('SONG', 'FUNC');
  expect(await phase()).toBe(2);
  await until(async () => (await phase()) === 0, 10, 'recording committed');
  await press('STOP');
  await press('STOP');
  const take = await dspWords(session, sym('_ex_live'), 8);
  expect(take.slice(2, 5)).toEqual([expectedFrames, 48000, 1]);
  await press('SONG');
  await press('YES', 'FUNC');
  await until(async () => (await phase()) === 0, 10, 'freeze acknowledged');
  expect(await dspWords(session, sym('_sb_pins'), 8)).toEqual(take);
  await press('TRIG 2');
  return take;
}

// A01 T2 already has a verified 24,000-frame file. Place a longer take
// and confirm the native LOAD dialog while its PCM is still transferring.
export async function interruptSave(options: Recording, load: (before: () => Promise<void>) => Promise<void>) {
  const { session, plan, artifacts, live, panel, press, until } = options;
  const sym = (name: string) => planSymbol(plan, name);
  const read = (address: number) => word(session, address);
  const words = (address: number, n: number) => Promise.all(Array.from({ length: n }, (_, i) => read(address + 4 * i)));
  const writer = sym('live_export');
  const snapshot = async (tag: string) => {
    const [stage, cancel, running, quiet, result, token, owner, generation, , job, bytes] = await words(writer, 11);
    const state = {
      epoch: await read(live),
      draws: await read(panel + 72),
      save: await words(sym('sb_persist'), 8),
      writer: { stage, cancel, running, quiet, result: result! | 0, token, owner, generation, job, bytes },
      arena: await words(live + liveProbe + 48, 4),
      transition: await words(sym('sb_transition_probe'), 6),
    };
    record(artifacts, 'interrupted-' + tag, state);
    return state;
  };
  const before = await snapshot('initial');
  const take = await placeLongTake(options);
  await snapshot('placed');
  await until(async () => (await read(writer + 36)) !== 0 && (await read(writer + 40)) > 64, 10, 'export started');
  await press('SRC');
  let draws = -1;
  await load(async () => {
    const active = await snapshot('confirm');
    draws = active.draws;
    expect(active.epoch).toBe(before.epoch);
    expect(active.save[0]).toBe(3);
    expect(active.save[5]).toBe(3);
    expect(active.writer).toMatchObject({ cancel: 0, owner: before.epoch, token: take[7] });
    expect(active.writer.job).toBeGreaterThan(0);
    expect(active.writer.bytes).toBeGreaterThan(64);
    expect(active.writer.bytes).toBeLessThan(64 + 4 * take[2]!);
    expect(active.arena[0]).toBe(before.arena[0]! + 1);
  });
  const returned = await snapshot('returned');
  expect(returned.epoch).toBeGreaterThan(before.epoch);
  expect(returned.writer).toMatchObject({
    stage: 6,
    cancel: 1,
    running: 0,
    quiet: 1,
    result: -81,
    owner: before.epoch,
    token: take[7],
    job: 0,
  });
  expect(draws).toBeGreaterThan(0);
  return { draws, take };
}

// The A01 reservation is durable. A cancelled export cannot publish its
// audio or replace the old track. Every unrelated map must be identical.
export async function checkInterruptedCard(options: Recording, tag: string, full: boolean, resumedFile?: string) {
  const { session, card, artifacts } = options;
  const device = session.options.device;
  const overlay = path.join(artifacts, tag + '.overlay');
  await session.client.call('card.overlay', { path: overlay });
  const after = cardAfter(card, overlay, path.join(artifacts, tag + '-card'));
  const run = (...args: string[]) => execFileSync(plusdriveBinary(), args);
  const files = (img: string) =>
    run('fs', 'ls', img, ...overlayArgs(img))
      .toString()
      .split('\n')
      .filter((x) => x.startsWith('Sketchbook/'))
      .sort();
  const names = async (img: string) =>
    (await storeList(img, device)).entries
      .filter((e) => !e.dir && e.path.startsWith('sketchbook/links/'))
      .map((e) => e.path)
      .sort();
  const maps = await names(card);
  const saved = await names(after);
  const oldFiles = files(card),
    newFiles = files(after);
  record(artifacts, tag + '-listing', {
    maps,
    saved,
    added: newFiles.filter((x) => !oldFiles.includes(x)),
    lost: oldFiles.filter((x) => !newFiles.includes(x)),
  });
  expect(maps).toHaveLength(full ? 2 * fullMapCount : 6);
  expect(saved).toEqual(maps);
  let reservations = 0;
  for (const key of maps) {
    const page = (img: string) => run('store', 'ls', img, ...overlayArgs(img), '--device', device, '--cat', key);
    const expected = page(card),
      actual = page(after);
    if (expected.readUInt32BE(8) === 0x101) {
      reservations++;
      record(artifacts, tag + '-a01', {
        previous: [16, 20, 92].map((i) => expected.readUInt32BE(i)),
        current: [16, 20, 92].map((i) => actual.readUInt32BE(i)),
      });
      expected.writeUInt32BE((full ? residentLimit : Math.max(32, expected.readUInt32BE(16))) + 1, 16);
      expected.writeUInt32BE(expected.readUInt32BE(20) + 1, 20);
    }
    if (resumedFile && expected.readUInt32BE(8) === 0x201) {
      // After A's cancellation, B is free to reserve the same numeric ID.
      const wav = run('fs', 'cat', after, resumedFile, ...overlayArgs(after));
      const id = (full ? residentLimit : Math.max(32, expected.readUInt32BE(16))) + 1;
      expected.writeUInt32BE(id, 16);
      expected.writeUInt32BE(expected.readUInt32BE(20) + 2, 20);
      expected.writeUInt32BE(id, 92);
      expected.writeUInt32BE(48000, 96);
      expected.writeUInt32BE(parseInt(fileHashHex(wav).slice(0, 8), 16), 100);
    }
    expect(actual.equals(expected), key).toBe(true);
  }
  expect(reservations).toBe(1);
  if (resumedFile) {
    expect(newFiles.filter((x) => !oldFiles.includes(x))).toHaveLength(1);
    expect(newFiles.filter((x) => !x.startsWith(resumedFile + '\t'))).toEqual(oldFiles);
  } else expect(newFiles).toEqual(oldFiles);
}

// The same recorder and worker must be immediately usable in the new project.
export async function saveAfterInterrupt(options: Recording, cancelled: number[], full: boolean) {
  const { session, plan, live, artifacts, card, until, save, press } = options;
  const state = planSymbol(plan, 'sb_persist');
  const read = (addr: number) => word(session, addr);
  const take = await placeLongTake(options);
  record(artifacts, 'next-take', { cancelled, take });
  expect(take.slice(0, 5)).toEqual(cancelled.slice(0, 5));
  expect(take[7]).toBeGreaterThan(cancelled[7]!);
  for (const ch of [0, 1]) await save('recorded' + ch, take[ch]!, take[2]!);
  await until(async () => (await read(state)) === 4 || (await read(state)) >= 6, 20, 'B replacement saved');
  const id = await read(state + 8);
  const file = 'Sketchbook/SILVERREED-A01-BUF1-' + id.toString(16).toUpperCase().padStart(8, '0');
  expect(await read(state)).toBe(4);
  expect(full ? [residentLimit + 1] : [33, 34]).toContain(id);
  expect(await read(state + 24)).toBe(take[7]);
  await verifyFrozenFile(session, card, artifacts, take[7]!, take[2]!, file, 'resumed-card');
  await press('SRC');
  await until(async () => (await read(live + liveProbe + 48)) === (full ? residentLimit : 33), 10, 'B old T2 retired');
  await checkInterruptedCard(options, 'resumed', full, file);
}

// The two-take fixture has one saved project. Both the named slot and
// CREATE NEW must stay on the list until the replacement link is durable.
export async function guardSave(options: Recording, { ui }: Rt, retry: boolean) {
  const { session, live, artifacts, plan, card, press, until, save } = options;
  const read = (p: number) => word(session, p);
  const state = planSymbol(plan, 'sb_persist');
  const writer = planSymbol(plan, 'live_export');
  const memory = emulatorRead(session);
  const facts = bootWindowFacts(session.options.device);
  if (!facts) throw new Error('Project list check requires native view stack facts');
  const views = () => readViewStack(memory, facts);
  const checkpoint = async (stage: string, exports: number) => {
    const usage = await arenaReport(live, read);
    record(artifacts, 'guard-memory-' + stage, usage);
    expect(usage.allocations).toHaveLength(usage.blocks);
    expect(usage.allocations.reduce((sum, a) => sum + a.extent, 0)).toBe(usage.heldBytes);
    expect(usage.highWaterBytes).toBeGreaterThanOrEqual(usage.heldBytes);
    expect(usage).toMatchObject({ exportLeases: exports, previewLeases: 0, quarantinedBytes: 0, olderEpochBytes: 0 });
    return usage;
  };
  await waitForBank(options, 'guard', 2);
  const initial = await checkpoint('restored', 0);
  const pin = async (track: number) => {
    const source = (await read(planSymbol(plan, 'sb_kit') + 7 + track)) >>> 24;
    expect(source).toBeGreaterThanOrEqual(5);
    return dspWords(session, planSymbol(plan, '_sb_pins') + (source - 5) * 32, 8);
  };
  const old = await pin(2);
  const other = await pin(9);
  const epoch = await read(live);
  const take = await placeLongTake(options, Math.ceil((48000 * 60 * 2) / 102)); // 8 steps at 102 BPM
  for (const ch of [0, 1]) await save('recorded' + ch, take[ch]!, take[2]!);
  await until(async () => (await read(writer + 40)) > 64, 10, 'first PCM page');
  const exporting = await checkpoint('exporting', 1);
  expect(exporting.allocations.find(a => a.exportLeases)?.token).toBe(take[7]);
  await press('SRC');
  await ui.tap('SETTINGS', { until: viewChange('SETTINGS') });
  await ui.tap('YES', { until: viewChange('PROJECT') });
  await ui.tap('YES', { until: viewChange('LOAD PROJECT') });
  const list = stackKey(await views());
  const tap = async (key: string) => ui.tap(key, { until: { drained: true } });
  const notice = async (tag: string, expected: string) => {
    await ui.tap('YES', { until: viewChange('Sketchbook saving notice') });
    const top = (await views())[0]!;
    expect(top.vptr).toBe(facts.confirmVptr);
    const title = await read(top.view + facts.confirmTitleOff);
    expect(Buffer.from(await memory(title, expected.length + 1)).toString('ascii')).toBe(expected + '\0');
    await ui.wait({ ms: 80, why: REDRAW });
    await shot(session, artifacts, 'guard-' + tag);
    await ui.tap(tag === 'load' ? 'NO' : 'YES', { until: viewChange('close notice') });
    expect(stackKey(await views())).toBe(list);
    expect(await read(live)).toBe(epoch);
    expect(await read(writer + 4)).toBe(0);
  };
  for (const tag of ['load', 'create']) {
    if (tag === 'create') await tap('DOWN');
    const bytes = await read(writer + 40);
    record(artifacts, 'guard-' + tag, { bytes, epoch, list, stage: await read(state + 20) });
    expect(await read(state + 20)).toBe(3);
    expect(bytes).toBeGreaterThan(64);
    expect(bytes).toBeLessThan(64 + take[2]! * 4);
    await notice(tag, 'SAVING TAKE');
  }
  if (retry) {
    // Use the emulator's store fault switch only after the ID reservation.
    const writes = await read(planSymbol(plan, 'DKRT_UPLOAD_WRITES'));
    expect(writes).toBeGreaterThan(0);
    await pokeKnob(session, plan, 'DKRT_UPLOAD_CUT', writes);
    try {
      await until(async () => (await read(state)) >= 4, 25, 'link failure in the project list');
      expect(await read(state)).toBe(7);
      expect((await read(state + 4)) | 0).toBe(-57);
      await tap('UP');
      const failed = await checkpoint('failed-link', 0);
      expect(failed.retirements).toBe(initial.retirements);
      expect(failed.heldBytes).toBe(exporting.heldBytes);
      await notice('failed', 'TAKE NOT SAVED');
    } finally {
      await pokeKnob(session, plan, 'DKRT_UPLOAD_CUT', 0);
    }
    for (let i = 0; i < 4; ++i) await tap('NO');
    await press('SONG');
    await until(async () => (await read(options.panel + 72)) > 0, 10, 'Sketchbook reopened');
    await press('RIGHT', 'FUNC');
  }
  await until(async () => (await read(state)) >= 4 && (await read(state)) !== 7, 25, 'link receipt');
  expect(await read(state)).toBe(4);
  expect(await read(state + 24)).toBe(take[7]);
  await checkpoint('saved', 0);
  const file = Buffer.from(await memory(state + 32, 64)).toString('ascii').split('\0')[0]!;
  const image = await verifyFrozenFile(session, card, artifacts, take[7]!, take[2]!, file);
  const device = session.options.device;
  const maps = (await storeList(image, device)).entries.filter((e) => !e.dir && e.path.startsWith('sketchbook/links/'));
  expect(maps).toHaveLength(1);
  const map = (img: string) => execFileSync(plusdriveBinary(), [
    'store', 'ls', img, ...overlayArgs(img), '--device', device, '--cat', maps[0]!.path,
  ]);
  const original = map(card), final = map(image);
  const id = await read(state + 8);
  expect(final.readUInt32BE(92)).toBe(id);
  expect(final.readUInt32BE(96)).toBe(take[2]);
  expect(final.readUInt32BE(92)).not.toBe(original.readUInt32BE(92));
  // SBL2 stores 16 rows of 28 bytes after the 64-byte header.
  expect(final.subarray(64, 92)).toEqual(original.subarray(64, 92));
  expect(final.subarray(120)).toEqual(original.subarray(120));
  if (!retry) {
    await tap('UP');
    await ui.tap('YES', { until: viewChange('fresh LOAD after the save') });
  }
  record(artifacts, 'guard-saved', { file, id, epoch, frames: take[2], views: await views() });
  if (!retry) return;

  // A durable link and DSP permission to recycle its predecessor arrive
  // independently. The latter may already be visible at the saved checkpoint.
  const probe = (index: number) => read(live + liveProbe + index * 4);
  const victim = initial.allocations.find(a => a.token === old[7])!;
  expect(victim).toBeDefined();
  await until(async () => (await probe(10)) > initial.retirements && !(await probe(40)), 5,
    'old T2 release acknowledged');
  const retired = await checkpoint('retired', 0);
  expect(retired).toMatchObject({
    epoch, retirements: initial.retirements + 1, retirementSerial: 0,
    lastRetiredToken: victim.token, lastRetiredBytes: victim.extent,
    heldBytes: exporting.heldBytes - victim.extent, sendFailures: initial.sendFailures,
  });
  const survivors = exporting.allocations.filter(a => a.token !== victim.token)
    .map(a => ({ ...a, exportLeases: 0 }));
  expect(retired.allocations).toEqual(survivors);
  expect(await pin(9)).toEqual(other);
  const replacement = await pin(2);
  expect(replacement.slice(0, 3)).toEqual(take.slice(0, 3));

  // Use a separate live row for an exact fit in the just-freed extent.
  // One stereo step at 102 BPM uses the same 32 KiB as the old mono take.
  const { panel, move, phase } = options;
  await move('ENC A', panel + 4, 1);
  await move('ENC C', panel + 104, 0);
  await move('ENC D', panel + 108, 0);
  await move('ENC F', panel + 116, 1);
  await press('SRC');
  await press('SONG', 'FUNC');
  expect(await phase()).toBe(2);
  await press('TRIG 1');
  await until(async () => (await phase()) === 0, 10, 'exact-fit capture');
  const reused = await checkpoint('reused', 0);
  const fresh = await dspWords(session, planSymbol(plan, '_ex_live') + 32, 8);
  record(artifacts, 'guard-reuse', { old, fresh, replacement, other });
  expect(fresh[0]).toBe(old[0]);
  expect(fresh[7]).toBeGreaterThan(take[7]!);
  expect(reused.allocations.find(a => a.token === fresh[7])).toMatchObject({
    epoch, block: victim.block, extent: victim.extent, state: 2,
  });
  expect(reused.allocations.filter(a => a.token !== fresh[7])).toEqual(survivors);
  expect(reused.heldBytes).toBe(exporting.heldBytes);
  expect(reused.lastScan?.requestedBytes).toBe(victim.extent);
  expect(await pin(2)).toEqual(replacement);
  expect(await pin(9)).toEqual(other);
}
