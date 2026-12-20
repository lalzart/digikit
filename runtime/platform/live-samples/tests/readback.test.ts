import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { test } from 'vitest';

test('recorder replies advance during readback, CLOSE loss and suppressed data', () => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'live-readback-'));
  try {
    const binary = path.join(directory, 'readback');
    const module = path.join(import.meta.dirname, '..');
    execFileSync(
      'cc',
      [
        '-std=c11',
        '-Wall',
        '-Wextra',
        '-Werror',
        '-I',
        path.join(module, '../../../sdk/include'),
        '-I',
        path.join(module, '../../core/include'),
        path.join(module, 'tests/readback-host.c'),
        '-o',
        binary,
      ],
      { timeout: 25_000 },
    );
    execFileSync(binary, [], { timeout: 10_000 });
  } finally {
    fs.rmSync(directory, { recursive: true, force: true });
  }
});
