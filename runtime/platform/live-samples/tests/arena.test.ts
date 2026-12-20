import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { test } from 'vitest';

test.each([
  {
    source: 'arena-host.c',
    args: [],
    purpose: 'live RAM ownership under malformed records, stale replies and repeated replacements',
  },
  {
    source: 'arena-host.c',
    args: ['project'],
    purpose: 'project model retains seventeen takes through kit changes and protects old readers',
  },
  {
    source: 'arena-host.c',
    args: [],
    resident: true,
    purpose: 'address-ordered tracking preserves the native boundary through allocation and release',
  },
  {
    source: 'arena-host.c',
    args: [],
    resident: true,
    expanded: true,
    purpose: 'free bytes and largest gap match a page bitmap across 8,192 requests with 48 saved takes enabled',
  },
  {
    source: 'arena-host.c',
    args: [],
    resident: true,
    expanded: true,
    saved: 64,
    purpose: 'free bytes and largest gap match the same page bitmap with 64 saved takes enabled',
  },
  {
    source: 'arena-host.c',
    args: [],
    resident: true,
    expanded: true,
    saved: 128,
    purpose: 'free bytes and largest gap match the same page bitmap with 128 saved takes enabled',
  },
  {
    source: 'arena-project-host.c',
    args: ['unlink'],
    resident: true,
    purpose: 'a committed unlink at full RAM waits for its readers, then yields one block to MAIN',
  },
  {
    source: 'arena-project-host.c',
    args: ['unlink'],
    resident: true,
    expanded: true,
    purpose: 'the final restored row yields one of 64 occupied identities while all 16 freezes survive',
  },
  {
    source: 'arena-project-host.c',
    args: ['unlink'],
    resident: true,
    expanded: true,
    saved: 64,
    purpose: 'restored row 64 yields one of 96 identities without disturbing freezes or quarantined holds',
  },
  {
    source: 'arena-project-host.c',
    args: ['unlink'],
    resident: true,
    expanded: true,
    saved: 128,
    purpose: 'restored row 128 yields one of 160 identities without disturbing freezes or quarantined holds',
  },
  {
    source: 'arena-project-host.c',
    args: ['spans'],
    resident: true,
    expanded: true,
    purpose: 'a 30-second capture waits for adjacent space while native samples reuse their own gap',
  },
  {
    source: 'arena-project-host.c',
    args: ['spans'],
    resident: true,
    expanded: true,
    saved: 64,
    purpose: 'with 64 restored takes, a 30-second capture waits for the final three adjacent rows',
  },
  {
    source: 'arena-project-host.c',
    args: ['spans'],
    resident: true,
    expanded: true,
    saved: 128,
    purpose: 'with 128 restored takes, a 30-second capture waits for the final three adjacent rows',
  },
  {
    source: 'arena-project-host.c',
    args: ['transition'],
    resident: true,
    purpose: 'a second clear during capture drain waits for every callback before reusing the address',
  },
  {
    source: 'arena-project-host.c',
    args: ['drain'],
    resident: true,
    purpose: 'a project change supersedes a pending retirement and waits for fresh proof on each block',
  },
  {
    source: 'project-pages-host.c',
    args: [],
    purpose: 'ordered project extent lookup agrees with an independent page bitmap',
  },
  {
    source: 'arena-project-host.c',
    args: [],
    purpose: 'MAIN reservation and acknowledgements during a project change',
  },
  {
    source: 'arena-project-host.c',
    args: ['fragmented'],
    resident: true,
    purpose: 'a long MAIN replacement waits for contiguous space while 17 project takes and F1 stay pinned',
  },
  {
    source: 'arena-project-host.c',
    args: ['maximum'],
    resident: true,
    purpose: 'a 30-second replacement succeeds only after stock frees the final required page',
  },
  {
    source: 'arena-project-host.c',
    args: ['identities'],
    resident: true,
    purpose: 'the capture descriptor limit preserves the old buffer even when bytes are available',
  },
])('$source • $purpose', ({ source, args, resident, expanded, saved }) => {
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'live-arena-'));
  try {
    const binary = path.join(directory, 'arena');
    const module = path.join(import.meta.dirname, '..');
    execFileSync(
      'cc',
      [
        '-std=c11',
        '-Wall',
        '-Wextra',
        '-Werror',
        ...(resident ? ['-DSB_PROJECT_RESIDENCY=1'] : []),
        ...(expanded ? ['-DSB_PROJECT_CAPACITY=1'] : []),
        ...(saved ? [`-DSB_PROJECT_${saved}_TAKES=1`] : []),
        '-I',
        path.join(module, '../../../sdk/include'),
        '-I',
        path.join(module, '../../core/include'),
        '-I',
        path.join(module, '../../../ports/bindings/include'),
        path.join(module, 'tests', source),
        '-o',
        binary,
      ],
      { timeout: 25_000 },
    );
    execFileSync(binary, args, { timeout: 10_000 });
  } finally {
    fs.rmSync(directory, { recursive: true, force: true });
  }
});
