import fs from 'node:fs';
import path from 'node:path';
import { expect } from 'vitest';
import { bootWindowFacts, emulatorRead, encoder, MS, readViewStack, stepWithProgress, word } from '@digi/test-support';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { stackKey } from '@digi/regression/runtime/ui.ts';
import { REDRAW, viewChange, type Rt } from '@digi/regression/runtime/panel-waits.ts';
import { shot } from '@digi/regression/runtime/fx-shot.ts';

/** No project ID override or guest memory writes. Create a named slot with
 * an empty destination through the OS, and load that slot after reboot. */
export async function nativeProject(
  rt: Rt,
  artifacts: string,
  savedCard?: string,
  reload = false,
  visit?: { slot: 0 | 1; name?: string; tag: string; beforeLoad?: () => Promise<void> },
) {
  const { session, ui } = rt;
  const read = (address: number) => word(session, address);
  const inspect = async (tag: string) => {
    const project = await read(0x44f370a0);
    const data = await read(project + 0x10);
    const kit = await read(0x43165028);
    const pattern = await read(0x4316501c);
    const bytes = Buffer.alloc(16);
    for (let i = 0; i < 16; i += 4) bytes.writeUInt32BE(await read(data + 12 + i), i);
    const state = {
      project,
      data,
      kit,
      pattern,
      index: await read(project + 0x138),
      slot: (await read(0x4099d5c5)) >>> 24,
      stamp: await read(data + 8),
      name: bytes.toString('ascii').split('\0')[0],
      sample2: (await read(kit + 0x450 + 0x80)) >>> 16,
    };
    record(artifacts, tag, state);
    await shot(session, artifacts, tag);
    return state;
  };
  const prefix = visit ? 'native-' + visit.tag : reload ? 'native-reload' : 'native';
  const initial = await inspect(prefix + '-initial');
  const previous = savedCard
    ? JSON.parse(
        fs.readFileSync(path.join(path.dirname(path.dirname(path.resolve(savedCard))), 'native-active.json'), 'utf8'),
      )
    : undefined;
  // Both boots start in the same main view. Wait on the actual project
  // menus and completion dialogs, rather than sleeping through a load.
  const projectItem = async (save: boolean) => {
    let home = '',
      projectMenu = '';
    await ui.tap('SETTINGS', {
      until: {
        view: (now, before) => {
          home = stackKey(before);
          return stackKey(now) !== home;
        },
        what: 'SETTINGS',
      },
    });
    await ui.tap('YES', { until: viewChange('PROJECT') });
    if (save) await ui.tap('DOWN', { until: { ms: 100, why: REDRAW } });
    await ui.tap('YES', {
      until: {
        view: (now, before) => {
          projectMenu = stackKey(before);
          return stackKey(now) !== projectMenu;
        },
        what: save ? 'SAVE PROJECT AS' : 'LOAD PROJECT',
      },
    });
    if (save) {
      await ui.tap('YES', { until: viewChange('name editor') });
      await ui.tap('SETTINGS', { until: { ms: 120, why: REDRAW } });
      await inspect('native-editor');
    }
    if (visit) {
      // LOAD lists the two named projects in slot order, with the active
      // slot selected. Never move down from B onto CREATE NEW.
      expect(initial.slot).toBe(1 - visit.slot);
      await ui.tap(visit.slot ? 'DOWN' : 'UP', { until: { drained: true } });
      await ui.wait({ ms: 80, why: REDRAW });
      await shot(session, artifacts, prefix + '-selected');
    }
    // Reloading a named scratch project can show the save-before-load
    // and discard confirmations. Only handle known text in this isolated
    // guest. The initial LOAD and SAVE AS keep their existing behavior.
    const facts = reload ? bootWindowFacts(session.options.device) : undefined;
    const memory = emulatorRead(session);
    const dialog = async () => {
      if (!facts) return '';
      const top = (await readViewStack(memory, facts))[0];
      if (!top || top.vptr !== facts.confirmVptr) return '';
      const lines: string[] = [];
      for (const offset of [facts.confirmTitleOff, facts.confirmTitleOff + 4]) {
        const ptr = await read(top.view + offset);
        if (ptr)
          lines.push(
            Buffer.from(await memory(ptr, 96))
              .toString('latin1')
              .split('\0')[0]!,
          );
      }
      return lines.join(' ').replace(/\s+/g, ' ').trim().toUpperCase();
    };
    const complete = {
      view: (now: Parameters<typeof stackKey>[0]) => [home, projectMenu].includes(stackKey(now)),
      what: 'native project operation completed',
      withinMs: 6000,
    };
    await ui.tap('YES', {
      until: { ...complete, view: (now) => complete.view(now) || (!!facts && now[0]?.vptr === facts.confirmVptr) },
    });
    if (reload) {
      let prompt = await dialog();
      const label = visit ? visit.tag : 'reload';
      if (prompt) record(artifacts, label + '-prompt', { prompt });
      if (/^SAVE .*BEFORE LOADING/.test(prompt)) {
        await ui.tap('NO', {
          until: { state: dialog, done: (v) => v !== prompt, what: 'scratch save question closed' },
        });
        // The second dialog may use the very same view allocation.
        await ui.wait({ ...complete, view: (now) => complete.view(now) || now[0]?.vptr === facts!.confirmVptr });
        prompt = await dialog();
      }
      if (prompt) {
        record(artifacts, label + '-confirmation', { prompt });
        expect(prompt).toMatch(/^ANY CHANGES WILL BE LOST.*LOAD/);
        // The paused emulator does not advance between this sample and YES.
        await visit?.beforeLoad?.();
        await ui.tap('YES', { until: complete });
      }
    }
    for (let i = 0; i < 4; i++) await ui.tap('NO', { until: { drained: true } });
  };
  if (previous) {
    // A deliberate second LOAD exercises the stock clear hook even if the
    // project slot, name, stamp and all kit addresses are unchanged.
    if (reload || initial.name !== previous.name || initial.slot !== previous.slot || initial.sample2 !== 0)
      await projectItem(false);
  } else {
    await ui.tap('TRIG 2', { held: 'TRK', until: { ms: 100, why: REDRAW } });
    await session.client.inputTurn(encoder('ENC D'), 1);
    await stepWithProgress(session.client, 65 * MS);
    expect(initial.sample2).toBe(1);
    for (let i = 0; i < initial.sample2 + 1; i++) await ui.tap('UP', { until: { drained: true } });
    await ui.tap('YES', { until: { ms: 120, why: REDRAW } });
    expect((await inspect('native-empty')).sample2).toBe(0);
    await ui.tap('TRIG 1', { held: 'TRK', until: { ms: 100, why: REDRAW } });
    await projectItem(true);
  }
  const active = await inspect(prefix + '-active');
  expect(active.slot).toBe(visit?.slot ?? 0);
  expect(active.name).toBeTruthy();
  expect(active.name).not.toBe('NEW PROJECT');
  expect(active.sample2).toBe(0);
  if (visit) expect(active).toMatchObject({ name: visit.name ?? previous.name, index: 0 });
  else if (previous) expect(active).toMatchObject({ name: previous.name, index: previous.index, slot: previous.slot });
  else expect(active.name).not.toBe(initial.name);
}
