import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { repoRoot, stockImage } from '@digi/test-support';
import type { RuntimePlan } from '@digi/regression/runtime/runtime-plan.ts';
import { expect, test } from 'vitest';
import { PACKET, POOL, ROW_BYTES, ROW_COUNTER, ROWS } from './overbridge-packets.ts';

const image = process.env.CORE_AUDIO_IMAGE;
const serial = 0x47200000;
const reply = 0x47300000;

// Call the OS 1.17 EP3 producer in the native ColdFire emulator with distinct PCM in
// every serial and DSP input row. A 32-row DSP block followed by three more rows
// completes the fifth packet and exercises a packet split across two DSP blocks.
test.skipIf(!image)('Overbridge preserves nonzero PCM across a DSP block boundary on stock and patched OS 1.17', () => {
  const candidate = path.resolve(repoRoot(), image!);
  const stock = stockImage('dt2');
  const hash = (file: string) => createHash('sha256').update(fs.readFileSync(file)).digest('hex');
  const plan: RuntimePlan = JSON.parse(fs.readFileSync(candidate.replace(/\.syx$/, '.plan.json'), 'utf8'));
  expect(plan.base).toMatchObject({ device: 'dt2', version: '1.17', syx_sha256: hash(stock) });
  expect(hash(candidate)).toBe(plan.output?.syx_sha256);

  const packets = 5;
  const rows = packets * ROWS;
  const serialInput = Buffer.alloc(rows * 64);
  const dspInput = Buffer.alloc(rows * 84);
  const expected = [];
  for (let row = 0; row < rows; row++) {
    const cf = serialInput.subarray(row * 64, (row + 1) * 64);
    const dsp = dspInput.subarray(row * 84, (row + 1) * 84);
    for (let i = 0; i < cf.length; i++) cf[i] = (row * 127 + i * 11 + 0x12) & 0xff;
    for (let i = 0; i < dsp.length; i++) dsp[i] = (row * 31 + i * 89 + 0x34) & 0xff;
    for (let channel = 0; channel < 4; channel++) {
      const magnitude = 256 + (channel + 1) * 0x4567 + row * 0x71;
      dsp.writeIntBE((row + channel) % 2 ? -magnitude : magnitude, 66 + 3 * channel, 3);
    }
    expected.push(Buffer.concat([cf.subarray(0, 56), dsp]));
  }

  const pokes = [
    { addr: serial, hex: serialInput.toString('hex') },
    { addr: reply, hex: dspInput.toString('hex') },
  ];
  // Enable each streaming direction and reset the startup correction, ring and row counters.
  for (const addr of [0x4031b29c, 0x4031b298]) pokes.push({ addr, hex: '00000001' });
  for (const addr of [0x4031b25c, 0x4031b278, 0x4031b284, 0x4031b024, 0x4031b038, ROW_COUNTER])
    pokes.push({ addr, hex: '00000000' });
  const reads = Array.from({ length: packets }, (_, i) => ({ addr: POOL + i * PACKET, len: PACKET }));
  const calls = [
    { pc: 0x40003118, args: [serial, reply, 0, 32], max: 300_000 },
    { pc: 0x40003118, args: [serial + 32 * 64, reply + 32 * 84, 0, rows - 32], max: 300_000, reads },
  ];
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'overbridge-pcm-'));
  try {
    const request = path.join(directory, 'calls.json');
    fs.writeFileSync(request, JSON.stringify({ pokes, calls }));
    for (const file of [stock, candidate]) {
      const args = [
        'run',
        '--locked',
        '--release',
        '--quiet',
        '-p',
        'elektron-native-boot',
        '--example',
        'cf_call',
        '--',
        file,
        request,
      ];
      if (file === candidate) args.push('--base-sha', plan.base.syx_sha256);
      const output = execFileSync('cargo', args, { cwd: repoRoot(), encoding: 'utf8', timeout: 600_000 });
      const results = output
        .trim()
        .split('\n')
        .map((line) => JSON.parse(line) as { ok: boolean; reads: string[] });
      expect(
        results.map((r) => r.ok),
        file,
      ).toEqual([true, true]);
      const received = results[1]!.reads;
      expect(received).toHaveLength(packets);
      for (const [i, hex] of received.entries()) {
        const packet = Buffer.from(hex, 'hex');
        expect(packet[0]).toBe(ROWS);
        expect(packet.readUInt16BE(2)).toBe((i + 1) * ROWS);
        for (let j = 0; j < ROWS; j++) {
          const start = 32 + j * ROW_BYTES;
          expect(packet.subarray(start, start + ROW_BYTES), `${file} row ${i * ROWS + j}`).toEqual(
            expected[i * ROWS + j],
          );
        }
      }
    }
  } finally {
    fs.rmSync(directory, { recursive: true, force: true });
  }
});
