import { sketchbookBytes } from './sketchbook-layout.ts';
import { sampleWav } from '@digi/regression/runtime/fixtures.ts';
import fs from 'node:fs';
import path from 'node:path';
import { createHash } from 'node:crypto';
import { describe, expect, test } from 'vitest';
import { encoder, MS, repoRoot, stepWithProgress, word, type Session } from '@digi/test-support';
import { withReusablePatchedSession } from '@digi/regression/reusable-session.ts';
import { expectRuntimeBoot } from '@digi/regression/runtime-boot.ts';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { buildCard } from '@digi/regression/runtime/card-store.ts';
import { bootInfoLoaded } from '@digi/regression/runtime/guest-mailbox.ts';
import { daemonBinary } from '@digi/regression/runtime/devices.ts';
import { dspBytes } from '@digi/regression/runtime/dsp-state.ts';
import { drainInputs } from '@digi/regression/runtime/input-drain.ts';
import { shot } from '@digi/regression/runtime/fx-shot.ts';
import { withPausedFxProtocol } from '@digi/regression/runtime/paused-fx-protocol.ts';
import { planSymbol, rememberShipMap, validateRuntimePlan, type RuntimePlan } from '@digi/regression/runtime/runtime-plan.ts';
import { prepareRuntimePlanModulesOffline } from '@digi/regression/runtime/runtime-plan-modules.ts';
import { overlapCard, testRecorderOverlap } from './recorder-overlap.ts';

import { testReadbackClients } from './readback-clients.ts';

const roots = ['core/live-samples', 'core/tool-view', 'core/ui', 'core/health', 'core/input'];
const hash = (b: Buffer) => createHash('sha256').update(b).digest('hex');
const advance = (s: Session, ms: number) => stepWithProgress(s.client, ms * MS);
async function tap(s: Session, key: string, settle: number, held?: string) {
  if (held) await s.client.inputButton(s.key(held), true);
  try {
    if (held) await advance(s, 5);
    await s.client.inputTap(s.key(key), 20 * MS);
    await advance(s, 25);
  } finally {
    if (held) {
      await s.client.inputButton(s.key(held), false);
      await advance(s, 5);
    }
  }
  if (settle) await advance(s, settle);
}

