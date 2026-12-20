import { buildCHarness } from '@digi/test-support/c-harness';
import { test } from 'vitest';

const M = 'runtime/platform/live-samples';

test('restore reads frozen mono and stereo PCM, validates the entire file and closes on error', () => {
  buildCHarness({
    sources: [`${M}/tests/frozen-reader-host.c`, `${M}/src/cf/frozen-reader.c`, `${M}/src/cf/freeze-save.c`],
    includes: ['sdk/include', 'runtime/core/include', 'ports/bindings/include'],
  }).run({ timeoutMs: 10_000 });
}, 40_000);
