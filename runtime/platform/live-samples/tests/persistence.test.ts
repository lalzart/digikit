import { buildCHarness } from '@digi/test-support/c-harness';
import { test } from 'vitest';

const M = 'runtime/platform/live-samples';

test.each([
  ['patterns', 'same-saved-project pattern changes preserve links and reuse only exact cached audio'],
  ['pattern-full-kit', 'sixteen distinct H16 sources survive a round trip to an empty A01 without a second read'],
  ['pattern-refreeze', 'the same live BUF can be kept independently on two patterns with identical file IDs'],
  ['pattern-revision', 'a changed card revision blocks active pattern handoff'],
  ['pattern-pending', 'uncommitted placements cannot follow a pattern change'],
  ['pattern-rows', 'a full row table can recover by unpinning an old verified take'],
  ['pattern-ram', 'a RAM shortage waits for PCM retirement before reopening audio'],
  ['pattern-busy', 'protected rows give a bounded partial restore without deleting links'],
  ['release-shared', 'release waits for both restored destinations to unlink'],
  ['audio', 'full drive retry keeps the frozen take'],
  ['bad-audio', 'a mismatched stereo file can be retried under a fresh name'],
  ['short-audio', 'a short stereo file cannot replace the previous link'],
  ['bad-map', 'a map hash conflict refuses an audio retry'],
  ['link', 'link retry reuses verified audio'],
  ['reserve', 'ID reservation retries before starting audio'],
  ['replace-audio', 'replacement discards a failed export'],
  ['replace-link', 'replacement discards the pending saved link'],
  ['replace-reserve', 'replacement discards a queued take waiting for an ID'],
  ['shared', 'replacing one shared destination keeps the other queued'],
  ['missing', 'missing audio leaves later tracks playable'],
  ['occupied', 'a regular sample survives restore'],
  ['unsaved', 'unidentified projects skip storage'],
  ['save-as', 'a clean RAM-only session can freeze after native Save As without polling storage'],
  ['clean-switch', 'a clean session follows a new revision, rename, clear and project switch'],
  ['switch-after-take', 'a prior live generation prevents rediscovery even with no snapshots'],
  ['switch-after-edit', 'a prior destination edit prevents rediscovery'],
  ['changed-before-callback', 'a late owner change prevents a successful read from attaching'],
  ['corrupt', 'a file hash failure does not block later tracks'],
  ['changed-during-read', 'a renamed project cannot receive an in-flight restore'],
  ['changed-before-retry', 'a retry cannot publish to another project with the same stamp'],
])('%s — %s', (scenario) => {
  buildCHarness({
    sources: [`${M}/tests/persistence-host.c`, `${M}/src/cf/freeze-save.c`],
    includes: ['sdk/include', 'runtime/core/include'],
  }).run({ args: [scenario], timeoutMs: 10_000 });
}, 40_000);
