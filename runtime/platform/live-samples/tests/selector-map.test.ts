import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { test } from 'vitest';

test('dynamic SRC aliases round-trip every slot and preserve bank H and occupied legacy rows', () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'live-selector-'));
  try {
    const binary = path.join(dir, 'selector');
    execFileSync(
      'cc',
      ['-std=c11', '-Wall', '-Wextra', '-Werror', path.join(import.meta.dirname, 'selector-map-host.c'), '-o', binary],
      { timeout: 25000 },
    );
    execFileSync(binary, [], { timeout: 10000 });
  } finally {
    fs.rmSync(dir, { recursive: true, force: true });
  }
});