const recorderTiming = (
  client: { id: string; file: () => string },
  mode?: string,
  runDir?: string,
  suppliedImage?: string,
) => describe.skipIf(!mode)(`Sketchbook on current DT2 Core (${mode})`, () => {
  const both = process.env.SB_MODE === 'duet';
  const comboFile = (name:string) => path.join(path.dirname(suppliedImage!),name);
  const overlap = mode === 'overlap';
  const patternSteps = mode === 'step128' ? 128 : mode === 'step64' ? 64 : 16;
  const long = patternSteps > 16;
  const step = mode === 'step' || long;
  let dkm: string;
  let plan: RuntimePlan;
  let card: string;
  let artifacts: string;
  const fixture = withReusablePatchedSession(
    {
      device: 'dt2', firmware: '1.17', dsp: 'sharc', startEmpty: true, runDir,
      get binary() { return daemonBinary('dt2'); },
    },
    {
      prepareBaseline: async (session) => {
        artifacts = path.join(session.runDir, 'timing');
        dkm = client.file();
        fs.mkdirSync(artifacts, {recursive: true});
        const filePlan: RuntimePlan | undefined = suppliedImage
          ? JSON.parse(fs.readFileSync(suppliedImage.replace(/\.syx$/, '.plan.json'), 'utf8'))
          : undefined;
        if (suppliedImage && !filePlan?.output) throw new Error('supplied image plan lacks its output hash');
        if (suppliedImage && filePlan) rememberShipMap(filePlan, suppliedImage.replace(/\.syx$/, '.plan.json'));
        const prepared = suppliedImage && filePlan?.output ? {
          plan: filePlan, syx: suppliedImage, preparedImage: {
            syx: suppliedImage, baseSha256: filePlan.base.syx_sha256, syxSha256: filePlan.output.syx_sha256,
            modules: filePlan.modules.map(id => id.split('@')[0]!),
          },
        } : await prepareRuntimePlanModulesOffline(session.options, session.runDir, artifacts,
          ['DKRT_BOOT', 'live_state', 'live_clock', 'tool_view_client'], {modules: overlap
            ? [...roots, 'core/rows', 'core/dyndsp', 'core/dynfx', 'core/lfo-table'] : roots});
        plan = prepared.plan;
        const extra = both ? {modules:[
            {name: 'modules/capicola.dkm',file:comboFile('capicola.dkm')},
            {name: 'services/stretch-renderer.dks',file:comboFile('stretch-renderer.dks')},
            {name: 'ports/dt2-1.17.dkport',file:comboFile('dt2-1.17.dkport')},
          ],selection:['modules/capicola.dkm'],drive:[]} : overlap ? overlapCard(artifacts) : {modules: [], selection: [], drive: []};
        const reference = path.join(artifacts, 'reference.wav');
        if (mode === 'assignment') fs.copyFileSync(process.env.QUALITY_WAV!, reference);
        const cardImage = await buildCard('dt2', {
          dir: session.runDir, syx: path.join(repoRoot(), 'firmware/Digitakt_II_OS1.17.syx'),
          systemPackage: false,
          modules: [
            {name: 'digikit/system.dksp', file: prepared.syx.replace(/\.syx$/, '.dksp')},
            {name: 'modules/sketchbook.dkm', file: dkm}, ...extra.modules,
          ], selection: [...extra.selection, 'modules/sketchbook.dkm'], drive: mode === 'assignment' ? [{name: 'reference.wav', file: reference}] : extra.drive,
        });
        card = cardImage;
        return {cardImage, preparedImage: prepared.preparedImage, guard: {protect: [], allow_pc: []}, relaxedReady: true};
      },
      finishCase: async ({session}) => {
        record(artifacts, 'status-final', await session.status());
        record(artifacts, 'diagnostics-final', await session.client.call('diagnostics'));
      },
    }, 'Sketchbook recorder');
  test('one-shot recorder timing through the loaded tool', async () => {
    expect(['step', 'step64', 'step128', 'legacy', 'overlap', 'readback', 'assignment']).toContain(mode);
    const runtime = fixture.runtime, { session } = runtime;
    await expectRuntimeBoot(runtime);
    validateRuntimePlan(plan, session);
    await drainInputs(session);
    await session.client.call('run.mode', { mode: 'paused' });
    const boot = await bootInfoLoaded(session, plan, both ? 2 : overlap ? 3 : 1);
    record(artifacts, 'boot', boot);
    const modules = await withPausedFxProtocol(runtime, (dk) => dk.modules());
    record(artifacts, 'modules', modules);
    expect(boot.safe).toBe(0);
    if(both) expect(modules.map(m=>m.name)).toContain('machine-lab/capicola');
    expect(boot.results).toEqual(both ? [0,0] : overlap ? [0, 0, 0] : [0]);
    const sketchbook = modules.find(module => module.name === client.id);
    expect(sketchbook).toBeDefined();
    expect(modules.map(m=>m.name)).toEqual(['machine-lab/capicola','machine-lab/sketchbook']);
    expect(sketchbook!.cf_base).toBe(0x4504cae0);
    expect(sketchbook!.version).toBe(0x700);
    expect(sketchbook!.cf_size).toBe(sketchbookBytes(dkm));
    if (overlap) expect(modules.map(module => module.name)).toEqual(expect.arrayContaining(['digikit/shot', 'test/track-select']));
    const live = planSymbol(plan, 'live_state'), clock = planSymbol(plan, 'live_clock');
    const descriptor = await word(session, planSymbol(plan, 'tool_view_client') + 4);
    const panel = await word(session, descriptor + 8);
    expect(panel).toBeGreaterThan(sketchbook!.cf_base);
    const press = (key: string, held?: string) => tap(session, key, 0, held);
    const read = (addr: number) => word(session, addr);
    const phase = () => read(live + 12);
    const rawStep = async () => (await read(0x43164f98)) >>> 16;
    async function until(check: () => Promise<boolean>, ms: number, label: string) {
      for (let elapsed = 0; elapsed <= Math.max(6000, patternSteps * 140); elapsed += ms) {
        if (await check()) return;
        await advance(session, ms);
      }
      throw new Error(label);
    }
    const move = async (key: string, field: number, target: number) => {
      for (let i = 0; i < 40; ++i) {
        const current = await read(field);
        if (current === target) return;
        await session.client.inputTurn(encoder(key), Math.sign(target - current) * 12);
        await advance(session, 40);
      }
      expect(await read(field), key).toBe(target);
    };
    const kit=await read(0x43165028);
    const address=(t:number)=>kit+(t-1)*0x450;
    const slots=async(t:number)=>(await read(address(t)+0x80))>>>16;
    const dump=async (t:number)=>{
      const a=address(t);
      const bytes=await Promise.all(Array.from({length:68},(_,i)=>read(a+i*4)));
      const raw=bytes.flatMap(x=>[x>>>24,(x>>>16)&255,(x>>>8)&255,x&255]);
      const lev=(await read(kit+0x14+(t-1)*2))>>>24;
      return {t,lev,src:raw[0x8c],vol:raw[0xbe],slot:await slots(t),raw};
    };
    const targets=[9,2,16];
    record(artifacts,'profiles',await Promise.all([1,...targets].map(dump)));
    const dsp=async(p:number,n:number)=>{
      const m=await dspBytes(session,p,n*4);
      return Array.from({length:n},(_,i)=>m.readUInt32LE(i*4));
    };
    const save=async (tag:string,ptr:number,n:number)=>{
      const b=Buffer.alloc(n*2);
      for(let j=0;j<n*2;j+=32768)(await dspBytes(session,ptr+j,Math.min(32768,n*2-j))).copy(b,j);
      fs.writeFileSync(path.join(artifacts,tag+'.s16le'),b);
    }
    const native=async (t:number)=>{
      const slot=await slots(t);
      const h=await dsp(0x257810+20*slot,5);
      record(artifacts,'stock'+t,{slot,h});
      if(h[2]!>0 && h[2]!<=360000)
        for(const ch of [0,1])await save('stock'+t+'-'+ch,0x8422b9c8+h[ch]!,h[2]!/2);
    };
    const start=async (name:string)=>{
      await session.client.call('pcm.tap',{action:'start'});
      await session.client.call('pcm.tap',{action:'capture',path:path.join(artifacts,name+'.wav')});
    };
    const stop=async ()=>{await session.client.call('pcm.tap',{action:'capture_stop'});};
    const direct=process.env.QUALITY_MODE==='stock';
    await press('SRC');
    if(!direct) {
      await press('SONG');
      await move('ENC D',panel+88,1);
      await move('ENC F',panel+96,1);
      await press('SRC');
      await start('MAIN');
      await press('SONG','FUNC');
      await press('TRIG 1');
      await advance(session,235);
      await stop();
      await until(async()=>await phase()===0,10,'published');
      const h=await dsp(planSymbol(plan,'_ex_live'),8);
      const gain=(await dspBytes(session,planSymbol(plan,'_dv_buf_planes'),12)).readFloatLE(8);
      record(artifacts,'capture',{h,gain,peak:await dsp(planSymbol(plan,'_sb_peak'),1),state:await dsp(planSymbol(plan,'_sb_state'),10)});
      expect(h[2]).toBeGreaterThan(10000);
      for(const ch of [0,1])await save('recorded'+ch,h[ch]!,h[2]!);
      await native(1);
    }
    const hdr=await dsp(planSymbol(plan,'_ex_live'),8);
    const info=async(label:string)=>{
      const status={id:await dsp(planSymbol(plan,'_sb_cue_id'),1),
       frames:await dsp(planSymbol(plan,'_sb_cue_pos'),1),ack:await dsp(planSymbol(plan,'_sb_cue_ack'),1),
       mode:await read(panel), row:await read(panel+8), err:(await read(panel+76))|0, slot:await slots(9)};
      record(artifacts,label,status);return status;
    }
    await press('STOP');await press('STOP');await advance(session,115);
    await press('SONG');
    await start('cue');
    await press('RIGHT');
    await advance(session,35);
    const early=await info('early');
    await advance(session,320); await stop();
    const last=await info('last');
    await start('interrupted');
    await press('RIGHT');await advance(session,55);await info('again');
    await press('STOP');await advance(session,225);await info('cancelled');await stop();
    await press('YES','FUNC');await advance(session,58);await press('TRIG 16');
    await info('froze');
    await press('DOWN');
    for(let i=0;i<4;i++)await press('DOWN');
    await info('list');
    await start('pinned');
    await press('RIGHT');await advance(session,375);await stop();
    const pin=await info('pinned');
    expect(early.id).toEqual([1]);expect(early.err).toBe(0);expect(early.frames[0]).toBeGreaterThan(0);
    expect(last.frames[0]).toBe(hdr[2]);expect(last.ack[0]).toBe(1);
    expect(pin.ack[0]).toBe(3);expect(pin.frames[0]).toBe(hdr[2]);
    expect(pin.row).toBe(4);
    const expected=Buffer.alloc(hdr[2]!*8);
    for(const ch of [0,1]){
      const raw=fs.readFileSync(path.join(artifacts,'recorded'+ch+'.s16le'));
      for(let i=0;i<hdr[2]!;i++)expected.writeFloatLE(raw.readInt16LE(i*2)/32768,i*8+4*ch);
    }
    // The emulator represents silent output as -0.0. Compare exact
    // samples with only the sign of float zero canonicalized.
    const output=(file:string)=>{
      const buf=fs.readFileSync(path.join(artifacts,file+'.wav')).subarray(44);
      for(let i=0;i<buf.length;i+=4)
        if(buf.readUInt32LE(i)===0x80000000)buf.writeUInt32LE(0,i);
      return buf;
    };
    for(const file of ['cue','pinned']){
      const out=output(file);
      const offset=out.indexOf(expected);
      expect(offset,file).toBeGreaterThanOrEqual(0);
      expect(offset%8).toBe(0);
      expect(out.subarray(0,offset).every(v=>!v)).toBe(true);
      expect(out.subarray(offset+expected.length).every(v=>!v)).toBe(true);
    }
    const cancelled=output('interrupted');
    expect(cancelled.subarray(0,3200*8).some(v=>v!==0)).toBe(true);
    expect(cancelled.subarray(6400*8).every(v=>!v)).toBe(true);
    await session.expectNoFault('clean live and frozen audition');
  }, 520_000);
});
const { SKETCHBOOK_TIMING: mode, SKETCHBOOK_RUN: runDir, SKETCHBOOK_DKM: dkm } = process.env;
const image = process.env.SKETCHBOOK_TEST_IMAGE ?? (mode === 'readback' ? process.env.SKETCHBOOK_READBACK_IMAGE : undefined);

recorderTiming({ id: 'machine-lab/sketchbook', file: () => dkm! }, runDir && dkm ? mode : undefined, runDir, image);
