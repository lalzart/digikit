import { buildCHarness } from '@digi/test-support/c-harness';
import { test } from 'vitest';

const M = 'runtime/platform/live-samples';

test.each([
  { args: [], name: 'frozen track links survive restart, reject stale updates and retain IDs on detach' },
  { args: ['project'], name: 'project model resolves 2,048 links with no store calls during pattern changes' },
])(
  '$name',
  ({ args }) => {
    buildCHarness({
      sources: [`${M}/tests/saved-links-host.c`, `${M}/src/cf/saved-links.c`, `${M}/src/cf/freeze-save.c`],
      includes: ['sdk/include', 'runtime/core/include'],
    }).run({ args, timeoutMs: 10_000 });
  },
  40_000,
);
