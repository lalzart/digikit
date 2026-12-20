import { buildCHarness } from '@digi/test-support/c-harness';
import { test } from 'vitest';

test.each([0,1])('saved links require matching native slot, revision and kit views (residency %i)', (enabled) => {
  buildCHarness({
    defines: ['SB_PROJECT_RESIDENCY='+enabled],
    sources: ['runtime/platform/live-samples/tests/project-owner-host.c'],
    includes: ['sdk/include', 'runtime/core/include', 'ports/bindings/include'],
  }).run({ timeoutMs: 10_000 });
}, 40_000);
