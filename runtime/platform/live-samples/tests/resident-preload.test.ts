import { buildCHarness } from '@digi/test-support/c-harness';
import { test } from 'vitest';

const M = 'runtime/platform/live-samples';

const cases = [
  ['all', 'opening on H16 indexes all 128 patterns and follows 384 switches without another read'],
  ['return', 'automatic A to B to A loads isolate overlapping filenames, addresses and late identities'],
  ['claim-switch', 'a switch between reading the cursor and pointers defers claiming the project'],
  ['scan-switch', 'the sequencer can move during the scan and final publication without losing the project'],
  ['empty', 'all 128 maps in an empty saved project are editable from H16 without allocating audio'],
  ['pool-resume', 'a native sample load delays the first reservation without reopening audio or losing the map'],
  ['pool-close', 'LOAD cancels a restore waiting for the stock sample arena without publishing it'],
  ['pool-timeout', 'a stock loader that never releases the arena cannot leave restore pending forever'],
  ['pool-invalid', 'an invalid arena reservation fails immediately without any contention retries'],
  ['close-scan', 'closing a partial scan drains the worker and withholds every route'],
  ['too-many', 'when the directory is full, reject another distinct file before allocating any audio'],
  ['capacity', 'a full directory permits sharing and last-reference replacement but refuses new paths'],
  ['capacity-expanded', 'a 48-file project checks aliases across A01, A02 and H16 before committing a link'],
  ['capacity-forced', 'the worker rejects an excess link even if the UI admission check is bypassed'],
  ['interrupt-guard', 'project confirmation waits for the durable link and a fresh key press'],
  ['interrupt-guard-retry', 'failed project link warns before leaving and can retry without re-export'],
  ['interrupt-reserve', 'a committed ID reservation cannot start an export after a project clear'],
  ['interrupt-export', 'an export keeps its lease through cancellation and cannot publish to the next project'],
  ['interrupt-file', 'full projects preserve the previous track when LOAD follows a verified file receipt'],
  ['interrupt-queued', 'a queued link cannot overwrite the old track across sixteen full project transitions'],
  ['interrupt-link', 'a committed link with a delayed callback stays with the outgoing project'],
  ['interrupt-unlink', 'an old unlink callback cannot release a take in the new project'],
  ['write-close', 'a pending link cannot reach a replacement project with the same local file number'],
  ['unnamed', 'an unconfirmed project claims no maps and can later acquire a saved owner'],
  ['shared', 'two full kits share fifteen files and switch without any further I/O'],
  ['conflict', 'a conflicting hash for one path refuses both maps before opening audio'],
  ['full', '32 restored files use DSP rows 16 through 47 and no volatile snapshots'],
  ['unlink', 'removing the last link authorizes one restored extent after the commit callback'],
  ['unlink-retry', 'a failed unlink retains its extent until a successful retry'],
  ['unlink-busy', 'a surviving playback route keeps an unlinked extent resident'],
  ['write', 'live assignment unlinks one target and a new F1 saves without disturbing the second kit'],
  ['write-collision', 'freezing the same take in A02 preserves its different file with the same number'],
  ['write-before', 'a switch before the first worker job keeps both writes on the original kit'],
  ['write-reserve', 'a posted reservation follows its original owner after a switch'],
  ['write-torn', 'a temporarily split kit and pattern defer the link without another export'],
  ['write-link', 'an already submitted link job cannot redirect its receipt'],
  ['write-callback', 'a pattern change between a successful link and its callback keeps the commit'],
  ['write-switch', 'a switch during export keeps the receipt on its original target'],
  ['write-replaced', 'replacing T2 before a queued link and switching patterns unlinks only the original kit'],
  ['write-replaced-commit', 'a live replacement after the sector commit removes its pin from the original kit'],
  ['write-replaced-map', 'an edit after a rejected link cannot hide a sector revision conflict'],
  ['write-replaced-owner', 'a newer T2 edit cannot suppress a genuine saved project revision conflict'],
  ['write-owner', 'saved project revision changes block new writes'],
  ['write-busy-keep', 'a conflicting freeze during another write preserves the destination after the queue drains'],
  ['retry', 'failed link publication retains the old target and retries without rewriting audio'],
  ['reopen', 'the edited maps reopen with eighteen distinct takes and T9 unassigned'],
  ['owner', 'a changed saved revision blocks the last commit with the live stamp unchanged'],
  ['epoch', 'project clear before the final callback prevents publication'],
  ['busy-row', 'a quarantined DSP descriptor cannot be claimed as a fresh restore destination'],
  ['file-missing', 'a missing shared take leaves both patterns editable and keeps later descriptors aligned'],
  ['file-corrupt', 'a bad payload only skips its own path after the DSP acknowledges abort'],
  ['file-abort-lost', 'a missing abort acknowledgement still blocks the whole publication'],
  ['file-owner', 'even a missing final file must recheck the project revision before publishing'],
  ['file-multi', 'missing first and short middle files preserve the remaining audio and report both tracks'],
  ['no-ack', 'a missing final DSP acknowledgement quarantines the block and withholds both maps'],
  ['ram', 'the last allocation failing leaves both maps unpublished'],
] as const;

