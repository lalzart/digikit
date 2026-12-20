import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileHashHex } from '@digi/dk-session';
import { overlayArgs, plusdriveBinary } from '@digi/regression/runtime/card-store.ts';
import { residentLimit } from './sketchbook-layout.ts';

// The expanded fixture reaches the old recording limit before capture.
// The final 15 come from H16 so missing the last map cannot pass the test.
export const preloadCount = residentLimit > 32 ? 32 : 17;

// A01, A02, consecutive sets of 16 through A08, and the last 15 in H16.
export const fullMapCount = residentLimit / 16 + 1;
const hex = (n: number, width: number) => n.toString(16).toUpperCase().padStart(width, '0');

// OS 1.17 project v5, pattern v4 and kit v4 (findings 02 and 121).
// Copy the native blank H15 template to avoid inheriting locks or trigs.
function patterns(data: Buffer) {
  assert.equal(data.readUInt32BE(0), 0xbeefbace);
  assert.equal(data.readUInt32BE(4), 5);
  for (const i of [0, 1]) {
    const pattern = 0x200 + i * 0x15c00;
    const kit = 0xae0200 + i * 0x5800;
    for (const [base, stride] of [
      [pattern, 0x15c00],
      [kit, 0x5800],
    ] as const) {
      const from = base + (126 - i) * stride;
      data.copy(data, base, from, from + stride);
    }
    const meta = pattern + 0x15aa4;
    assert.equal(data.readUInt32BE(meta + 16), 0x3840); // 120 BPM.
    assert.equal(data[meta + 28], 126);
    data.fill(0, meta, meta + 16).write(`RESIDENT ${i + 1}`, meta);
    data.writeUInt16BE(4, meta + 20);
    data[meta + 28] = i;
    for (let t = 0; t < 16; t++) {
      const sound = kit + 0x3c + t * 0x455;
      assert.equal(data.readUInt32BE(sound), 0xbeefbace);
      data.writeUInt16BE(0, sound + 0x64); // Sample OFF.
      data[sound + 0xd2] = 0; // ONESHOT.
      const tr = pattern + 4 + t * 0x4a0;
      for (let j = 0; j < 256; j += 4) assert.equal(data.readUInt32BE(tr + j), 0x10);
      data[tr + 0x48d] = 4;
      if (t < 14) continue;
      data[tr + 0x482] = 127; // INF gate.
      const at = tr + 2 * (t === 15 ? 0 : 3); // T16 downbeat, T15 last step.
      data.writeUInt16BE(data.readUInt16BE(at) | 0x381, at);
    }
  }
}

// The last-step T15 tone overlaps the next downbeat. T16 has a different
// stereo signature on each pattern. Even the short silent-track files are unique.
export function residentTone(id: number) {
  const [left, right, frames, volume]: [number, number, number, number] =
    id === 15
      ? [1875, 2250, 12288, 0.01]
      : id === 16
        ? [375, 562.5, 9600, 0.025]
        : id === 17
          ? [937.5, 1312.5, 9600, 0.025]
          : [120 + 20 * id, 300 + 30 * id, 512, 0.001];
  return stereoTone(left, right, frames, volume);
}

function stereoTone(left: number, right: number, frames: number, volume: number) {
  const wav = Buffer.alloc(80 + 4 * frames);
  wav.writeUInt32BE(0x10000, 0);
  wav.writeUInt32BE(frames * 4, 4);
  wav.writeUInt32BE(48000, 8);
  wav[20] = 127;
  for (let f = 0; f < frames; f++) {
    const gain = 32767 * volume * Math.min(1, f / 16, (frames - f - 1) / Math.min(720, frames / 4));
    const pcm = (hz: number) => Math.round(gain * Math.sin((Math.PI * 2 * f * hz) / 48000));
    wav.writeInt16BE(pcm(left), 64 + 4 * f);
    wav.writeInt16BE(pcm(right), 66 + 4 * f);
  }
  return { wav, frames };
}

