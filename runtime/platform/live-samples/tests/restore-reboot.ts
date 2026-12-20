import { liveProbe } from './sketchbook-layout.ts';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { expect } from 'vitest';
import { encoder, MS, stepWithProgress, word, type Session } from '@digi/test-support';
import { shot } from '@digi/regression/runtime/fx-shot.ts';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { overlayArgs, plusdriveBinary, storeList } from '@digi/regression/runtime/card-store.ts';
import { dspWords } from '@digi/regression/runtime/dsp-state.ts';
import { planSymbol, type RuntimePlan } from '@digi/regression/runtime/runtime-plan.ts';
import { allFinite, peak, readCapture } from '../../../../modules/machine/digikit/shot/tests/shot-support.ts';
import { cardAfter } from '@digi/regression/runtime/write-safety.ts';
import { verifyFrozenFile } from './frozen-file.ts';
import { verifyNativeSourceEdits } from './source-picker.ts';

interface RestoreCase {
  session: Session;
  plan: RuntimePlan;
  artifacts: string;
  card: string;
  live: number;
  panel: number;
  press(key: string, held?: string): Promise<void>;
  phase(): Promise<number>;
  slots(track: number): Promise<number>;
  until(check: () => Promise<boolean>, ms: number, label: string): Promise<void>;
  move(key: string, field: number, target: number): Promise<void>;
  save(tag: string, ptr: number, frames: number): Promise<void>;
  listen(track: number, tag: string): Promise<{ ptr: number; frames: number }[]>;
}

/** Two separate emulator processes share only the card image and guest writes.
 * First-boot recordings are comparison material, never injected as sample data. */
