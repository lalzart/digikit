// Feed native SAMP words from the host-built frame producer to SHARC
// private lookup. Transport and the stock caller are modeled here. Descriptor
// contents are preseeded, so this does not exercise PCM transfer or RESTORE.
import { execFileSync } from 'node:child_process';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { expect, test } from 'vitest';
import { CODE_BASE, RawRig, ROOT } from '@digi/sharc-rig-kit';
import { dspSource } from './dsp-source.ts';

const stop = 0xb9f100;
const ext = {
  _lv_request_tag: 0x200a5000,
  _lv_pool_window: 0x8422b9c8,
  _dv_buf_planes: 0x200a7000,
  _dv_buf_active: 0x200a7800,
  _dv_buf_trim: 0x200a7840,
  _sb_master_buf: 0x200a7900,
  _dv_owner: 0x200b0000,
  _lv_block_next: stop,
  _lv_event_next: stop + 2,
  _lv_event_rearm: stop + 4,
  _lv_rb_latch: stop + 8,
  _sb_converter: stop + 10,
  _ex_default: stop + 12,
  _ex_copy: stop + 14,
};
const stub = `
.SECTION/PM seg_pmco;
.GLOBAL _lv_rb_emit;
_lv_rb_emit:
    I12=DM(M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
`;

function projectFrames(defs: string[]) {
  const dir = mkdtempSync(path.join(tmpdir(), 'sb-routes-'));
  const exe = path.join(dir, 'frames');
  try {
    execFileSync(
      process.env.CC ?? 'cc',
      [
        '-std=c11',
        '-Wall',
        '-Wextra',
        '-Werror',
        ...defs.map((name) => `-D${name}=1`),
        '-Isdk/include',
        '-Iruntime/core/include',
        '-Iports/bindings/include',
        'runtime/platform/live-samples/tests/resident-routes-host.c',
        '-o',
        exe,
      ],
      { cwd: ROOT, timeout: 25_000 },
    );
    return execFileSync(exe, ['wire'], { encoding: 'utf8', timeout: 10_000 })
      .trim()
      .split('\n')
      .map((line) => Buffer.from(line, 'hex'));
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
}

test.each([128, 1024])('128 kits reach all %i restored rows after F16 and hide unpublished descriptors', async (saved) => {
  const defs = ['SB_PROJECT_CAPACITY', saved === 128 ? 'SB_PROJECT_128_TAKES' : 'SB_PROJECT_WIDE_ROUTES'];
  const frames = projectFrames(defs);
  const text = dspSource('hooks.s', ['SB_PROJECT_RESIDENCY', ...defs]);
  const rig = await RawRig.open({
    objects: [
      { text, base: CODE_BASE },
      { text: stub, base: stop + 64 },
    ],
    externs: ext,
    dataBase: 0x20080000,
    returnSw: stop,
    breaks: [ext._ex_copy, ext._ex_default],
  });
  try {
    const row = (i: number) => rig.data._sb_pins + (i - 1) * 32;
    const live = (i: number) => rig.data._ex_live + (i - 1) * 32;
    const header = (id: number) => {
      const left = id * 8192 + 32;
      return [ext._lv_pool_window + left, ext._lv_pool_window + left + 4096, 1535, 48000, 1, left, left + 4096, id];
    };
    const put = (p: number, words: number[]) => words.forEach((w, k) => rig.poke(p / 4 + k, w));
    const check = async (code: number, ptr?: number, token?: number) => {
      const r = await rig.call(
        '_ex_private',
        { R4: code, M5: 0 },
        { maxSteps: 32, readRegs: ['I4'], reads: ptr ? [[ptr / 4, 8]] : [] },
      );
      expect(r.final_pc).toBe(ptr ? ext._ex_copy : ext._ex_default);
      if (ptr) {
        expect(r.regs.I4).toBe(ptr);
        expect(r.reads[0]).toEqual(header(token!));
      }
    };
    for (let i = 1; i <= 4; i++) put(live(i), header(saved + i));
    for (let i = 1; i <= 16; i++) put(row(i), header(saved + 4 + i));
    for (let i = 1; i <= saved; i++) put(row(16 + i), header(i));
    for (let i = 1; i <= 4; i++) await check(0x400 + i, live(i), saved + i);
    for (let i = 1; i <= 16; i++) await check(0x404 + i, row(i), saved + 4 + i);
    expect(frames).toHaveLength(128);
    expect(new Set(frames.map((frame) => frame[0])).size).toBe(128);
    for (const frame of frames) {
      expect(frame).toHaveLength(1 + 0x802);
      const pattern = frame[0]!;
      expect(pattern).toBeLessThan(128);
      for (let track = 0; track < 16; track++) {
        const id = 1 + ((16 * pattern + track) % saved);
        const code = frame.readInt16BE(1 + 0xe0 + 0x60 * track);
        expect(code).toBe(0x414 + id);
        await check(code, row(16 + id), id);
      }
    }
    // A nonzero word just past the table must never look like another pin.
    put(rig.data._sb_pinned, [1]);
    const last = 0x414 + saved;
    for (const i of [0, 0x400, last + 1, 0xffff]) await check(i);
    // Clear validity before mutating a row, publish the first word last.
    const finalRow = row(16 + saved);
    const nextToken = saved + 21;
    put(finalRow, [0]);
    put(finalRow + 4, header(nextToken).slice(1));
    await check(last);
    await check(last - 1, row(15 + saved), saved - 1);
    put(finalRow, [header(nextToken)[0]!]);
    await check(last, finalRow, nextToken);
  } finally {
    await rig.close();
  }
});
