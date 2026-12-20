import { buildCHarness } from '@digi/test-support/c-harness';
import { test } from 'vitest';

test.each([
  ['missing', 'a missing take never clears the native default or binds to a later occupant of its row'],
  ['meter', 'panel timing follows clock rollover, current capture replies and supported kit machines'],
  ['pair', 'resident routes switch at the frame edge and reject stale owners and native locks'],
  ['all', 'H16 can start playback and switch through every pattern with either native pointer leading'],
  ['reload', 'project close keeps shared pins busy until drain and rejects stale edits on reload'],
  ['recall', 'Freeze supersedes the older kit default once and preserves edits and step locks'],
  ['aliases', 'restored audio stays busy through its last hidden track on H16 and a failed publication'],
])(
  '%s — %s',
  (scenario) => {
    buildCHarness({
      sources: ['runtime/platform/live-samples/tests/resident-routes-host.c'],
      includes: ['sdk/include', 'runtime/core/include', 'ports/bindings/include'],
    }).run({ args: [scenario], timeoutMs: 10_000 });
  },
  40_000,
);

test.each([
  ['48', ['SB_PROJECT_CAPACITY=1']],
  ['64', ['SB_PROJECT_CAPACITY=1', 'SB_PROJECT_64_TAKES=1']],
  ['128', ['SB_PROJECT_CAPACITY=1', 'SB_PROJECT_128_TAKES=1']],
  ['1024', ['SB_PROJECT_CAPACITY=1', 'SB_PROJECT_WIDE_ROUTES=1']],
] as const)(
  'the final resident of %s survives kit switches and releases only after its last edit',
  (_, defines) => {
    const host = buildCHarness({
      sources: ['runtime/platform/live-samples/tests/resident-routes-host.c'],
      includes: ['sdk/include', 'runtime/core/include', 'ports/bindings/include'],
      defines: [...defines],
    });
    for (const scenario of ['pair', 'all', 'aliases', 'reload', 'recall']) host.run({ args: [scenario], timeoutMs: 10_000 });
  },
  40_000,
);

test.each(['grid', 'repitch', 'werp', 'stretch'])(
  '%s SRC choices survive native locks, machine changes and an H16 round trip',
  (machine) => {
    const m = 'runtime/platform/live-samples';
    buildCHarness({
      sources: [`${m}/tests/resident-routes-host.c`, `${m}/src/cf/selector-bank.c`],
      includes: ['sdk/include', 'runtime/core/include', 'ports/bindings/include'],
      defines: [
        'SB_PROJECT_RESIDENCY=1',
        'SB_PROJECT_CAPACITY=1',
        'SB_PROJECT_128_TAKES=1',
        'SB_TEST_MACHINE_SOURCE=1',
      ],
    }).run({ args: [machine], timeoutMs: 10_000 });
  },
  40_000,
);
