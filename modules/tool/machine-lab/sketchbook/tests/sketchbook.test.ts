import { buildCHarness } from '@digi/test-support/c-harness';
import { beforeAll, test } from 'vitest';

const mod = 'modules/tool/machine-lab/sketchbook';
let panel: ReturnType<typeof buildCHarness>;
let trial: ReturnType<typeof buildCHarness>;

beforeAll(() => {
  panel = buildCHarness({ sources: [`${mod}/tests/panel.c`, 'sdk/src/core/text.c'], includes: ['sdk/include'] });
  trial = buildCHarness({
    sources: [`${mod}/tests/panel.c`, 'sdk/src/core/text.c'],
    includes: ['sdk/include'],
    defines: ['SKETCHBOOK_RESTORE_TRIAL=1'],
  });
});

test.each([
  'ram-input',
  'ram-external',
  'ram-hints',
  'ram-indicators',
  'ram-song-trig',
  'ram-song-cancel',
  'ram-trk-song',
  'ram-capacity',
  'ram-f16',
  'ram-links',
  'ram-clean',
  'ram-controls',
  'ram-takes',
  'ram-quick-freeze',
  'ram-save-policy',
  'song-gestures',
  'preferences-and-latching',
  'navigation-and-cancel',
  'assignment-and-copy',
  'freeze-to-track',
  'name-release-and-identity',
  'project-clears-intent',
  'step-cue',
  'long-step',
  'legacy-caps',
])('Sketchbook panel %s', (scenario) => {
  panel.run({ args: [scenario] });
});

test('only a completed freeze placement requests an export in the opt-in trial', () => {
  buildCHarness({
    sources: [`${mod}/tests/panel.c`, 'sdk/src/core/text.c'],
    includes: ['sdk/include'],
    defines: ['SKETCHBOOK_FREEZE_EXPORT_TRIAL=1'],
  }).run({ args: ['ram-save-policy'] });
});

test.each([
  'ram-input',
  'ram-external',
  'ram-hints',
  'ram-indicators',
  'ram-song-trig',
  'ram-song-cancel',
  'ram-trk-song',
  'ram-chord-guards',
  'ram-save-policy',
  'ram-retry',
  'ram-partial',
  'ram-unsupported',
  'ram-release',
  'ram-release-f16',
  'ram-pattern-change',
  'ram-guards',
  'ram-timeout',
  'ram-reclaim',
])('Sketchbook persistence %s', (scenario) => {
  trial.run({ args: [scenario] });
});

test('FREEZE follows the completed operation and its project epoch', () => {
  buildCHarness({ sources: [`${mod}/tests/workflow.c`], includes: [`${mod}/src`, 'sdk/include'] }).run();
});
