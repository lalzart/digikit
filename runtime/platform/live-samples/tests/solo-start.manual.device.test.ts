import { preloadCount, projectB, residentCard, residentFullCard, residentPairCard, residentStockCard } from './resident-card.ts';
import { residentReopen } from './resident-reopen.ts';
import { residentReclaim } from './resident-reclaim.ts';
import { residentRecording, waitForBank } from './resident-recording.ts';
import { reopenPreviousLink } from './save-recovery.ts';
import { residentSession } from './resident-session.ts';
import { sketchbookBytes, residentLimit } from './sketchbook-layout.ts';
import fs from 'node:fs';
import path from 'node:path';
import { describe, expect, test } from 'vitest';
import { encoder, MS, repoRoot, stepWithProgress, word, type Session } from '@digi/test-support';
import { withReusablePatchedSession } from '@digi/regression/reusable-session.ts';
import { expectRuntimeBoot } from '@digi/regression/runtime-boot.ts';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { buildCard } from '@digi/regression/runtime/card-store.ts';
import { cardOverlay, linkCard } from '@digi/regression/runtime/write-safety.ts';
import { verifySourcePicker } from './source-picker.ts';
import { verifyPanelLights } from './panel-lights.ts';
import { verifySourceLock } from './source-lock.ts';
import { nativeProject } from './restore-project.ts';
import { restoreTrial } from './restore-reboot.ts';
import { finishComposition, reopenComposition, reopenFreezePair } from './composition.ts';
import { verifyFrozenFile } from './frozen-file.ts';
import { bootInfoLoaded } from '@digi/regression/runtime/guest-mailbox.ts';
import { daemonBinary } from '@digi/regression/runtime/devices.ts';
import { dspBytes } from '@digi/regression/runtime/dsp-state.ts';
import { drainInputs } from '@digi/regression/runtime/input-drain.ts';
import { shot } from '@digi/regression/runtime/fx-shot.ts';
import { withPausedFxProtocol } from '@digi/regression/runtime/paused-fx-protocol.ts';
import { planSymbol, rememberShipMap, validateRuntimePlan, type RuntimePlan } from '@digi/regression/runtime/runtime-plan.ts';
import { prepareRuntimePlanModulesOffline } from '@digi/regression/runtime/runtime-plan-modules.ts';
import { overlapCard } from './recorder-overlap.ts';

