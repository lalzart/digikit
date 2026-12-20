import { moduleArtifact } from '@digi/regression/runtime/module-artifact.ts';
import { recorderTiming } from '../../../../../../runtime/platform/live-samples/tests/recorder-timing.ts';

const id = 'machine-lab/sketchbook';
const client = { id, file: () => moduleArtifact('dt2', id) };
for (const mode of ['step', 'step128', 'assignment']) recorderTiming(client, mode);
