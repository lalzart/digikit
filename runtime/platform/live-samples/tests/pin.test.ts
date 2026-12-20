import { buildCHarness } from '@digi/test-support/c-harness';
import { test } from 'vitest';

const M = 'runtime/platform/live-samples';

test('frozen RAM references require a matching DSP pin and preserve earlier takes', () => {
  buildCHarness({
    sources: [`${M}/tests/pin-host.c`, `${M}/src/cf/pin.c`],
    includes: ['sdk/include', 'runtime/core/include'],
  }).run({ timeoutMs: 10_000 });
}, 40_000);
