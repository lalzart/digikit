import { planeCount } from './sketchbook-layout.ts';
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
  const frames = Math.ceil(16*86400000 / recordedTempo);
  record(artifacts, 'project', {recordedTempo, frames, length1:await length(1), length2:await length(2),
    defaultSlots:await Promise.all([1,2,16].map(slot))});
  const symbol = (name: string) => {
    const plan = fs.readFileSync(process.env.SKETCHBOOK_TEST_IMAGE!.replace(/\.syx$/, '.plan.json'), 'utf8');
    return Number(plan.match(new RegExp('core/(?:live-samples|dsp-voice)@[^:]+:' + name + '": (\\d+)'))![1]);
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

  const before=await stock();
  const machine=async (t:number)=>(await read(kit+(t-1)*0x450+0xd6))>>>24;
  record(artifacts,'before',{...before,types:await Promise.all([1,2,9].map(machine)),slots:await Promise.all([1,2,9].map(slot))});
  await move('ENC D', panel+88,4);
  await move('ENC F', panel+96,1);
  await press('SONG','FUNC');
  await trace('starting');
  await advance(Math.ceil(frames/48)+80);
  await idle();
  const a=await trace('finished');
  await press('STOP');
  await advance(150);
  expect(a.hdr[2]).toBe(frames);
  await planes(frames,'recorded',a.hdr);
  const binding=async()=>({t9:(await read(symbol('sb_kit')+16))>>>24,t2:((await read(symbol('sb_kit')+8))>>>16)&255});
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

  record(artifacts, 'gain', {peak:await dsp(symbol('_sb_peak'),1),
      active:await dsp(symbol('_dv_buf_active'),1), rows:await dsp(symbol('_dv_buf_planes'), planeCount * 3)});
  await assignment(9);
  record(artifacts,'bound9',{id:await binding(),slot:await slot(9),type:await machine(9),len:await length(9)});
  await press('SRC');
  const nine=await audition(9,'T9');
  await press('SONG');
  await assignment(2);
  await press('SRC');
  const two=await audition(2,'T2');
  for(const take of [nine,two]){
    expect(take.slot).toBe(0);
    for(let i=0;i<2;i++)expect(take.voice[i]).toMatchObject({ptr:a.hdr[i],active:1,frames});
    expect(take.peak).toBeGreaterThan(0.0001);
  }
  expect(await stock()).toEqual(before);

  // Re-record both T2 and T9 to BUF 1. The old reader must stay
  // valid until stopped. The new take should have one bounded gain.
  await press('STOP'); await press('STOP');
  await press('SONG');
  await move('ENC D',panel+88,0);
  await press('SRC');
  await press('SONG','FUNC');
  await session.client.inputButton(key(2),true);
  await session.client.inputButton(key(9),true);
  await advance(220);
  await idle();
  const b=await trace('hot');
  const gainRows = async () => {
    const bytes = await dspBytes(session, symbol('_dv_buf_planes'), planeCount * 12);
    const rows=[];
    for (let i=0;i<bytes.length;i+=12) if(bytes.readUInt32LE(i)) rows.push({
      left:bytes.readUInt32LE(i), right:bytes.readUInt32LE(i+4), gain:bytes.readFloatLE(i+8)});
    return rows;
  };
  const peak=(await dsp(symbol('_sb_peak'),1))[0]!;
  const active=await gainRows();
  record(artifacts,'hot-rows',{peak,active,voice:await lanes(2)});
  await session.client.inputButton(key(2),false);
  await session.client.inputButton(key(9),false);
  await press('STOP');await press('STOP');
  await advance(210);
  const replay=await audition(9,'T9-hot');
  const after=await gainRows();
  record(artifacts,'after-release',{after});
  expect(peak).toBeGreaterThan(5120);
  expect(active.find(r=>r.left===b.hdr[0])?.gain).toBeCloseTo(12.83*26624/Math.max(peak,26624),4);
  expect(active.find(r=>r.left===a.hdr[0])?.gain).toBeCloseTo(12.83,4);
  expect(replay.voice.map(v=>v.ptr)).toEqual(b.hdr.slice(0,2));
  expect(replay.peak).toBeGreaterThan(.001);
  expect(replay.peak).toBeLessThan(1);
  expect(after.map(r=>r.left)).toEqual([b.hdr[0]]);
  expect(await stock()).toEqual(before);
}