/** Export to a new tree. No guest RAM or input card edits. */
function nativeSeed(original: string, dest: string, device: string) {
  const base = path.resolve(original);
  const root = path.resolve(dest);
  const seed = path.join(root, 'seed');
  const card = path.join(root, 'card', 'card.img');
  fs.mkdirSync(root, { recursive: true });
  fs.mkdirSync(path.dirname(card));
  assert(!fs.existsSync(seed));
  const binary = plusdriveBinary();
  const run = (...args: string[]) => execFileSync(binary, args, { cwd: root, timeout: 60000 });
  const source = [base, ...overlayArgs(base), '--device', device];
  run('export', ...source, '-o', seed, '--with-working-project');
  const active = path.resolve(path.dirname(base), '..', 'native-active.json');
  const state = JSON.parse(fs.readFileSync(active, 'utf8'));
  assert.equal(state.slot, 0);
  assert.equal(state.index, 0);
  fs.copyFileSync(active, path.join(root, 'native-active.json'), fs.constants.COPYFILE_EXCL);
  const store = path.join(seed, 'digikit');
  for (const name of [
    'digikit/system.dksp',
    'modules/sketchbook.dkm',
    'modules/capicola.dkm',
    'services/stretch-renderer.dks',
    `ports/${device}-1.17.dkport`,
  ]) {
    const file = path.join(store, name);
    fs.mkdirSync(path.dirname(file), { recursive: true });
    fs.writeFileSync(file, run('store', 'ls', ...source, '--cat', name));
  }

  const saved = path.join(seed, '.mmcfs/projects/0000.bin');
  const data = fs.readFileSync(saved);
  const name = data.subarray(8, 24);
  const stamp = data.readUInt32BE(24);
  assert.equal(name.toString('ascii').split('\0')[0], state.name);
  return { seed, card, run, source, store, saved, data, name, stamp, state };
}

/** Build an isolated emulator card from a fresh native SAVE PROJECT AS +
 * freeze fixture. Reuse the save's real project identity and installed store. */
export function residentCard(original: string, dest: string, device: string): string {
  const { seed, card, run, store, saved, data, name, stamp, state } = nativeSeed(original, dest, device);
  assert.equal(stamp, state.stamp);
  assert(stamp && state.name);
  patterns(data);
  fs.writeFileSync(saved, data);
  const boot = path.join(seed, '.mmcfs/boot/050000.bin');
  if (fs.existsSync(boot)) {
    const working = fs.readFileSync(boot);
    if (working.subarray(8, 28).equals(data.subarray(8, 28))) {
      patterns(working);
      fs.writeFileSync(boot, working);
    }
  }
  fs.mkdirSync(path.join(seed, 'Sketchbook'), { recursive: true });
  fs.mkdirSync(path.join(store, 'sketchbook/links'), { recursive: true });

  // Match freeze-save.c: sanitize only the first twelve bytes. The link
  // filename below uses the full 16 bytes, including spaces and padding.
  const prefix =
    name
      .subarray(0, 12)
      .toString('latin1')
      .split('\0')[0]!
      .replace(/[^a-zA-Z0-9_]/g, '')
      .toUpperCase() || 'P';
  const expected: string[] = [];
  const rows = Array.from({ length: preloadCount }, (_, i) => {
    const id = i + 1;
    const origin = id > 17 ? 127 : Number(id === 17);
    const { wav, frames } = residentTone(id);
    const pattern = origin === 127 ? 'H16' : `A0${origin + 1}`;
    const file = `Sketchbook/${prefix}-${pattern}-BUF1-${hex(id, 8)}`;
    const digest = fileHashHex(wav).slice(0, 8);
    fs.writeFileSync(path.join(seed, file), wav);
    expected.push(`${file}\t${wav.length}\t${digest}`);
    const row = Buffer.alloc(28);
    row.writeUInt32BE(id, 0);
    row.writeUInt32BE(frames, 4);
    row.writeUInt32BE(parseInt(digest, 16), 8);
    row[12] = origin;
    row.write(prefix, 14);
    return row;
  });
  for (const i of preloadCount === 32 ? [0, 1, 127] : [0, 1]) {
    const kit = 0x101 + i;
    const page = Buffer.alloc(512);
    page.write('SBL2');
    [stamp, kit, i, i === 127 ? 32 : 16 + i, 2].forEach((word, n) => page.writeUInt32BE(word, 4 + 4 * n));
    name.copy(page, 24);
    for (let t = 0; t < (i === 127 ? 15 : 16); t++) {
      const index = i === 127 ? 17 + t : t === 15 ? t + i : t;
      rows[index]!.copy(page, 64 + 28 * t);
    }
    const file = `${hex(stamp, 8)}-${hex(kit, 8)}-${hex(i, 2)}-${name.toString('hex').toUpperCase()}.sbl`;
    fs.writeFileSync(path.join(store, 'sketchbook/links', file), page);
  }
  run('build', seed, '-o', card, '--device', device, '--no-project');
  fs.writeFileSync(path.join(path.dirname(card), 'overlay.bin'), '');
  const listing = new Set(run('fs', 'ls', card).toString().split('\n'));
  for (const entry of expected) assert(listing.has(entry), `missing native sample or hash mismatch: ${entry}`);
  return card;
}

