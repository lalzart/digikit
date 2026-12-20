import { buildCHarness } from '@digi/test-support/c-harness';
import { test } from 'vitest';

test.each([0, 1])('route stock, private and preview resources to a single owner (residency %i)', (enabled) => {
  buildCHarness({
    defines: ['SB_PROJECT_RESIDENCY=' + enabled],
    sources: ['runtime/platform/live-samples/tests/sample-resources-host.c'],
    includes: ['sdk/include', 'runtime/core/include', 'ports/bindings/include'],
  }).run();
});
