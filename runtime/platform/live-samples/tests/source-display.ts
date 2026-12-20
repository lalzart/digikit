import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import { oledPixel } from '../../../../packages/workbench-core/src/oled-frame.ts';

export function expectSampleOne(artifacts: string, tag: string) {
  const frame = fs.readFileSync(path.join(artifacts, tag + '.oled'));
  assert.equal(frame.length, 1024);
  assert.ok(!oledPixel(frame, 47, 23) && oledPixel(frame, 47, 30), tag + ' must highlight 001');
}

// Check both stereo voices, since either sample could make an audible hit.
export function verifyLockPlayback(artifacts: string) {
  const read = (name: string) => JSON.parse(fs.readFileSync(path.join(artifacts, name + '.json'), 'utf8'));
  const { live, stock } = read('references');
  const sample = [0x8422b9c8 + stock[0], 0x8422b9c8 + stock[1], stock[2] / 2];
  assert.notEqual(live[2], sample[2]);
  for (const tag of ['choice', 'reopened']) expectSampleOne(artifacts, tag);
  for (const tag of ['baseline', 'step-one', 'step-one-later', 'step-three']) {
    const expected = tag.startsWith('step-one') ? sample : live;
    const voices = read(tag);
    for (const ch of [0, 1]) {
      assert.equal(voices[ch].flags & 1, 1, tag + ' active');
      assert.equal(voices[ch].ptr, expected[ch], tag + ' channel ' + ch);
      assert.equal(voices[ch].frames, expected[2], tag + ' length');
    }
  }
  assert.deepEqual(read('restored-track'), { slot: 0, bind: 1 });
}

// Read just the relevant OS 1.17 glyphs. A transient message, the track name,
// the waveform and the transport clock are independent of the assignment.
function oledMatch(artifacts: string) {
  return (tag: string, x: number, y: number, rows: string[]) => {
    const frame = fs.readFileSync(path.join(artifacts, tag + '.oled'));
    assert.equal(frame.length, 1024);
    const pixels = rows.map((row, j) =>
      Array.from(row, (_, i) => (oledPixel(frame, x + i, y + j) ? '#' : '.')).join(''),
    );
    assert.deepEqual(pixels, rows, tag + ' OLED');
  };
}

const live = [
  '##..#.#.###..#.',
  '#.#.#.#.#...##.',
  '##..#.#.###..#.',
  '#.#.#.#.#....#.',
  '##..###.#...###',
];
const frozen = ['###..#.', '#...##.', '###..#.', '#....#.', '#...###'];
const project = ['###..#.', '#...##.', '###..#.', '..#..#.', '###.###'];
// BUF is inverted, A is plain. The old strip incorrectly selected A.
const bankStrip = [
  '#############......',
  '#..##.#.#...#..###.',
  '#.#.#.#.#.###..#.#.',
  '#..##.#.#...#..###.',
  '#.#.#.#.#.###..#.#.',
  '#..##...#.###..#.#.',
  '#############......',
];

export function verifyMachineTile(artifacts: string, tag: string, binding: number) {
  assert.ok([1, 5, 21].includes(binding), tag + ' expected BUF1, F1 or S1');
  const label = binding === 1 ? live : binding === 21 ? project : frozen;
  oledMatch(artifacts)(tag, binding === 1 ? 104 : 108, 19, label);
}

export function verifyMachineDisplay(artifacts: string, machine: string, binding: number) {
  const match = oledMatch(artifacts);
  const saved = binding === 21;
  const liveChoice = binding === 1;
  for (const page of ['-bank', '-current']) match(machine + page, 47, 12, bankStrip);
  verifyMachineTile(artifacts, machine + '-tile', binding);
  // The first frozen or saved take follows the four live buffers.
  const x = liveChoice ? 93 : saved ? 111 : 86;
  const y = liveChoice ? 25 : 53;
  match(machine + '-current', x, y, ['.#.', '#.#', '.#.']);
}

export function verifySourceDisplay(artifacts: string, saved: boolean) {
  const match = oledMatch(artifacts);
  const tileY = saved ? 19 : 15;
  const off = [
    '#...##.###.###.###.',
    '#.#.##.#.#.#...#...',
    '#...##.#.#.###.###.',
    '#.#.##.#.#.#...#...',
    '#.#.##.###.#...#...',
  ];
  match(saved ? 'src-before' : 'cancel-buf', 47, 12, bankStrip);
  match(saved ? 'src-live-tile' : 'before', 104, tileY, live);
  if (saved) match('quick-freeze', 108, tileY, frozen);
  match(saved ? 'src-saved-tile' : 'kept', 108, tileY, saved ? project : frozen);
  match('src-bank-h', 110, 12, ['#####', '#.#.#', '#.#.#', '#...#', '#.#.#', '#.#.#', '#####']);
  match('src-step-picker', 61, 12, ['#####', '#...#', '#.#.#', '#...#', '#.#.#', '#.#.#', '#####']);
  for (const tag of ['src-default', 'src-return', 'src-after-step'])
    match(tag, 108, tileY, saved ? project : frozen);
  match('src-off', 102, tileY, off);
}
