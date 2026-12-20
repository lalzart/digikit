import { buildCHarness } from '@digi/test-support/c-harness';
import { test } from 'vitest';

const M = 'runtime/platform/live-samples';
const includes = ['sdk/include', 'runtime/core/include', 'ports/bindings/include'];

test('the BUF page preserves stock rows, binds defaults and leaves locks transient', () => {
  buildCHarness({
    sources: [`${M}/tests/selector-bank-host.c`, `${M}/src/cf/selector-bank.c`],
    includes,
  }).run({ timeoutMs: 10_000 });
}, 40_000);

test('native BUF navigation confirms once and returns stock rows on cancel or stale input', () => {
  buildCHarness({
    sources: [`${M}/tests/selector-page-host.c`, `${M}/src/cf/selector-bank.c`],
    includes,
  }).run({ timeoutMs: 10_000 });
}, 40_000);

test.each(['bank', 'page'])('project SRC %s keeps all 128 saved identities separate from BUF, F and native rows', (part) => {
  buildCHarness({
    sources: [`${M}/tests/selector-${part}-host.c`, `${M}/src/cf/selector-bank.c`],
    defines: ['SB_PROJECT_RESIDENCY=1', 'SB_PROJECT_CAPACITY=1', 'SB_PROJECT_128_TAKES=1'],
    includes,
  }).run({ timeoutMs: 10_000 });
}, 40_000);