const roots = ['core/live-samples', 'core/tool-view', 'core/ui', 'core/health', 'core/input'];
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
  const both = process.env.SKETCHBOOK_BUNDLED === '1';
  if (mode && both && (mode !== 'assignment' || !suppliedImage))
    throw new Error('Bundled boot requires the assignment fixture and a supplied OS image.');
  const firstBufferTrial = process.env.SKETCHBOOK_FIRST_BUFFER === '1';
  const trialRestore = process.env.SKETCHBOOK_RESTORE_TRIAL === '1';
  if (mode && firstBufferTrial && (!both || !trialRestore || residentLimit !== 128 || process.env.SKETCHBOOK_NATIVE_PROJECT !== '1'))
    throw new Error('First BUF needs the bundled 128-take project profile and native Save As or LOAD.');
  const resident = process.env.SKETCHBOOK_RESIDENT_TRIAL === '1';
  const reopenResident = resident && process.env.SKETCHBOOK_RESIDENT_REOPEN === '1';
  const automatic = process.env.SKETCHBOOK_RESIDENT_AUTO === '1';
  const reload = process.env.SKETCHBOOK_RESIDENT_RELOAD === '1';
  const pair = process.env.SKETCHBOOK_RESIDENT_ABA === '1';
  const switchTest = process.env.SKETCHBOOK_RESIDENT_INTERRUPT;
  const interrupt = switchTest === 'resume' ? 'resume' : switchTest === '1' ? 'return' : undefined;
  if (mode && interrupt && (!pair || process.env.SKETCHBOOK_RESIDENT_TAIL === '1')) throw new Error('The interrupted save trial needs the native A/B/A project pair.');
  const tail = process.env.SKETCHBOOK_RESIDENT_TAIL === '1';
  if (mode && tail && !pair) throw new Error('The active voice trial needs the native A/B/A project pair.');
  const off = process.env.SKETCHBOOK_RESIDENT_RECLAIM === 'off';
  const reclaim = off || process.env.SKETCHBOOK_RESIDENT_RECLAIM === '1';
  if (mode && process.env.SKETCHBOOK_RESIDENT_GAPS === '1' && !reclaim)
    throw new Error('The fragmented RAM trial needs a reclaim case.');
  const mixed = process.env.SKETCHBOOK_RESIDENT_STOCK === '1';
  if (mode && mixed && (!off || process.env.SKETCHBOOK_RESIDENT_GAPS !== '1'))
    throw new Error('Mixed RAM requires the native OFF and gap reuse case.');
  const full = process.env.SKETCHBOOK_RESIDENT_FULL === '1';
  const reopenFull = process.env.SKETCHBOOK_RESIDENT_FULL === 'reopen';
  const fullPair = process.env.SKETCHBOOK_RESIDENT_FULL === 'pair';
  const recovery = process.env.SKETCHBOOK_SAVE_CUT;
  if (mode && recovery && (residentLimit !== 128 || !(recovery === 'link' ? full : recovery === 'reopen' && reopenFull)))
    throw new Error('Use the full 128-take test for a failed link, then reopen the card captured before retry.');
  const overflow = process.env.SKETCHBOOK_RESIDENT_FULL === 'overflow';
  if (mode && overflow && (!pair || interrupt || reclaim || tail))
    throw new Error('The overflow trial needs an unmodified second project and native LOAD.');
  if (mode && fullPair && !pair) throw new Error('The two full banks need the native project pair.');
  if (mode && (full || reopenFull) && (!trialRestore || !automatic || (full && reload) || pair || reclaim || preloadCount !== 32))
    throw new Error('Full directory needs the expanded recording card and an automatic first LOAD.');
  if (mode && reclaim && (!trialRestore || !automatic || reload || preloadCount !== 32))
    throw new Error('RAM reuse needs automatic restore of the expanded recording card, without a second LOAD.');
  if (mode && pair && (!reload || !trialRestore || preloadCount !== 32))
    throw new Error('A/B/A needs an expanded recording card, automatic restore and native reload.');
  const composition = process.env.SKETCHBOOK_COMPOSITION === '1';
  const resave = process.env.SKETCHBOOK_RESAVE === '1';
  const ownership = process.env.SKETCHBOOK_OWNERSHIP === '1';
  const machineChange = process.env.SKETCHBOOK_SWITCH === '1';
  if (mode && ((automatic && !reopenResident && !composition) || (reload && !automatic)))
    throw new Error('Automatic preload requires resident reopen. A second LOAD also needs automatic preload.');
  let savedCard = trialRestore ? process.env.SKETCHBOOK_RESTORE_CARD : undefined;
  const recallPair = process.env.SKETCHBOOK_RECALL_PAIR;
  if (mode && recallPair && (!['intact', 'missing', 'guard', 'guard-retry'].includes(recallPair) || !both || !composition ||
      !savedCard || !automatic || resave || ownership || machineChange))
    throw new Error('Use intact, missing, guard or guard-retry with the bundled two-freeze card and automatic LOAD.');
  if (mode && ownership && (!composition || !savedCard || resave || machineChange))
    throw new Error('Project ownership needs its own copy of the saved two-pattern card and automatic LOAD.');
  if (mode && machineChange && (!composition || !savedCard || resave))
    throw new Error('The machine-change test needs the original two-pattern card and automatic LOAD.');
  if (mode && resave && (!composition || !savedCard))
    throw new Error('The repeated SAVE test needs the two-pattern composition card and automatic LOAD.');
  const gestures = process.env.SKETCHBOOK_GESTURES === '1';
  const rolling = gestures && process.env.SKETCHBOOK_ROLLING === '1';
  if (mode && composition && (mode !== 'assignment' || !trialRestore || resident || reload || residentLimit !== 128 ||
      process.env.SKETCHBOOK_NATIVE_PROJECT !== '1' || (savedCard ? !automatic : !rolling || automatic)))
    throw new Error('Composition needs a rolling native 128-take session or its unmodified card with automatic recall.');
  if (mode && process.env.SKETCHBOOK_ROLLING === '1' && (!gestures || residentLimit !== 128))
    throw new Error('The rolling session needs the 128-take gesture trial.');
  if (mode && gestures && (mode !== 'assignment' || !trialRestore || savedCard ||
      process.env.SKETCHBOOK_NATIVE_PROJECT !== '1' || process.env.SKETCHBOOK_RAM_TRIAL === '1' ||
      process.env.SKETCHBOOK_PATTERN_TRIAL === '1'))
    throw new Error('Gesture playback needs a fresh native save trial without a reload, pattern or RAM trial.');
  if (mode && resident && (!savedCard || process.env.SKETCHBOOK_NATIVE_PROJECT !== '1'))
    throw new Error('Project residency needs a native restore card and project load');
  const comboFile = (name:string) => path.join(path.dirname(suppliedImage!),name);
  const overlap = mode === 'overlap';
  const patternSteps = mode === 'step128' ? 128 : mode === 'step64' ? 64 : 16;
  let dkm: string;
  let plan: RuntimePlan;
  let card: string;
  let artifacts: string;
  const fixture = withReusablePatchedSession(
    {
      device: 'dt2', firmware: '1.17', dsp: 'sharc', startEmpty: true, runDir,
      snapshotDir: trialRestore && runDir ? path.join(runDir, 'restore-snapshots') : undefined,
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
        if (savedCard) {
          if (resident && !reopenResident) savedCard = residentCard(savedCard, path.join(artifacts, 'resident-card'), session.options.device);
          const base = pair ? residentPairCard(savedCard, path.join(artifacts, 'project-pair'), session.options.device, tail, fullPair ? 'pair' : overflow ? 'overflow' : undefined)
            : mixed ? residentStockCard(savedCard, path.join(artifacts, 'stock-project'), session.options.device)
            : full ? residentFullCard(savedCard, path.join(artifacts, 'full-project'), session.options.device)
            : path.resolve(savedCard);
          fs.accessSync(path.join(path.dirname(base), 'overlay.bin'), fs.constants.R_OK);
          card = linkCard(base, path.join(artifacts, 'input-card'), cardOverlay(base));
          return {cardImage: card, preparedImage: prepared.preparedImage, guard: {protect: [], allow_pc: []}, relaxedReady: true};
        }
        const extra = mode === "assignment" ? {modules:[
            {name: 'modules/capicola.dkm',file:comboFile('capicola.dkm')},
            {name: 'services/stretch-renderer.dks',file:comboFile('stretch-renderer.dks')},
            {name: 'ports/dt2-1.17.dkport',file:comboFile('dt2-1.17.dkport')},
          ],selection:[],drive:[]} : overlap ? overlapCard(artifacts) : {modules: [], selection: [], drive: []};
        const reference = path.join(artifacts, 'reference.wav');
        if (mode === 'assignment') fs.copyFileSync(process.env.QUALITY_WAV!, reference);
        const cardImage = await buildCard('dt2', {
          dir: session.runDir, syx: path.join(repoRoot(), 'firmware/Digitakt_II_OS1.17.syx'),
          systemPackage: false,
          modules: both ? [] : [
            {name: 'digikit/system.dksp', file: prepared.syx.replace(/\.syx$/, '.dksp')},
            {name: 'modules/sketchbook.dkm', file: dkm}, ...extra.modules,
          ], selection: both ? null : [...extra.selection, 'modules/sketchbook.dkm'], drive: mode === 'assignment' ? [{name: 'reference.wav', file: reference}] : extra.drive,
        });
        card = cardImage;
        return {cardImage, preparedImage: prepared.preparedImage, guard: {protect: [], allow_pc: []}, relaxedReady: true};
      },
      finishCase: async ({session}) => {
        record(artifacts, 'status-final', await session.status());
        record(artifacts, 'diagnostics-final', await session.client.call('diagnostics'));
      },
    }, 'Sketchbook recorder');
  const lights = process.env.SKETCHBOOK_PANEL_LIGHTS === '1';
  const scenario = firstBufferTrial ? 'compare the first BUF on a track and preview across BUF 2 selection and capture'
    : lights ? 'show SAMPLING and assignment feedback without taking RECORD'
    : recovery ? (recovery === 'link' ? 'retry a failed link without rewriting the take'
    : 'reopen the previous track after an interrupted link')
    : recallPair === 'guard-retry' ? 'keep a failed link in the original project and retry from Sketchbook'
    : recallPair === 'guard' ? 'keep the project list open until the replacement take is linked'
    : recallPair ? 'reopen the two-freeze card with T2 ' + recallPair + ' and verify T9 audio'
    : ownership ? 'retain the original sketch through native Save As, rename and clear'
    : machineChange ? 'carry the saved source through a machine change and return from another pattern'
    : resave ? 'save again after LOAD and paste a second time'
    : composition ? (savedCard ? 'recall both patterns after a cold boot with Sketchbook closed'
    : 'record, freeze, change machine, copy, edit only the copy and save the project')
    : rolling ? 'continuous playback through two saved handoffs, buffer replacement and native SRC reuse'
    : gestures ? 'SONG + TRIG and TRK + SONG keep separate takes as BUF 1 changes'
    : interrupt === 'resume' ? 'save in B immediately after interrupting a freeze in A'
    : interrupt ? 'native project switch while a new Freeze to Track file is being written'
    : tail ? 'native project B to A with a live stereo voice at LOAD confirmation'
    : overflow ? `reject ${residentLimit + 1} saved takes before allocation and load B without rebooting`
    : pair ? 'native project A to B to A with colliding take IDs and a closed panel'
    : reopenFull ? `reopen all ${residentLimit} takes after replacing one exclusive link`
    : full ? `restore ${residentLimit} takes, record one more and replace one exclusive link`
    : mixed ? 'stock slots keep their shared PCM while two MAIN recordings reuse fragmented private RAM'
    : reclaim ? 'a shared link survives while the final link releases its PCM after the last voice'
    : reload ? 'project reload with resident takes and a closed panel'
    : automatic ? 'automatic resident playback before opening Sketchbook' : 'one-shot recorder timing through the loaded tool';
  // Allow extra host time for the second save and exact-fit recording.
  // Firmware progress checks keep their own emulated deadlines.
  const repeat = reload || resave || (composition && !savedCard) || recallPair === 'guard-retry';
  const stages = pair ? 3 : repeat ? 2 : 1;
  const largeBank = (full || reopenFull || fullPair) && residentLimit > 64;
  const wallBudget = ownership ? 1_800_000 : stages * (largeBank ? 2 : 1) * 520_000;
  test(scenario, async () => {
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
    expect(modules.map(m=>m.name).sort()).toEqual(both ? ['machine-lab/capicola', 'machine-lab/sketchbook'] : ['machine-lab/sketchbook']);
    expect(sketchbook!.faults).toBe(0);
    // Finding 196 uses the same probe layout. Keep the exception scoped
    // to the exact single-file 0.6.0 control and the first-buffer replay.
    const previous = firstBufferTrial && plan.output?.syx_sha256 ===
      '16d0075bc18aa06564532ea630c5093818c93cb08a2cbdef8a01d9fb425fdf72';
    expect(sketchbook!.version).toBe(previous ? 0x600 : 0x700);
    const exportTrial = process.env.SKETCHBOOK_FREEZE_EXPORT_TRIAL === '1';
    if (trialRestore) {
      expect(sketchbook!.cf_size).toBe(Number(process.env.SKETCHBOOK_RESTORE_SIZE));
      expect(session.loadResult.cache_hit, 'fresh guest memory on each boot').not.toBe(true);
    } else expect(sketchbook!.cf_size).toBe(sketchbookBytes(dkm));
    if (overlap) expect(modules.map(module => module.name)).toEqual(expect.arrayContaining(['digikit/shot', 'test/track-select']));
    const live = planSymbol(plan, 'live_state');
    const descriptor = await word(session, planSymbol(plan, 'tool_view_client') + 4);
    const panel = await word(session, descriptor + 8);
    // Services affect arena placement. The actual UI descriptor and
    // state must both be within this boot's relocated Sketchbook image.
    for (const p of [descriptor,panel]) {
      expect(p).toBeGreaterThanOrEqual(sketchbook!.cf_base);
      expect(p).toBeLessThan(sketchbook!.cf_base+sketchbook!.cf_size);
    }
    const press = (key: string, held?: string) => tap(session, key, 0, held);
    const read = (addr: number) => word(session, addr);
    const phase = () => read(live + 12);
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
    let kit=await read(0x43165028);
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
    const listen=async(t:number,name:string)=>{
      if (composition) kit = await read(0x43165028);
      await start(name);
      await session.client.inputButton(session.key('TRIG '+t),true);
      await advance(session,21);
      const v=await Promise.all([0,1].map(async ch=>{
        const m=await dspBytes(session,0x2412cc+((t-1)*2+ch)*0x1d8,444);
        return {ptr:m.readUInt32LE(0),frames:m.readUInt32LE(392),flags:m.readUInt32LE(440),phase:m.readUInt32LE(436)};
      }));
      await advance(session,212);
      await session.client.inputButton(session.key('TRIG '+t),false);
      await advance(session,40);
      await stop();
      record(artifacts,name,{v,...await dump(t)});
      await press('STOP');await press('STOP');await advance(session,60);
      return v;
    };
    const beat=async(label:string)=>{
      const b=await read(planSymbol(plan,'dl_reply_extension')+4);
      const snapshot={label,engine:(await dsp(planSymbol(plan,'_dl_beat'),1))[0]!,
        voice:(await dsp(planSymbol(plan,'_dv_diag'),1))[0]!,
        cpu:((b>>>16)|(b<<16))>>>0, seq:await read(planSymbol(plan,'dl_reply_generation')),
        stopped:await read(planSymbol(plan,'DKRT_DSP_STOPPED'))};
      record(artifacts,label,snapshot);
      expect(snapshot.stopped).toBe(0);
      return snapshot;
    };
    const startBeat=await beat('at-start');
    const options = { session, plan, artifacts, card, live, panel, press, phase, slots, until, move, save, listen };
    const restore = trialRestore ? restoreTrial(options) : undefined;
    const direct=!restore && process.env.QUALITY_MODE==='stock';
    await press('SRC');
    if (restore && process.env.SKETCHBOOK_NATIVE_PROJECT === '1') {
      if (!savedCard && process.env.SKETCHBOOK_RAM_TRIAL === '1') await restore.beforeSaveAs();
      if (automatic) record(artifacts, 'resident-before-load', {
        epoch: await read(live), draws: await read(panel + 72), projectClears: await read(live + 44),
      });
      await nativeProject(runtime, artifacts, savedCard);
      await press('SRC');
    }
    if (firstBufferTrial) {
      const { firstBuffer } = await import('./first-buffer.ts');
      await firstBuffer(options);
      return;
    }
    if(!direct) {
      if (!automatic) await press('SONG');
      if (restore && savedCard) {
        if (composition) {
          if (recallPair === 'guard' || recallPair === 'guard-retry') {
            const { guardSave } = await import('./resident-interrupt.ts');
            await guardSave(options, runtime, recallPair === 'guard-retry');
          } else if (recallPair) {
            await reopenFreezePair(options, savedCard, recallPair === 'missing');
          } else if (ownership) {
            const { projectOwnership } = await import('./project-ownership.ts');
            await projectOwnership(options, runtime, savedCard);
          } else await reopenComposition(options, savedCard, resave ? runtime : undefined);
          await beat('after-composition');
          await session.expectNoFault('cold project playback');
          return;
        }
        if (resident) {
          if (recovery === 'reopen') {
            await waitForBank(options, 'before-retry', residentLimit);
            await reopenPreviousLink(options, savedCard);
          } else if (full) {
            await residentRecording(options, true);
          } else if (reclaim) {
            await residentReclaim(options, savedCard, off);
          } else if (reopenResident) {
            const loadAgain = reload ? (slot: 0 | 1, beforeLoad?: () => Promise<void>) => nativeProject(runtime, artifacts, savedCard, true,
              pair ? slot ? {slot, name: projectB.name, tag: 'to-b', beforeLoad} : {slot, tag: 'back-a', beforeLoad} : undefined) : undefined;
            await residentReopen(options, savedCard, {automatic, reload: loadAgain, pair, tail, full: reopenFull || fullPair, interrupt, overflow});
          } else {
            await residentSession(options);
            if (process.env.SKETCHBOOK_RESIDENT_WRITE === '1') await residentRecording(options);
          }
          await beat('after-resident');
          await session.expectNoFault('project resident playback');
          return;
        }
        await restore.reopen(path.resolve(savedCard));
        await beat('after-restore');
        await session.expectNoFault('reopened frozen playback');
        return;
      }
      if (restore) await restore.ready();
      if (lights) {
        await verifyPanelLights({session, artifacts, panel, live, press, move});
        const end = await beat('after-panel');
        expect(end.cpu).toBeGreaterThan(startBeat.cpu);
        await session.expectNoFault('Sketchbook panel feedback');
        return;
      }
      await move('ENC D',panel+88,1);
      await move('ENC F',panel+96,1);
      await press('SRC');
      if (rolling) {
        // Put the same native sample on every step of the scratch kit.
        // This is an audible clock independent of the recorder and its routes.
        await press('TRIG 1', 'TRK');
        await press('RECORD');
        await press('PLAY', 'FUNC');
        for (let i = 1; i <= 16; ++i) await press('TRIG ' + i);
        await press('RECORD');
        await press('SRC');
      }
      await start(rolling ? 'rolling' : 'MAIN');
      if (rolling) await press('PLAY');
      await press('SONG','FUNC');
      if (!rolling) await press('TRIG 1');
      await advance(session,235);
      if (!rolling) await stop();
      await until(async()=>await phase()===0,10,'published');
      const h=await dsp(planSymbol(plan,'_ex_live'),8);
      const gain=(await dspBytes(session,planSymbol(plan,'_dv_buf_planes'),12)).readFloatLE(8);
      record(artifacts,'capture',{h,gain,peak:await dsp(planSymbol(plan,'_sb_peak'),1),state:await dsp(planSymbol(plan,'_sb_state'),10)});
      expect(h[2]).toBeGreaterThan(10000);
      for(const ch of [0,1])await save('recorded'+ch,h[ch]!,h[2]!);
      await native(1);
    }
    const published=await beat('at-publish');
    const hdr=await dsp(planSymbol(plan,'_ex_live'),8);
    if (restore) {
      await restore.freeze(hdr);
      if (composition) await finishComposition(options, runtime);
      await beat('after-link');
      await session.expectNoFault('stored frozen placement');
      return;
    }
    const pattern=await read(0x4316501c);
    const readLink=async()=>({
      slot:await slots(9),bind:(await read(planSymbol(plan,'sb_kit')+16))>>>24,
      error:(await read(panel+76))|0,gate:(await read(pattern+0x6a5*8+0x481))>>>24
    });
    const srcTrial = process.env.SKETCHBOOK_SRC_TRIAL;
    if (srcTrial === '1' || srcTrial === 'lock') {
      const verify = srcTrial === 'lock' ? verifySourceLock : verifySourcePicker;
      await verify({session, artifacts, plan, slots, press, phase, until});
      await beat('after-picker');
      await session.expectNoFault('native BUF selection');
      return;
    }
    if (exportTrial) {
      const writer = planSymbol(plan, 'live_export');
      const rb = planSymbol(plan, 'live_readback');
      const snapshot = async (label: string) => {
        const words = (a: number, n: number) => Promise.all(Array.from({length:n}, (_,i) => read(a+i*4)));
        record(artifacts, label, {writer:await words(writer, 16), readback:await words(rb, 13),
          engine:await words(live, 14), panel:await words(panel, 20)});
      };
      const original = await read(live + 20);
      await press('SONG');
      await press('YES');
      await press('TRIG 9');
      expect(await readLink()).toMatchObject({slot: 0, bind: 1, error: 0});
      expect(await read(writer)).toBe(0);
      await press('YES', 'FUNC');
      await until(async () => (await phase()) === 0, 10, 'pin committed');
      expect(await read(writer)).toBe(0);
      await press('TRIG 2');
      await snapshot('placed');
      expect((await read(planSymbol(plan, 'sb_kit') + 9)) >>> 24).toBe(5);
      expect(await read(writer + 36)).toBeGreaterThan(0);
      await press('SONG', 'FUNC');
      await snapshot('replacing');
      expect(await phase()).toBe(2);
      try {
        await until(async () => (await phase()) === 0, 20, 'replacement published');
        await snapshot('replaced');
        expect(await read(live + 20)).not.toBe(original);
        expect(await read(live + 48)).toBe(original);
        await until(async () => (await read(writer + 36)) === 0, 40, 'save drained');
      } finally {
        await snapshot('finished');
      }
      expect((await read(writer + 16)) | 0).toBe(0);
      expect(await read(rb)).toBe(5);
      expect(await read(rb + 40)).toBe(0);
      expect(await slots(2)).toBe(0);
      expect(await slots(9)).toBe(0);
      await verifyFrozenFile(session, card, artifacts, hdr[7]!, hdr[2]!, undefined, undefined, hdr[0] === hdr[1] ? 1 : 2);
      await beat('after-save');
      await session.expectNoFault('frozen read during capture');
      return;
    }
    const trial=process.env.FIRST_TRIAL;
    if(trial==='stopped'){ await press('STOP');await press('STOP'); }
    await press('SONG');await press('YES');await press('TRIG 9');
    const atAssign=await readLink();
    await press('SRC');
    const series: {valid:boolean; label:string; before:unknown; ptr:number; frames:number; flags:number; after:unknown}[]=[];
    const probe=async(label:string)=>{
      const before=await readLink();
      await session.client.inputButton(session.key('TRIG 9'),true);
      await advance(session,21);
      const m=await dspBytes(session,0x2412cc+16*0x1d8,444);
      const ptr=m.readUInt32LE(0), frames=m.readUInt32LE(392);
      await session.client.inputButton(session.key('TRIG 9'),false);
      await advance(session,29);
      series.push({label,before,ptr,frames,flags:m.readUInt32LE(440),valid:ptr===hdr[0]&&frames===hdr[2],after:await readLink()});
      record(artifacts,'first',{trial,hdr,atAssign,series});
    };
    if(trial==='pause') await advance(session,325);
    await start('first-solo');
    await probe('first');
    await advance(session,105);
    await stop();
    await probe('second');
    await advance(session,275);
    await probe('third');
    await press('STOP'); await press('STOP');
    await probe('post stop');
    const lastBeat=await beat('after-triggers');
    const body=fs.readFileSync(path.join(artifacts,'first-solo.wav')).subarray(44);
    const maxima=[0,1].map(c=>{let m=0;for(let i=4*c;i<body.length;i+=8)m=Math.max(m,Math.abs(body.readFloatLE(i)));return m;});
    record(artifacts,'stereo',{maxima});
    expect(Math.min(...maxima)).toBeGreaterThan(0.0001);
    for(const key of ['engine','cpu','voice','seq'] as const){
      expect(published[key],key).toBeGreaterThan(startBeat[key]);
      expect(lastBeat[key],key).toBeGreaterThan(published[key]);
    }
    await session.expectNoFault('solo first hit');
    // A stale slot can also make sound. Check voice address and length on every hit.
    expect(atAssign).toMatchObject({slot:0,bind:1,error:0});
    expect(series.map(hit => hit.valid)).toEqual([true,true,true,true]);
    // Verify the guest UI with an empty frozen row, then a linked pin.
    // The RAM list must keep a live link separate from the same audio frozen on T2.
    await press('SONG');
    await press('DOWN');
    await advance(session, 100);
    expect(await read(panel)).toBe(1);
    await shot(session, artifacts, 'ram-live');
    await press('NO');
    await press('YES', 'FUNC');
    await until(async () => (await phase()) === 0, 10, 'pin published');
    await press('TRIG 2');
    await press('DOWN');
    await advance(session, 100);
    expect(await read(panel)).toBe(1);
    await shot(session, artifacts, 'ram-frozen');
    expect(await readLink()).toMatchObject({slot: 0, bind: 1, error: 0});
    expect((await read(planSymbol(plan, 'sb_kit') + 9)) >>> 24).toBe(5);
    await session.expectNoFault('live and frozen rows');
  }, wallBudget);
});
const { SKETCHBOOK_TIMING: mode, SKETCHBOOK_RUN: runDir, SKETCHBOOK_DKM: dkm } = process.env;
const image = process.env.SKETCHBOOK_TEST_IMAGE ?? (mode === 'readback' ? process.env.SKETCHBOOK_READBACK_IMAGE : undefined);

recorderTiming({ id: 'machine-lab/sketchbook', file: () => dkm! }, runDir && dkm ? mode : undefined, runDir, image);