const writerTrial = (name: string) =>
  name === 'write-busy-keep' || name.startsWith('write-replaced') || name.startsWith('interrupt-');

function exercise(scenario: string, takes: 32 | 48 | 64 | 128) {
  const defines = ['SB_PROJECT_RESIDENCY=1'];
  if (takes > 32) defines.push('SB_PROJECT_CAPACITY=1');
  if (takes === 64) defines.push('SB_PROJECT_64_TAKES=1');
  if (takes === 128) defines.push('SB_PROJECT_128_TAKES=1');
  buildCHarness({
    sources: [`${M}/tests/resident-preload-host.c`, `${M}/src/cf/restore-stream.c`, `${M}/src/cf/freeze-save.c`],
    defines,
    includes: ['sdk/include', 'runtime/core/include'],
  }).run({ args: [scenario], timeoutMs: 10_000 });
}

test.each(cases)(
  '%s — %s',
  (scenario) => exercise(scenario, scenario === 'capacity-expanded' || writerTrial(scenario) ? 48 : 32),
  40_000,
);

test('each missing file in a full 128-take bank stays isolated across 129 consecutive loads', () => {
  exercise('sweep', 128);
}, 40_000);

for (const [takes, generations] of [
  [64, 96],
  [128, 160],
] as const) {
  test.each([
    ...cases.filter(
      ([name]) =>
        writerTrial(name) ||
        name.startsWith('file-') ||
        name.startsWith('pool-') ||
        ['capacity', 'capacity-forced', 'too-many'].includes(name),
    ),
    ['token-limit', 'the last valid token cannot wrap or publish a partial bank after a clear'] as const,
    ['full', `all ${takes} files restore and publish without consuming volatile snapshots`] as const,
  ])(`${takes} takes / ${generations} generations — %s — %s`, (scenario) => exercise(scenario, takes), 40_000);
}

test.each([
  {
    args: [],
    name: '128 new MAIN freezes stay playable through pin reuse, pattern changes and cross-pattern SRC assignment',
  },
  { args: ['manage-fresh'], name: 'Save As to a cleared slot with a new stamp allows new links' },
  { args: ['manage-retired'], name: 'a prior CLEAR marker blocks a later Save As with the identical slot and stamp' },
  { args: ['manage-vector'], name: 'a vector CLEAR protects only successful, corroborated card writes' },
  { args: ['manage-copy'], name: 'Save As, active rename and clear share audio and preserve the original maps' },
  {
    args: ['manage-named'],
    name: 'a changed Save As name is accepted only after the matching live and directory records',
  },
  { args: ['manage-unarmed'], name: 'a worker without the native naming receipt cannot transfer ownership' },
  { args: ['manage-timeout'], name: 'a stale naming receipt cannot be used by a subsequent save' },
  { args: ['manage-blocked'], name: 'an occupied Save As destination never inherits the source maps' },
  { args: ['manage-failed'], name: 'a failed native save cannot transfer ownership' },
  { args: ['manage-mismatch'], name: 'a different directory stamp cannot identify the completed Save As' },
  { args: ['save-clean'], name: 'same-slot Save after Load carries A01, A02 and H16 without creating audio' },
  { args: ['save-all'], name: 'all 128 populated patterns retain playable independent links across a verified Save' },
  { args: ['save-conflict'], name: 'an unrelated sector anywhere in the target revision blocks all copies' },
  { args: ['save-collision'], name: 'a late destination writer wins even after the preflight pass' },
  { args: ['save-retry'], name: 'a partial Save retries only remaining maps and retains the original revision' },
  { args: ['save-retry-conflict'], name: 'a changed partial copy cannot be adopted or overwritten on retry' },
  { args: ['save-switch'], name: 'an owner change during migration leaves every earlier map intact' },
  { args: ['copy'], name: 'native pattern paste shares frozen PCM and each pattern keeps its own edited map' },
  { args: ['copy-failed'], name: 'a failed paste preserves the previous sector and retries without another export' },
  { args: ['copy-replaced'], name: 'a newer local edit supersedes an entire failed pattern paste' },
  { args: ['copy-retry-stale'], name: 'a retry cannot overwrite a newer destination sector' },
  { args: ['copy-stale'], name: 'a newer source map cannot substitute different recordings after COPY' },
  { args: ['copy-owner'], name: 'a project change blocks a queued paste before it can commit' },
  { args: ['anchor'], name: 'a RAM-only route survives 128 new saves and stale handoff replies' },
  { args: ['lost'], name: 'a lost handoff acknowledgement preserves F1 and quarantines only the uncertain descriptor' },
])(
  '$name',
  ({ args }) => {
    buildCHarness({
      sources: [`${M}/tests/resident-create-host.c`, `${M}/src/cf/saved-links.c`, `${M}/src/cf/freeze-save.c`],
      defines: ['SB_PROJECT_RESIDENCY=1', 'SB_PROJECT_CAPACITY=1', 'SB_PROJECT_128_TAKES=1'],
      includes: ['sdk/include', 'runtime/core/include', 'ports/bindings/include'],
    }).run({ args, timeoutMs: 10_000 });
  },
  40_000,
);
