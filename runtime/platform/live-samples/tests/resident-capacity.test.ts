import { buildCHarness } from '@digi/test-support/c-harness';
import { test } from 'vitest';

function capacityHarness(saved: number) {
  return buildCHarness({
    sources: ['runtime/platform/live-samples/tests/arena-project-host.c'],
    defines: ['SB_PROJECT_RESIDENCY=1', 'SB_PROJECT_CAPACITY=1', ...(saved > 48 ? [`SB_PROJECT_${saved}_TAKES=1`] : [])],
    includes: ['sdk/include', 'runtime/core/include', 'ports/bindings/include'],
  });
}

test.each([48, 64, 128])('MAIN and freeze above %i resident takes retain ownership through exhaustion and reuse', (saved) => {
  capacityHarness(saved).run({ args: ['capacity'], timeoutMs: 10_000 });
}, 40_000);

test('the final two of 160 identities drain and recycle until the boot-wide token limit without wrapping', () => {
  capacityHarness(128).run({ args: ['lifetime'], timeoutMs: 10_000 });
}, 40_000);
