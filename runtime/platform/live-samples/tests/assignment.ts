import { createHash } from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';
import { expect } from 'vitest';
import { encoder, MS, stepWithProgress, word, type Session } from '@digi/test-support';
import { dspBytes } from '@digi/regression/runtime/dsp-state.ts';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { readPcm } from '@digi/regression/runtime/pcm-files.ts';

interface AssignmentCase {
  session: Session;
  artifacts: string;
  live: number;
  panel: number;
  pattern: number;
  press(key: string, held?: string): Promise<void>;
  move(key: string, address: number, value: number): Promise<void>;
  until(check: () => Promise<boolean>, ms: number, label: string): Promise<void>;
}

export async function testAssignment({ session, artifacts, live, panel, pattern, press, move, until }: AssignmentCase) {
  const read = (address: number) => word(session, address);
  const advance = (ms: number) => stepWithProgress(session.client, ms * MS);
  const idle = () => until(async () => (await read(live + 12)) === 0, 10, 'publish recording');
  // Native OS 1.17 parameter 0x16 reads one byte at pattern track + 0x481.
  const length = async (track: number) => (await read(pattern + 0x6a5 * (track - 1) + 0x481)) >>> 24;
  const assignment = async (track: number) => {
    await press('YES');
    await press('TRIG ' + track);
    expect((await read(panel + 76)) | 0, 'assign to track ' + track).toBe(0);
  };
  const kit = await read(0x43165028);
  const slot = async (track: number) => (await read(kit + 0x450 * (track - 1) + 0x80)) >>> 16;
  const nativeTempo = () => read(0x402b67fc); // backing value of the OS 1.17 tempo getter
  const recordedTempo = await nativeTempo();
  expect(recordedTempo).toBeGreaterThanOrEqual(3600);
  expect(recordedTempo).toBeLessThanOrEqual(36000);
  const frames = Math.ceil(86400000 / recordedTempo);
  record(artifacts, 'project', {recordedTempo, frames, length1:await length(1), length2:await length(2),
    defaultSlots:await Promise.all([1,2,16].map(slot))});
  const symbol = (name: string) => {
    const plan = fs.readFileSync(process.env.SKETCHBOOK_TEST_IMAGE!.replace(/\.syx$/, '.plan.json'), 'utf8');
    return Number(plan.match(new RegExp('core/live-samples@[^:]+:' + name + '": (\\d+)'))![1]);
  };
  const slots = async () => Promise.all([1, 2, 3, 4, 5].map((x) => slot(x)));
  const lanes = async (track: number) =>
    Promise.all(
      [0, 1].map(async (ch) => {
        const m = await dspBytes(session, 0x2412cc + ((track - 1) * 2 + ch) * 0x1d8, 444);
        return {
          ptr: m.readUInt32LE(0),
          active: m[440],
          bits: m.readUInt32LE(440),
          phase: m.readUInt32LE(436),
          frames: m.readUInt32LE(392),
        };
      }),
    );
  const key = (n: number) => session.key('TRIG ' + n);
  const st = symbol('sb'),
    mem = symbol('_sb_state'),
    hd = symbol('_ex_live');
  const words = (p: number, n: number) => Promise.all(Array.from({ length: n }, (_, i) => read(p + i * 4)));
  const dsp = async (p: number, n: number) => {
    const m = await dspBytes(session, p, n * 4);
    return Array.from({ length: n }, (_, i) => m.readUInt32LE(4 * i));
  };
  const packet = async (tag: string) => {
    const r = {
      tag,
      sb: await words(st, 19),
      state: await dsp(mem, 10),
      hdr: await dsp(hd, 32),
      slots: await slots(),
      gen: await words(live + 24, 4),
      phase: await read(live + 12),
      pub: await read(live + 20),
      last: (await read(live + 16)) | 0,

      err: (await read(panel + 76)) | 0,
    };
    record(artifacts, tag, r);
    return r;
  };
  const planes = async (n: number, tag: string, h: number[]) => {
    for (let c = 0; c < 2; c++) {
      const out = Buffer.alloc(n * 2);
      for (let i = 0; i < n * 2; i += 32768) {
        const chunk = await dspBytes(session, h[c]! + i, Math.min(n * 2 - i, 32768));
        chunk.copy(out, i);
      }
      fs.writeFileSync(path.join(artifacts, tag + c + '.s16le'), out);
    }
  };
  const frozen = symbol('_sb_pins');
  const trace = async (tag: string) => {
    const active = await packet(tag);
    const item = {
      pin: await dsp(frozen, 16),
      ack: await dsp(symbol('_sb_pinned'), 2),
      clip: await words(panel + 40, 3),
      snaps: await words(live + 36, 7),
      ...active,
    };
    record(artifacts, tag + '-freeze', item);
    return item;
  };
  // No test symbols, memory writes or recorder model. Only a stock
  // stereo project sample, native controls, passive reads and audio taps.
  const stock = async () => {
    const h = await dspBytes(session, 0x257810, 1024 * 20);
    const slot1 = await slot(1);
    return { slot1, frames: h.readUInt32LE(slot1 * 20 + 8),
      headers: createHash('sha256').update(h).digest('hex') };
  };
  // Directly check the DSP memory immediately before and after the two takes.
  const capBase = 0x8422b9c8 + 392*1024*1024;
  const checkRing = async () => {
    const h=createHash('sha256');
    for (let offset=0; offset<32*0x5000; offset+=32768)
      h.update(await dspBytes(session,capBase+264+offset,Math.min(32768,32*0x5000-offset)));
    return h.digest('hex');
  };
  const capi = process.env.SB_ACTIVE_STRETCH === '1';
  const marker = async () => (await dsp(0x200e0000,1))[0]!;
  const startMarker=await marker();
  if (capi) expect(startMarker).toBe(0);
  const ringBefore=await checkRing();
  const before = await stock();
  record(artifacts, 'before', before);
  // Verify the source alongside the actual note, after the isolated trigs.
  await move('ENC D', panel + 88, 0);
  await move('ENC F', panel + 96, 1);
  await assignment(2);
  await press('SRC');
  const hit = async (delay: number) => {
    await press('SONG', 'FUNC');
    if (delay) await advance(delay);
    await session.client.inputButton(key(1), true);
    await advance(14);
    await session.client.inputButton(key(1), false);
    await advance(200);
    await idle();
  };
  await hit(0);
  await press('SONG');
  if(capi){
    const currentMarker=await marker();
    record(artifacts,'voice',{startMarker,currentMarker});
    expect(currentMarker,'Capicola rendering T1 into MAIN').toBeGreaterThan(0);
  }
  const a = await trace('original');
  expect(a.hdr[2]).toBe(frames);
  await planes(frames, 'old', a.hdr);
  await press('YES', 'FUNC');
  await advance(50);
  const p = await trace('pinned');
  record(artifacts, 'request', {mode: await read(panel), ref: await read(panel+16), error:p.err});
  expect(p.pin.slice(0,8)).toEqual(a.hdr.slice(0,8));
  expect(p.clip[0]).toBe(0);
  expect(await read(panel)).toBe(3);
  await press('TRIG 16');
  const assigned = await trace('assigned');
  expect(assigned.err).toBe(0);
  expect(await read(panel)).toBe(0);
  expect(await slot(16)).toBe(0);
  await press('SRC');
  await hit(49);
  await advance(85);
  const b = await trace('replaced');
  await planes(frames, 'kept', b.pin);
  await planes(frames, 'new', b.hdr);
  const binding = async () => ({
    t16: (await read(symbol('sb_kit') + 20)) & 255,
    t2: ((await read(symbol('sb_kit') + 8)) >>> 16) & 255,
  });
  const audition = async (t: number, tag: string) => {
    const file = path.join(artifacts, tag + '.wav');
    await session.client.call('pcm.tap', { action: 'start' });
    await session.client.call('pcm.tap', { action: 'capture', path: file });
    await session.client.inputButton(key(t), true);
    await advance(21);
    const voice = await lanes(t);
    await advance(180);
    await session.client.inputButton(key(t), false);
    await advance(65);
    await session.client.call('pcm.tap', { action: 'capture_stop' });
    const data = readPcm(file);
    const item = { voice, t, slot: await slot(t), binding: await binding(), peak: Math.max(...data.map(Math.abs)) };
    record(artifacts, tag, item);
    return item;
  };
  const old = await audition(16, 'T16');
  const liveOut = await audition(2, 'T2');
  const after = await stock();
  record(artifacts, 'after', after);
  const ringAfter=await checkRing();
  const addresses=[...a.hdr.slice(0,2),...b.hdr.slice(0,2)];
  record(artifacts,'coexistence',{capBase,ringBefore,ringAfter,addresses,frames});
  if(capi){
    expect(ringAfter,'Active STRETCH writes into its rings').not.toBe(ringBefore);
    expect((await read(kit+0x7e))>>>16,'Capicola is still on').toBe(256);
    expect((await dspBytes(session,0x2559ba,2)).readUInt16LE(0)).toBe(256);
  }else expect(ringAfter,'Capicola rings after two captures').toBe(ringBefore);
  for (const p of addresses) {
    expect(p).toBeGreaterThanOrEqual(0x8422b9c8 + 32);
    expect(p + frames*2 + 16).toBeLessThanOrEqual(capBase);
  }
  expect(before).toEqual(after);
  expect(before.frames).toBeGreaterThan(0);
  expect(old.binding).toEqual({t16: 5, t2: 1});
  expect(liveOut.binding).toEqual(old.binding);
  for (let i = 0; i < 2; i++) {
    const pcm = (s: string) => fs.readFileSync(path.join(artifacts, s + i + '.s16le'));
    expect(pcm('kept').equals(pcm('old'))).toBe(true);
    expect(pcm('kept').equals(pcm('new'))).toBe(false);
    expect(a.hdr[i]).not.toBe(b.hdr[i]);
    expect(old.voice[i]).toMatchObject({ptr:a.hdr[i], active:1, frames:frames});
    expect(liveOut.voice[i]).toMatchObject({ptr:b.hdr[i], active:1, frames:frames});
  }
  expect(Math.min(old.peak,liveOut.peak)).toBeGreaterThan(0.0001);
  // Quick Freeze must use T2's BUF 1 while the panel shows an empty BUF 2.
  await press('TRIG 2', 'TRK');
  await advance(60);
  await press('SONG');
  await advance(60);
  await move('ENC A', panel+4, 1);
  const panelState = async (name: string) => {
    const state = {selected: await read(panel+4), mode: await read(panel),
      ref: await read(panel+16), ticket: await words(panel+238,2), release: await read(panel+20),
      status: await words(live,13), header:await dsp(frozen+32,8), ack:await dsp(symbol('_sb_pinned'),2),
      error: (await read(panel+76)) | 0, data: await words(panel+246,6), binding:await binding()};
    record(artifacts,name,state);
    return state;
  };
  const initial=await panelState('quick-before');
  expect(initial.selected).toBe(1);
  expect(initial.data.slice(4)).toEqual([2,1]);
  await press('UP','FUNC');
  await advance(180);
  const held=await panelState('quick-after');
  expect(held.binding).toEqual({t16:5,t2:6});
  expect(held.data.slice(4)).toEqual([2,6]);
  const pin2=await dsp(frozen+32,8);
  expect(pin2).toEqual(b.hdr.slice(0,8));
  // RAM list row 4 (zero based) is the first frozen take.
  await press('DOWN');
  for(let i=0;i<3;i++)await press('DOWN');
  expect(await read(panel+8)).toBe(4);
  await press('YES');
  await press('TRIG 2');
  await advance(100);
  const reused=await panelState('ram-list-reuse');
  expect(reused.binding).toEqual({t16:5,t2:5});
  await press('SRC');
  const replay=await audition(2,'T2-reuse');
  expect(replay.peak).toBeGreaterThan(0.0001);
  expect(replay.voice.map(v=>v.ptr)).toEqual(a.hdr.slice(0,2));
  expect(await stock()).toEqual(before);
}
