import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { afterAll, beforeAll, test } from 'vitest';

let directory: string;
let binary: string;
beforeAll(() => {
  directory = fs.mkdtempSync(path.join(os.tmpdir(), 'live-samples-service-'));
  binary = path.join(directory, 'service');
  const module = path.join(import.meta.dirname, '..');
  const flags = [
    '-std=c11',
    '-Wall',
    '-Wextra',
    '-Werror',
    '-I',
    path.join(module, '../../../sdk/include'),
    '-I',
    path.join(module, '../../core/include'),
  ];
  execFileSync('cc', [
    ...flags,
    path.join(module, 'src/cf/core.c'),
    path.join(module, 'src/cf/service.c'),
    path.join(module, 'tests/service-host.c'),
    '-o',
    binary,
  ], { timeout: 25_000 });
  execFileSync('cc', [...flags, path.join(module, 'tests/clock-host.c'), '-o', path.join(directory, 'clock')]);
});
test('native pattern geometry and clock transitions', () => execFileSync(path.join(directory, 'clock')));
afterAll(() => {
  if (directory) fs.rmSync(directory, { recursive: true, force: true });
});
test.each([
  'ownership',
  'owner-unload',
  'selector-ownership',
  'invalid-capture',
  'step-request',
  'step-clock',
  'duration-bounds',
  'capture-trig-length',
  'admission-atomicity',
  'busy-admission',
  'stale-frozen',
  'drain-retention',
  'attachment-failure',
  'capabilities',
  'completed-reference',
  'config-latching',
  'exact-export-target',
  'private-take-guards',
  'save-opt-in',
  'session-list',
  'ui-context',
])('live-sample service boundary: %s', (scenario) => execFileSync(binary, [scenario], { timeout: 10_000 }));
