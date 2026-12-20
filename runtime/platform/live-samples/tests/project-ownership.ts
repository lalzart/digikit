import { execFileSync } from 'node:child_process';
import path from 'node:path';
import { expect } from 'vitest';
import { fileHashHex } from '@digi/dk-session';
import { word } from '@digi/test-support';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { readSectors } from '@digi/regression/runtime/card-record.ts';
import { overlayArgs, plusdriveBinary, storeList } from '@digi/regression/runtime/card-store.ts';
import { shot } from '@digi/regression/runtime/fx-shot.ts';
import type { Rt } from '@digi/regression/runtime/panel-waits.ts';
import { clearProject, renameProject, saveProjectAs } from '@digi/regression/runtime/project-menus.ts';
import { SLOT0 } from '@digi/regression/runtime/project-slot.ts';
import { planSymbol } from '@digi/regression/runtime/runtime-plan.ts';
import { allFinite, peak, readCapture } from '../../../../modules/machine/digikit/shot/tests/shot-support.ts';
import { captureCard } from './composition-card.ts';
import { waitForBank } from './resident-recording.ts';
import type { restoreTrial } from './restore-reboot.ts';

type Trial = Parameters<typeof restoreTrial>[0];

// Run only on the disposable two-pattern composition card. Inspect both
// slots and SBL2 sectors independently of the active runtime's own probes.
export async function projectOwnership(options: Trial, runtime: Rt, savedCard: string) {
  const { session, artifacts, plan, press, until, listen } = options;
  const device = session.options.device;
  const read = (p: number) => word(session, p);
  const sym = (key: string) => planSymbol(plan, key);
  const block = (p: number, n: number) => Promise.all(Array.from({ length: n }, (_, i) => read(p + 4 * i)));
  const mode = () => read(sym('sb_persist'));
  const links = () => Promise.all([2, 9, 16].map(async (t) => (await read(sym('sb_kit') + 7 + t)) >>> 24));
  const snapshot = async (tag: string) => {
    const project = await read(0x44f370a0);
    const data = await read(project + 16);
    const fs = await read(0x44f37100);
    const state = {
      project,
      data,
      slot: (await read(0x4099d5c5)) >>> 24,
      live: await block(data + 8, 5),
      listing: await block(fs + 16, 14),
      links: await links(),
      holds: await block(sym('sb_hold_probe'), 4),
      manage: await block(sym('sb_manage_probe'), 8),
      save: await block(sym('sb_slot_save_probe'), 8),
      status: await block(sym('sb_persist'), 8),
      route: await read(sym('sb_route_probe')),
      heartbeat: (await session.status()).heartbeat,
    };
    record(artifacts, tag, state);
    await shot(session, artifacts, tag);
    return state;
  };
  const inspect = async (tag: string, image: string) => {
    const command = (...args: string[]) => execFileSync(plusdriveBinary(), args);
    const args = [image, ...overlayArgs(image)];
    const names = command('fs', 'ls', ...args)
      .toString()
      .split('\n')
      .map((x) => x.split('\t')[0]!)
      .filter((name) => name.startsWith('Sketchbook/') && !name.endsWith('/'))
      .sort();
    const audio = names.map((name) => ({
      name,
      hash: fileHashHex(command('fs', 'cat', image, name, ...overlayArgs(image))),
    }));
    const slots = [0, 1].map((slot) => {
      const head = readSectors(image, SLOT0 + 0x8000 * slot, 1);
      // A shorter native rename can leave old bytes beyond the NUL.
      // SBL2 stores a canonical zero-padded name.
      const name = Buffer.from(head.subarray(8, 24));
      const end = name.indexOf(0);
      if (end >= 0) name.fill(0, end);
      return { name: name.toString('hex'), stamp: head.readUInt32BE(24) };
    });
    const { entries } = await storeList(image, device);
    const holds = entries
      .filter((e) => !e.dir && e.path.startsWith('sketchbook/cleared/'))
      .map(({ path }) => {
        const byte = command('store', 'ls', ...args, '--device', device, '--cat', path);
        expect(byte).toEqual(Buffer.from([1]));
        return path;
      });
    const maps = entries
      .filter((e) => !e.dir && e.path.startsWith('sketchbook/links/'))
      .map(({ path }) => {
        const data = command('store', 'ls', ...args, '--device', device, '--cat', path);
        expect(data.length).toBe(512);
        expect(data.toString('ascii', 0, 4)).toBe('SBL2');
        return {
          path,
          data,
          kit: data.readUInt32BE(8),
          pattern: data.readUInt32BE(12),
          stamp: data.readUInt32BE(4),
          name: data.subarray(24, 40).toString('hex'),
        };
      })
      .sort((a, b) => a.kit - b.kit);
    const active = (slot: number) =>
      maps.filter((m) => m.kit >>> 8 === slot + 1 && m.stamp === slots[slot]!.stamp && m.name === slots[slot]!.name);
    record(artifacts, tag + '-card-state', {
      audio,
      holds,
      slots,
      maps: maps.map(({ data, ...map }) => ({
        ...map,
        ids: [2, 9, 16].map((t) => data.readUInt32BE(64 + (t - 1) * 28)),
      })),
    });
    return { audio, slots, maps, holds, active };
  };
  await waitForBank(options, 'ownership', 2);
  const original = await inspect('source', savedCard);
  const before = await snapshot('owner-source');
  expect(before.slot).toBe(0);
  expect(before.listing[7]).toBe(0);
  expect(before.links).toEqual([21, 22, 21]);
  expect(original.active(0).map((m) => m.pattern)).toEqual([0, 1]);
  expect(original.audio).toHaveLength(2);
  const verify = async (tag: string) => {
    const state = await inspect(tag, await captureCard(options, tag));
    expect(state.audio).toEqual(original.audio);
    expect(state.slots[0]).toEqual(original.slots[0]);
    expect(state.active(0)).toEqual(original.active(0));
    return state;
  };
  await saveProjectAs(runtime, 1);
  const saved = await snapshot('owner-as');
  expect(saved.slot).toBe(1);
  expect(saved.manage.slice(0, 4)).toEqual([1, 1, 0, 1]);
  expect(saved.status[0]).toBe(4);
  expect(saved.links).toEqual(before.links);
  const copy = await verify('as');
  expect(copy.active(1).map((m) => m.pattern)).toEqual([0, 1]);
  for (const map of copy.active(1))
    expect(map.data.subarray(64)).toEqual(original.active(0)[map.pattern]!.data.subarray(64));

  await renameProject(runtime, 1);
  const renamed = await snapshot('owner-renamed');
  expect(renamed.slot).toBe(1);
  expect(renamed.manage.slice(0, 4)).toEqual([1, 1, 1, 2]);
  expect(renamed.status[0]).toBe(4);
  expect(renamed.links).toEqual(before.links);
  const changed = await verify('renamed');
  expect(changed.slots[1]!.name).not.toBe(copy.slots[1]!.name);
  expect(changed.active(1).map((m) => m.pattern)).toEqual([0, 1]);
  for (const map of changed.active(1))
    expect(map.data.subarray(64)).toEqual(copy.active(1)[map.pattern]!.data.subarray(64));
  await press('RECORD', 'FUNC');
  await press('TRIG 2', 'PTN');
  await until(async () => (await read(sym('sb_route_probe'))) === 2, 20, 'select the copied A02');
  await press('STOP', 'FUNC');
  await until(
    async () => (await read(sym('sb_pattern_probe') + 16)) === 1 || (await mode()) === 6,
    20,
    'save the edited copy',
  );
  const edited = await snapshot('owner-edited');
  expect(edited.status[0]).toBe(4);
  expect(edited.links).toEqual(before.links);
  const result = await verify('edited');
  expect(result.active(1)[0]!.data).toEqual(changed.active(1)[0]!.data);
  expect(result.active(1)[1]!.data.subarray(64)).toEqual(original.active(0)[0]!.data.subarray(64));
  const voices = await listen(2, 'owner-play');
  expect(voices.map((v) => v.frames)).toEqual([14118, 14118]);
  const { l, r } = readCapture(path.join(artifacts, 'owner-play.wav'));
  expect(allFinite(l) && allFinite(r)).toBe(true);
  expect(Math.min(peak(l, 0, l.length), peak(r, 0, r.length))).toBeGreaterThan(0.0001);

  await clearProject(runtime, 1);
  const cleared = await snapshot('owner-cleared');
  const after = await verify('cleared');
  expect(cleared.manage[4]).toBe(1);
  expect(cleared.route).toBe(0);
  expect(after.active(1)).toHaveLength(0);
  expect(after.maps).toEqual(result.maps);
  expect(after.slots[1]!.stamp).toBe(result.slots[1]!.stamp);
  expect(cleared.holds).toEqual([1, 1, 0, 0]);
  expect(after.holds).toContain(
    'sketchbook/cleared/' + result.slots[1]!.stamp.toString(16).padStart(8, '0').toUpperCase() + '-01.hold',
  );
}