// A native 4-second stereo sample, shared by stock slots 1 and 2.
// Build only in the disposable export. The source card is mounted read-only.
export const stockTone = () => stereoTone(440, 660, 192000, 0.1);
export function residentStockCard(original: string, dest: string, device: string) {
  const { seed, card, run, source, store, saved, data, name, stamp } = nativeSeed(original, dest, device);
  assert.equal(data.readUInt32BE(0), 0xbeefbace);
  assert.equal(data.readUInt32BE(4), 5);
  for (const p of [0, 1, 127]) {
    const key = `sketchbook/links/${hex(stamp, 8)}-${hex(0x101 + p, 8)}-${hex(p, 2)}-${name.toString('hex').toUpperCase()}.sbl`;
    fs.writeFileSync(path.join(store, key), run('store', 'ls', ...source, '--cat', key));
  }
  // OS 1.17 project v5. The original single-sample fixture repeats
  // its file key in 297 slots. The seed's new Sketchbook/ directory
  // moves the rebuilt root reference from file ID 3 to 4.
  const table = 0xdc86fb;
  const slot = (n: number) => data.subarray(table + n * 16, table + n * 16 + 16);
  const blank = Buffer.from('ffffffff000000000000000000000000', 'hex');
  const old = Buffer.from(slot(1));
  assert(slot(0).equals(blank) && slot(1023).equals(blank));
  assert.equal(old.readUInt32BE(0), 3);
  const file = path.join(seed, 'reference');
  const originalTone = fs.readFileSync(file);
  assert.equal(originalTone.length, old.readUInt32BE(8));
  assert.equal(parseInt(fileHashHex(originalTone).slice(0, 8), 16), old.readUInt32BE(4));
  for (let n = 1; n < 1024; n++) {
    assert(slot(n).equals(old) || slot(n).equals(blank));
    blank.copy(slot(n));
  }
  const { wav } = stockTone();
  const digest = fileHashHex(wav).slice(0, 8);
  fs.writeFileSync(file, wav);
  for (const n of [1, 2]) [4, parseInt(digest, 16), wav.length, 4].forEach((v, i) => slot(n).writeUInt32BE(v, i * 4));
  fs.writeFileSync(saved, data);
  run('build', seed, '-o', card, '--device', device, '--no-project');
  fs.writeFileSync(path.join(path.dirname(card), 'overlay.bin'), '');
  assert(run('ls', card).toString().split('\n').includes(`4\treference\t0\t${wav.length}`));
  assert(run('fs', 'ls', card).toString().split('\n').includes(`reference\t${wav.length}\t${digest}`));
  return card;
}

export const projectB = {
  name: 'SILVER REED',
  t2: (id: number) => 'Sketchbook/SILVERREED-A01-BUF1-' + hex(id, 8),
  h16: 'Sketchbook/SILVERREED-H16-BUF1-00000020',
  recording: (tail = false) => stereoTone(750, 1125, tail ? 96000 : 24000, 0.025),
};

// The projects share the new audio but own separate saved track maps.
function fillBank(seed: string, store: string, stamp: number, owners: Buffer[], overflow = false) {
  assert(residentLimit >= 48 && residentLimit % 16 === 0);
  for (let pattern = 2; pattern < residentLimit / 16; pattern++) {
    const page = Buffer.alloc(512);
    page.write('SBL2');
    const high = (pattern + 1) * 16;
    [stamp, 0x101 + pattern, pattern, high, 2].forEach((word, n) => page.writeUInt32BE(word, 4 + n * 4));
    // A03 normally has one free track. Fill it to make H16's last
    // reference exceed the directory by exactly one during discovery.
    const first = Math.max(overflow ? 33 : 34, pattern * 16 + 1);
    for (let id = first; id <= high; id++) {
      const { wav, frames } = residentTone(id);
      const file = `Sketchbook/FULL-A0${pattern + 1}-BUF1-${hex(id, 8)}`;
      fs.writeFileSync(path.join(seed, file), wav, { flag: 'wx' });
      const offset = 64 + 28 * (id - first);
      page.writeUInt32BE(id, offset);
      page.writeUInt32BE(frames, offset + 4);
      page.writeUInt32BE(parseInt(fileHashHex(wav).slice(0, 8), 16), offset + 8);
      page[offset + 12] = pattern;
      page.write('FULL', offset + 14);
    }
    for (const [slot, owner] of owners.entries()) {
      const kit = (slot + 1) * 256 + pattern + 1;
      page.writeUInt32BE(kit, 8);
      owner.copy(page, 24);
      const key = `${hex(stamp, 8)}-${hex(kit, 8)}-${hex(pattern, 2)}-${owner.toString('hex').toUpperCase()}.sbl`;
      fs.writeFileSync(path.join(store, 'sketchbook/links', key), page, { flag: 'wx' });
    }
  }
}

