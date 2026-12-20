import { buildCHarness } from '@digi/test-support/c-harness';
import { test } from 'vitest';

test('ordinary input reaches each stock tail once, and consumed keys stop at their owner', () => {
  buildCHarness({
    sources: ['runtime/platform/tool-view/tests/key-route-host.c', 'runtime/platform/input/src/cf/key_subscribers.c'],
    includes: ['sdk/include', 'runtime/platform/input/src'],
  }).run({ timeoutMs: 10_000 });
}, 40_000);
