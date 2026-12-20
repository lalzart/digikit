import { buildCHarness } from '@digi/test-support/c-harness';
import { test } from 'vitest';

const M = 'runtime/platform/live-samples';

test('freeze placements save once, restore by link and survive drive failures', () => {
  buildCHarness({
    sources: [`${M}/tests/freeze-save-host.c`, `${M}/src/cf/freeze-save.c`],
    includes: ['sdk/include', 'runtime/core/include'],
  }).run({ timeoutMs: 10_000 });
}, 40_000);