/** Fill A03 through A08 as needed from the cold 33-take save. The
 * final source is still the last link in H16. Keep the original audio and
 * the native project identity intact. */
export function residentFullCard(original: string, dest: string, device: string): string {
  const { seed, card, run, source, store, name, stamp } = nativeSeed(original, dest, device);
  const key = (p: number) =>
    `sketchbook/links/${hex(stamp, 8)}-${hex(0x101 + p, 8)}-${hex(p, 2)}-${name.toString('hex').toUpperCase()}.sbl`;
  for (const p of [0, 1, 127]) {
    const page = run('store', 'ls', ...source, '--cat', key(p));
    assert.equal(page.length, 512);
    assert.equal(page.readUInt32BE(12), p);
    fs.writeFileSync(path.join(store, key(p)), page);
  }
  fillBank(seed, store, stamp, [name]);
  run('build', seed, '-o', card, '--device', device, '--no-project');
  fs.writeFileSync(path.join(path.dirname(card), 'overlay.bin'), '');
  return card;
}

/** Seed slot 002 from the native slot 001. Keep the saved stamp, file IDs,
 * lengths and 31 shared sources identical. Only A01 T2 and H16 T15 have
 * different audio, forcing verification beyond a matching ID or pointer.
 * The opt-in tail case lengthens only B’s T2 to cover menu navigation. */
export function residentPairCard(
  original: string,
  dest: string,
  device: string,
  tail = false,
  bank?: 'pair' | 'overflow',
): string {
  const { seed, card, run, source, store, saved, data, name, stamp } = nativeSeed(original, dest, device);
  const other = Buffer.alloc(16);
  other.write(projectB.name);
  assert(!name.equals(other));
  if (bank === 'pair') fillBank(seed, store, stamp, [name, other]);
  if (bank === 'overflow') fillBank(seed, store, stamp, [name], true);
  const project = Buffer.from(data);
  other.copy(project, 8);
  fs.writeFileSync(path.join(path.dirname(saved), '0001.bin'), project, { flag: 'wx' });
  const expected: string[] = [];
  for (const p of [0, 1, 127]) {
    const key = (slot: number, owner: Buffer) =>
      `sketchbook/links/${hex(stamp, 8)}-${hex((slot + 1) * 256 + p + 1, 8)}-${hex(p, 2)}-${owner.toString('hex').toUpperCase()}.sbl`;
    // A native export can omit unchanged map sectors. Read all three
    // through the saved overlay and explicitly preserve the originals.
    const page = run('store', 'ls', ...source, '--cat', key(0, name));
    assert.equal(page.length, 512);
    assert.equal(page.toString('ascii', 0, 4), 'SBL2');
    assert.equal(page.readUInt32BE(8), 0x101 + p);
    assert(page.subarray(24, 40).equals(name));
    fs.writeFileSync(path.join(store, key(0, name)), page);
    page.writeUInt32BE(0x201 + p, 8);
    other.copy(page, 24);
    if (p !== 1) {
      const row = 64 + 28 * (p === 0 ? 1 : 14);
      const id = page.readUInt32BE(row);
      const file = p === 0 ? projectB.t2(id) : projectB.h16;
      const { wav, frames } = p === 0 ? projectB.recording(tail) : residentTone(33);
      // Preserve both legacy per-pattern IDs and new project-wide IDs.
      assert(p === 0 ? id === 17 || id === 33 : id === 32);
      assert.equal(page.readUInt32BE(row + 4), p === 0 ? 24000 : frames);
      page.writeUInt32BE(frames, row + 4);
      const digest = fileHashHex(wav).slice(0, 8);
      assert.notEqual(page.readUInt32BE(row + 8), parseInt(digest, 16));
      page.writeUInt32BE(parseInt(digest, 16), row + 8);
      page.fill(0, row + 14, row + 28).write('SILVERREED', row + 14);
      fs.writeFileSync(path.join(seed, file), wav, { flag: 'wx' });
      expected.push(`${file}\t${wav.length}\t${digest}`);
    }
    fs.writeFileSync(path.join(store, key(1, other)), page, { flag: 'wx' });
  }
  run('build', seed, '-o', card, '--device', device, '--no-project');
  fs.writeFileSync(path.join(path.dirname(card), 'overlay.bin'), '');
  const listing = new Set(run('fs', 'ls', card).toString().split('\n'));
  for (const entry of expected) assert(listing.has(entry), `missing project B audio: ${entry}`);
  return card;
}
