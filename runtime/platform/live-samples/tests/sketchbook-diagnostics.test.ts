import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { afterEach, beforeEach, expect, test } from 'vitest';
import { diagnostics } from './sketchbook-diagnostics.ts';

const old = {
  generation: 1,
  token: 5,
  block: 100000,
  extent: 32,
  state: 2,
  epoch: 3,
  exportLeases: 0,
  previewLeases: 0,
};
const kept = { ...old, generation: 2, token: 6, block: 200000 };
const saved = {
  epoch: 3,
  phase: 0,
  lastResult: 1,
  blocks: 2,
  heldBytes: 64,
  highWaterBytes: 64,
  retirementSerial: 3,
  retirements: 2,
  sendFailures: 0,
  exportLeases: 0,
  previewLeases: 0,
  quarantinedBytes: 0,
  olderEpochBytes: 0,
  allocations: [old, kept],
  lastScan: { requestedBytes: 32, freeBytes: 200, largestGapBytes: 150 },
};
const retired = {
  ...saved,
  blocks: 1,
  heldBytes: 32,
  allocations: [kept],
  retirementSerial: 0,
  retirements: 3,
  lastRetiredToken: 5,
  lastRetiredBytes: 32,
};
let dir: string;
const write = (file: string, value: unknown) => writeFileSync(join(dir, file + '.json'), JSON.stringify(value));
beforeEach(() => {
  dir = mkdtempSync(join(tmpdir(), 'sketchbook-'));
  write('status-final', {
    heartbeat: { underrun_count: 1, stall_count: 0, stalled: false },
    audio: { missing_blocks: 2, halted: null },
    cf: { error: 'private' },
    load: { window_s: 1, cf: { model_pct: 65 } },
  });
  write('guard-memory-restored', { ...saved, retirementSerial: 0, lastScan: null });
  write('guard-memory-exporting', {
    ...saved,
    retirementSerial: 0,
    exportLeases: 1,
    allocations: [old, { ...kept, exportLeases: 1 }],
  });
  write('guard-memory-saved', saved);
});
afterEach(() => rmSync(dir, { recursive: true, force: true }));

test('older reports preserve pending work and emulator counters without exporting raw data', () => {
  const report = diagnostics(dir);
  expect(report).toMatchObject({
    schema: 'digikit.sketchbook.diagnostics.v1',
    source: 'emulator',
    issues: [],
    status: {
      missingBlocks: 2,
      underruns: 1,
      cpuError: true,
      audioHalted: false,
      modelLoad: { cpuPercent: 65, dspPercent: null },
    },
    latestStage: 'saved',
    retirement: { pendingSerial: 3, confirmed: null, reused: null },
  });
  expect(JSON.stringify(report)).not.toMatch(/private|100000|allocations/);
});

test('exact reuse leaves the prior matching receipt visible', () => {
  write('guard-memory-retired', retired);
  write('guard-memory-reused', { ...retired, blocks: 2, heldBytes: 64, allocations: [{ ...old, token: 7 }, kept] });
  const report = diagnostics(dir);
  expect(report.retirement).toEqual({
    pendingSerial: null,
    confirmed: { stage: 'retired', token: 5, bytes: 32 },
    reused: true,
  });
  expect(report.checkpoints.at(-2)).toMatchObject({
    heldBytes: 32,
    lastScan: { freshness: 'historical', freeBytes: 200 },
  });
  expect(report.latestStage).toBe('reused');
});

test('receipt can precede the saved observation after a link failure', () => {
  write('guard-memory-failed-link', { ...saved, retirementSerial: 0 });
  write('guard-memory-saved', retired);
  write('guard-memory-retired', retired);
  expect(diagnostics(dir)).toMatchObject({
    linkFailureObserved: true,
    retirement: { confirmed: { stage: 'saved', token: 5, bytes: 32 } },
  });
});

test.each([
  { lastRetiredToken: 6 },
  { lastRetiredBytes: 16 },
  { sendFailures: 1 },
  { retirements: 4 },
  { retirementSerial: 3 },
  { allocations: [{ ...kept, token: 7 }] },
])('ambiguous retirement %o stays unconfirmed', (change) => {
  write('guard-memory-retired', { ...retired, ...change });
  expect(diagnostics(dir).retirement.confirmed).toBeNull();
});

test('quarantine can overlap older epochs and a capture failure is distinct from a failed link', () => {
  write('guard-memory-saved', {
    ...saved,
    lastResult: -9,
    quarantinedBytes: 32,
    olderEpochBytes: 32,
    allocations: [{ ...old, epoch: 2, state: 3 }, kept],
  });
  const report = diagnostics(dir);
  expect(report.checkpoints.at(-1)).toMatchObject({ quarantinedBytes: 32, olderEpochBytes: 32, heldBytes: 64 });
  expect(report.failures).toEqual([{ stage: 'saved', code: -9 }]);
  expect(report.linkFailureObserved).toBe(false);
});

test('missing or inconsistent evidence is never converted to a healthy zero', () => {
  write('status-final', {});
  rmSync(join(dir, 'guard-memory-saved.json'));
  write('guard-memory-exporting', { ...saved, heldBytes: 0 });
  expect(diagnostics(dir)).toMatchObject({
    status: null,
    latestStage: 'restored',
    issues: [
      { file: 'status-final.json', problem: 'unreadable-or-invalid' },
      { file: 'guard-memory-exporting.json', problem: 'unreadable-or-invalid' },
      { file: 'guard-memory-saved.json', problem: 'missing' },
    ],
  });
});

test('both posting and acknowledgment may happen between saved and retired', () => {
  write('guard-memory-saved', { ...saved, retirementSerial: 0 });
  write('guard-memory-retired', retired);
  expect(diagnostics(dir).retirement).toEqual({
    pendingSerial: null,
    confirmed: { stage: 'retired', token: 5, bytes: 32 },
    reused: null,
  });
});

test('a survivor overlapping the purported release invalidates the observation', () => {
  const survivor = { ...kept, block: old.block + old.extent - 1 };
  write('guard-memory-saved', { ...saved, allocations: [survivor, old] });
  write('guard-memory-retired', { ...retired, allocations: [survivor] });
  const report = diagnostics(dir);
  expect(report.retirement.confirmed).toBeNull();
  expect(report.issues).toEqual([{ file: 'guard-memory-saved.json', problem: 'unreadable-or-invalid' }]);
});