export function restoreTrial({
  session,
  plan,
  artifacts,
  card,
  live,
  panel,
  press,
  phase,
  slots,
  until,
  move,
  save,
  listen,
}: RestoreCase) {
  const base = planSymbol(plan, 'sb_persist');
  const kit = planSymbol(plan, 'sb_kit');
  // The CF probe follows the header and all 32 take records.
  const probe = live + liveProbe;
  const rolling = process.env.SKETCHBOOK_ROLLING === '1';
  const handoff = rolling || process.env.SKETCHBOOK_HANDOFF === '1';
  const firstSource = handoff ? 21 : 5;
  const read = (address: number) => word(session, address);
  const words = (address: number, n: number) => Promise.all(Array.from({ length: n }, (_, i) => read(address + 4 * i)));
  const link = async (t: number) => (await read(kit + 7 + t)) >>> 24;
  const slotAt = async (address: number, t: number) => (await read(address + (t - 1) * 0x450 + 0x80)) >>> 16;
  const status = async (label: string) => {
    const w = await words(base, 24);
    // Reacquire the kit after PTN. The recording fixture starts on A01.
    const activeKit = await read(0x43165028);
    const pathBytes = Buffer.alloc(64);
    for (let i = 0; i < 16; ++i) pathBytes.writeUInt32BE(w[i + 8]!, 4 * i);
    const result = {
      phase: w[0]!,
      error: w[1]! | 0,
      id: w[2]!,
      tracks: w[3]!,
      frames: w[4]!,
      stage: w[5]!,
      token: w[6]!,
      pin: w[7]!,
      file: pathBytes.toString('ascii').split('\0')[0]!,
      // DT2 1.17 cf.project.value.slot_byte, active kit and active pattern.
      projectSlot: (await read(0x4099d5c5)) >>> 24,
      activeKit,
      activePattern: await read(0x4316501c),
      panelError: (await read(panel + 76)) | 0,
      recording: await phase(),
      slot2: await slotAt(activeKit, 2),
      slot9: await slotAt(activeKit, 9),
      link2: await link(2),
      link9: await link(9),
      writer: await words(planSymbol(plan, 'live_export'), 16),
      readback: await words(planSymbol(plan, 'live_readback'), 13),
      ack: await dspWords(session, planSymbol(plan, '_sb_pinned'), 2),
      descriptor: await dspWords(session, planSymbol(plan, '_sb_pins') + (firstSource - 5) * 32, 8),
    };
    record(artifacts, label, result);
    return result;
  };
  const wait = async (target: number, label: string) => {
    try {
      await until(
        async () => {
          const state = await read(base);
          return state === target || state === 6;
        },
        20,
        label,
      );
    } catch (failure) {
      await status(label + '-timeout');
      throw failure;
    }
    const result = await status(label);
    expect(result.phase, JSON.stringify(result)).toBe(target);
    expect(result.error).toBe(0);
    return result;
  };
  const readLinks = async (image: string, label: string) => {
    const device = session.options.device;
    const { entries } = await storeList(image, device);
    const links = entries.filter((e) => !e.dir && e.path.startsWith('sketchbook/links/'));
    record(artifacts, label, links);
    expect(links).toHaveLength(1);
    const bytes = execFileSync(plusdriveBinary(), [
      'store',
      'ls',
      image,
      ...overlayArgs(image),
      '--device',
      device,
      '--cat',
      links[0]!.path,
    ]);
    expect(bytes.length).toBe(512);
    expect(bytes.toString('ascii', 0, 4)).toBe('SBL2');
    const owner =
      process.env.SKETCHBOOK_NATIVE_PROJECT === '1'
        ? JSON.parse(fs.readFileSync(path.join(artifacts, 'native-active.json'), 'utf8')).name
        : 'EMULATOR';
    const storedName = bytes.subarray(24, 40);
    expect(storedName.toString('ascii').split('\0')[0]).toBe(owner);
    expect(links[0]!.path.endsWith('-' + storedName.toString('hex').toUpperCase() + '.sbl')).toBe(true);
    const ids = Array.from({ length: 16 }, (_, i) => bytes.readUInt32BE(64 + i * 28));
    return { ids, bytes };
  };
  const patterns = async (saved: { activeKit: number; activePattern: number }, liveGeneration: number) => {
    const project = await read(0x44f370a0);
    const epoch = await read(live);
    const first = await read(live + 20);
    expect(first).toBe(liveGeneration);
    expect(await read(project + 0x138)).toBe(0);
    // Native pattern and kit tables use different strides (project-owner.c).
    // Capture A02's own samples while A01 is still active.
    const secondKit = saved.activeKit + 0x5574;
    const secondSlots = { slot2: await slotAt(secondKit, 2), slot9: await slotAt(secondKit, 9) };
    const select = async (index: number, target: number, label: string) => {
      await press('TRIG ' + (index + 1), 'PTN');
      try {
        await until(
          async () =>
            (await read(project + 0x138)) === index &&
            (await read(0x4316501c)) === saved.activePattern + index * 0x1db8c &&
            (await read(0x43165028)) === saved.activeKit + index * 0x5574,
          20,
          'native pattern and kit selection ' + label,
        );
      } catch (failure) {
        await status(label + '-selection-timeout');
        throw failure;
      }
      const current = await wait(target, label);
      expect(await read(live), 'same project epoch').toBe(epoch);
      expect(await read(live + 20), 'BUF 1 occupancy is unchanged').toBe(first);
      return current;
    };
    return { select, secondSlots };
  };
  // Compare both PCM planes before triggering the restored destination.
  // Address equality alone cannot show that the take survived a pattern change.
  const checkStereo = async (pin: number[], frames: number, sourceDir: string, tag: string) => {
    const differences = [];
    for (const ch of [0, 1]) {
      await save(tag + ch, pin[ch]!, frames);
      const source = fs.readFileSync(path.join(sourceDir, 'recorded' + ch + '.s16le'));
      const actual = fs.readFileSync(path.join(artifacts, tag + ch + '.s16le'));
      expect(actual.length).toBe(source.length);
      differences.push(actual.findIndex((byte, i) => byte !== source[i]));
    }
    record(artifacts, tag === 'restored' ? 'planes' : tag + '-planes', { frames, firstDifferentBytes: differences });
    expect(differences).toEqual([-1, -1]);
    const voices = await listen(2, tag + '-trigger');
    const { l, r } = readCapture(path.join(artifacts, tag + '-trigger.wav'));
    const peaks = [l, r].map((channel) => peak(channel, 0, channel.length));
    record(artifacts, tag + '-audio', { voices, peaks, frames: l.length });
    for (const ch of [0, 1]) expect(voices[ch]).toMatchObject({ ptr: pin[ch], frames });
    expect(allFinite(l) && allFinite(r)).toBe(true);
    expect(Math.min(...peaks)).toBeGreaterThan(0.0001);
  };
  return {
    ready: () => wait(2, 'empty'),
    async beforeSaveAs() {
      await press('SONG');
      await until(async () => [2, 6, 9].includes(await read(base)), 20, 'initial project discovery');
      const first = await status('before-save-as');
      expect([2, 9]).toContain(first.phase);
      expect(first.tracks).toBe(0);
      await press('SRC');
    },
    async freeze(hdr: number[]) {
      await press('SONG');
      await press('YES');
      await press('TRIG 9');
      const liveLink = await status('assigned');
      expect(liveLink).toMatchObject({ phase: 2, tracks: 0, link9: 1, slot9: 0 });
      await press('TRIG 2', 'SONG');
      await status('placed');
      const saved = await wait(4, 'saved');
      expect(saved).toMatchObject({ tracks: 2, link2: firstSource, slot2: 0, link9: 1, slot9: 0, pin: 0 });
      expect(saved.id).toBeGreaterThan(0);
      expect(saved.file).toMatch(/^Sketchbook\/[A-Z0-9_]+-[A-H]\d{2}-BUF1-[0-9A-F]{8}$/);
      expect(saved.descriptor).toEqual(hdr);
      const image = await verifyFrozenFile(session, card, artifacts, hdr[7]!, hdr[2]!, saved.file, 'restore-card', hdr[0] === hdr[1] ? 1 : 2);
      // This is the exact on-disk map the second guest will receive. Only
      // the frozen destination should be present in a new project.
      const { ids, bytes } = await readLinks(image, 'stored-links');
      expect(ids).toEqual(Array.from({ length: 16 }, (_, i) => (i === 1 ? saved.id : 0)));
      expect(bytes.readUInt32BE(64 + 28 + 4)).toBe(hdr[2]);
      if (process.env.SKETCHBOOK_GESTURES === '1') {
        const view = () => read(planSymbol(plan, 'tool_view_client') + 8);
        expect(await view(), 'SONG release kept Sketchbook open').not.toBe(0);
        await stepWithProgress(session.client, 65 * MS); // display refresh after the writer's receipt
        await shot(session, artifacts, 'freeze-to-track');
        await press('YES');
        await press('TRIG 16');
        expect(await link(16)).toBe(1);
        const gate9 = () => read(saved.activePattern + 8 * 0x6a5 + 0x481).then(v => v >>> 24);
        const gate = await gate9();
        // Shorten the next recording. A default-length assignment would now change T9.
        await move('ENC D', panel + 88, 0);
        if (process.env.SKETCHBOOK_STEREO_REPLACE === '1') await move('ENC C', panel + 84, 0);
        await press('SRC');
        const replace = async (key: string, previous: number) => {
          await press('SONG', 'FUNC');
          expect(await phase(), 'recording the replacement').toBe(2);
          if (!rolling) await press(key);
          await until(async () => (await phase()) === 0 && (await read(live + 20)) !== previous, 10, 'new live take');
          return dspWords(session, planSymbol(plan, '_ex_live'), 8);
        };
        const second = await replace('TRIG 1', await read(live + 20));
        expect(second[2]).toBeLessThan(hdr[2]!);
        const quickDir = path.join(artifacts, 'quick');
        fs.mkdirSync(quickDir, { recursive: true });
        for (const ch of [0, 1]) await save('quick/recorded' + ch, second[ch]!, second[2]!);
        expect(await status('rerecorded')).toMatchObject({ tracks: 2, link2: firstSource, link9: 1, descriptor: hdr });
        await press('TRIG 9', 'TRK');
        await press('SONG');
        await move('ENC A', panel + 4, 1);
        await shot(session, artifacts, 'quick-source');
        await press('SRC');
        await press('SONG', 'TRK');
        await shot(session, artifacts, 'quick-freeze');
        expect(await view(), 'Quick Freeze stayed on SRC').toBe(0);
        await status('quick-request');
        const savedTracks = (1 << 1) | (1 << 8);
        await until(async () => (await read(base + 12)) === savedTracks, 20, 'save T9 from BUF 1');
        const quick = await wait(4, 'quick-saved');
        expect(quick).toMatchObject({ link2: firstSource, link9: firstSource + 1, descriptor: hdr, panelError: 0 });
        if (handoff)
          expect(await dspWords(session, planSymbol(plan, '_sb_pins') + 17 * 32, 8)).toEqual(second);
        expect(quick.file).toContain('-BUF1-');
        expect(quick.id).toBe(saved.id + 1);
        expect(await gate9()).toBe(gate);
        expect(await link(16)).toBe(1);
        const after = await verifyFrozenFile(session, card, quickDir, second[7]!, second[2]!, quick.file, 'quick-card', second[0] === second[1] ? 1 : 2);
        const map = await readLinks(after, 'quick-links');
        expect(map.ids).toEqual(ids.map((id, i) => i === 8 ? quick.id : id));
        await press('SONG');
        await move('ENC A', panel + 4, 0);
        await press('SRC');
        const third = await replace('TRIG 1', await read(live + 20));
        if (rolling) {
          await session.client.call('pcm.tap', { action: 'capture_stop' });
          const clock = planSymbol(plan, 'live_clock');
          const trace = await words(clock, 9);
          const { l, r } = readCapture(path.join(artifacts, 'rolling.wav'));
          const steps = [];
          // LEN 2 = two sixteenths, rounded up at the native tempo.
          const period = hdr[2]! / 2;
          for (let i = 0; (i + 1) * period <= l.length; ++i) {
            const from = Math.round(i * period), to = Math.round((i + 1) * period);
            steps.push([peak(l, from, to), peak(r, from, to)]);
          }
          const quietest = [l, r].map((channel) => {
            let minimum = Infinity;
            for (let start = 0; start + 480 <= channel.length; start += 480) {
              let power = 0;
              for (let i = 0; i < 480; ++i) power += channel[start + i]! ** 2;
              minimum = Math.min(minimum, Math.sqrt(power / 480));
            }
            return minimum;
          });
          record(artifacts, 'rolling-check', { trace, period, frames: l.length, steps, quietest });
          expect(trace[1], 'single uninterrupted transport epoch').toBe(1);
          expect(trace[2], 'clock still valid').toBe(1);
          expect(trace[7], 'every sixteenth advanced the sequencer').toBe(steps.length);
          expect(Math.min(...quietest), 'quietest 10 ms on either side').toBeGreaterThan(0.0001);
          expect(allFinite(l) && allFinite(r)).toBe(true);
          expect(steps.length).toBeGreaterThanOrEqual(8);
          expect(Math.min(...steps.flat())).toBeGreaterThan(0.0001);
          await press('STOP');
          await press('STOP');
        }
        for (const [track, audio] of [[2, hdr], [9, second], [16, third]] as const) {
          const voices = await listen(track, 'after-replacement-t' + track);
          expect(voices.map(v => v.ptr)).toEqual(audio.slice(0, 2));
        }
        expect(await status('after-gestures')).toMatchObject({ tracks: savedTracks, id: quick.id, phase: 4 });
        const finalCard = await verifyFrozenFile(session, card, artifacts, hdr[7]!, hdr[2]!, saved.file, 'after-gestures-card', hdr[0] === hdr[1] ? 1 : 2);
        const files = execFileSync(plusdriveBinary(), ['fs', 'ls', finalCard, ...overlayArgs(finalCard)])
          .toString().split('\n').map(line => line.split('\t')[0]!)
          .filter(name => name.startsWith('Sketchbook/') && !name.endsWith('/'));
        record(artifacts, 'gesture-files', files);
        expect(files.sort()).toEqual([saved.file, quick.file].sort());
        expect((await readLinks(finalCard, 'final-links')).bytes.equals(map.bytes)).toBe(true);
        if (rolling) {
          // Start on T16's BUF 1, check the star, then reuse saved take
          // one from the real picker. This must add only a track link.
          await press('TRIG 16', 'TRK');
          await press('SRC');
          await stepWithProgress(session.client, 60 * MS);
          await shot(session, artifacts, 'src-live-tile');
          const open = async () => {
            await session.client.inputTurn(encoder('ENC D'), 1);
            await stepWithProgress(session.client, 70 * MS);
            await press('LEFT');
            await stepWithProgress(session.client, 60 * MS);
          };
          await open();
          await shot(session, artifacts, 'src-before');
          for (let n = 0; n < 4; ++n) await press('DOWN');
          await stepWithProgress(session.client, 60 * MS);
          await shot(session, artifacts, 'src-highlight');
          await press('YES');
          await stepWithProgress(session.client, 55 * MS);
          const chosen = await status('src-confirm');
          expect(await link(16), JSON.stringify(chosen)).toBe(21);
          const reused = await wait(4, 'src-saved');
          expect(reused.tracks).toBe(savedTracks | (1 << 15));
          expect(reused).toMatchObject({ token: saved.token, frames: saved.frames, file: saved.file });
          await shot(session, artifacts, 'src-saved-tile');
          await open();
          await shot(session, artifacts, 'src-saved-row');
          await press('NO');
          const copy = await verifyFrozenFile(session, card, artifacts, hdr[7]!, hdr[2]!, saved.file, 'src-card', hdr[0] === hdr[1] ? 1 : 2);
          const reuse = await readLinks(copy, 'src-links');
          expect(reuse.ids).toEqual(map.ids.map((id, i) => i === 15 ? saved.id : id));
          expect(reuse.bytes.readUInt32BE(16)).toBe(map.bytes.readUInt32BE(16));
          expect((await listen(16, 'src-reused-t16')).map(v => v.ptr)).toEqual(hdr.slice(0, 2));
          // The standalone picker trial intentionally clears the last link.
          // Keep all three links for the pattern copy and second boot.
          if (process.env.SKETCHBOOK_COMPOSITION !== '1')
            await verifyNativeSourceEdits({session, artifacts, plan, slots, press}, 16, 21);
        }
        return;
      }
      if (process.env.SKETCHBOOK_PATTERN_TRIAL === '1') {
        expect(process.env.SKETCHBOOK_NATIVE_PROJECT, 'pattern trial needs a real saved project').toBe('1');
        const first = await read(live + 20);
        expect(first).toBeGreaterThan(0);
        const { select, secondSlots } = await patterns(saved, first);
        // Leave the tool closed for the whole round trip, including T2 playback.
        await press('SRC');
        await press('STOP');
        const away = await select(1, 2, 'pattern-a02');
        expect(away).toMatchObject({ ...secondSlots, tracks: 0, id: 0, token: 0, link2: 0, link9: 0 });
        const back = await select(0, 5, 'pattern-a01');
        expect(back).toMatchObject({
          tracks: 2,
          id: saved.id,
          file: saved.file,
          token: hdr[7],
          pin: 0,
          link2: 5,
          slot2: 0,
          link9: 0,
          descriptor: hdr,
        });
        await checkStereo(back.descriptor, hdr[2]!, artifacts, 'pattern-return');
        const overlay = path.join(artifacts, 'pattern-return.overlay');
        await session.client.call('card.overlay', { path: overlay });
        const after = cardAfter(card, overlay, path.join(artifacts, 'pattern-card'));
        expect((await readLinks(after, 'pattern-links')).bytes.equals(bytes), 'unchanged A01 map').toBe(true);
        if (process.env.SKETCHBOOK_RAM_TRIAL === '1') {
          // The RAM test starts with a live assignment on T9. Only the frozen
          // T2 was restored, so make that live assignment explicitly again.
          await press('SONG');
          await press('YES');
          await press('TRIG 9');
          expect(await status('pattern-live-again')).toMatchObject({ tracks: 2, link2: 5, link9: 1, slot9: 0 });
        }
      }
      if (process.env.SKETCHBOOK_RAM_TRIAL === '1') {
        const first = await read(live + 20);
        const retired = await read(probe + 4 * 10);
        expect(first).toBeGreaterThan(0);
        expect(await read(live + 48)).toBe(first);
        await press('YES');
        await press('TRIG 2');
        const unlinked = await wait(4, 'unlinked');
        expect(unlinked).toMatchObject({ tracks: 0, link2: 1, slot2: 0, link9: 1, slot9: 0 });
        expect(unlinked.descriptor).toEqual(hdr);
        await press('SONG', 'FUNC');
        await press('TRIG 1');
        try {
          await until(async () => (await read(probe + 4 * 10)) > retired, 20, 'old PCM returned to arena');
        } finally {
          await status('after-replace');
          record(artifacts, 'ram-reclaim', { header: await words(live, 14), probe: await words(probe, 48) });
        }
        const second = await read(live + 20);
        expect(second).toBeGreaterThan(0);
        expect(second).not.toBe(first);
        expect(await read(live + 48)).toBe(0);
        expect(await read(probe + 4 * 41)).toBe(hdr[7]);
        expect(await read(probe + 4 * 12)).toBe(1);
        // TRIG 1 in normal play closes Sketchbook. Reopen it for Freeze to Track.
        await press('SONG');
        await press('YES', 'FUNC');
        await until(
          async () => (await phase()) === 0 && (await read(live + 48)) === second,
          10,
          'reuse first frozen row',
        );
        expect(await read(live + 36)).toBe(1);
        expect(await read(live + 48)).toBe(second);
        await press('TRIG 2');
        const next = await wait(4, 'saved-again');
        expect(next).toMatchObject({ tracks: 2, link2: 5, slot2: 0, link9: 1, slot9: 0, pin: 0 });
        expect(next.id).toBeGreaterThan(saved.id);
        expect(next.descriptor[7]).not.toBe(hdr[7]);
        const after = await verifyFrozenFile(session, card, artifacts, hdr[7]!, hdr[2]!, saved.file, 'after-reuse', hdr[0] === hdr[1] ? 1 : 2);
        expect((await readLinks(after, 'after-links')).ids[1]).toBe(next.id);
      }
    },
    async reopen(savedCard: string) {
      const first = path.dirname(path.dirname(savedCard));
      const saved = JSON.parse(fs.readFileSync(path.join(first, 'saved.json'), 'utf8'));
      const original = JSON.parse(fs.readFileSync(path.join(first, 'frozen-file.json'), 'utf8'));
      const restored = await wait(5, 'restored');
      expect(restored).toMatchObject({
        tracks: 2,
        id: saved.id,
        file: original.file,
        link2: 5,
        slot2: 0,
        link9: 0,
        pin: 0,
      });
      expect(await read(live + 20), 'BUF 1 remains empty').toBe(0);
      const pin = restored.descriptor;
      expect(pin.slice(2, 5)).toEqual([original.frames, 48000, 1]);
      expect(pin[7]).toBeGreaterThan(0);
      expect(pin[7]).toBe(restored.token);
      await press('SRC');
      if (process.env.SKETCHBOOK_PATTERN_TRIAL === '1') {
        // Cold boot has no live BUF holding F1. Require both descriptor
        // removal and physical reclamation before returning to A01.
        expect(process.env.SKETCHBOOK_NATIVE_PROJECT).toBe('1');
        const { select, secondSlots } = await patterns(restored, 0);
        await press('STOP');
        expect(await select(1, 2, 'cold-a02')).toMatchObject({ ...secondSlots, tracks: 0, link2: 0, link9: 0 });
        await until(
          async () => (await read(probe + 12 * 4)) === 0 && (await read(live + 48)) === 0,
          20,
          'A01 RAM returned',
        );
        const empty = await status('cold-evicted');
        expect(empty.descriptor).toEqual(Array(8).fill(0));
        const back = await select(0, 5, 'cold-a01');
        expect(back).toMatchObject({
          tracks: 2,
          slot2: 0,
          link2: 5,
          link9: 0,
          id: saved.id,
          file: original.file,
          pin: 0,
        });
        expect(back.token).toBeGreaterThan(restored.token);
        expect(back.descriptor[7]).toBe(back.token);
        expect(await read(probe + 4 * 12)).toBe(1);
        await checkStereo(back.descriptor, original.frames, first, 'cold-return');
      } else await checkStereo(pin, original.frames, first, 'restored');

      // Replacing the source drops just the link. Compare the complete file
      // before and after the native selection on the second guest.
      await press('TRIG 2', 'TRK');
      await session.client.inputTurn(encoder('ENC D'), 1);
      await stepWithProgress(session.client, 65 * MS);
      if (process.env.SKETCHBOOK_PATTERN_TRIAL === '1') {
        await press('LEFT');
        await stepWithProgress(session.client, 50 * MS);
        await shot(session, artifacts, 'restored-src');
        await press('RIGHT');
      }
      await press('DOWN');
      const selected = await slots(2);
      expect(selected).toBeGreaterThan(0);
      await press('YES');
      const unlinked = await wait(4, 'unlinked');
      expect(unlinked).toMatchObject({ slot2: selected, link2: 0, tracks: 0 });
      const overlay = path.join(artifacts, 'unlinked.overlay');
      await session.client.call('card.overlay', { path: overlay });
      const after = cardAfter(card, overlay, path.join(artifacts, 'unlinked-card'));
      const { ids, bytes } = await readLinks(after, 'unlinked-map');
      expect(ids).toEqual(Array(16).fill(0));
      expect(bytes.readUInt32BE(16)).toBe(saved.id);
      const audio = (image: string) =>
        execFileSync(plusdriveBinary(), ['fs', 'cat', image, original.file, ...overlayArgs(image)]);
      expect(audio(after).equals(audio(card)), 'replacing T2 must preserve the file').toBe(true);
    },
  };
}
