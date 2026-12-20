import { recorderTiming } from './capicola-sampling.ts';

const { SKETCHBOOK_TIMING: mode, SKETCHBOOK_RUN: runDir, SKETCHBOOK_DKM: dkm } = process.env;
const image = process.env.SKETCHBOOK_TEST_IMAGE ?? (mode === 'readback' ? process.env.SKETCHBOOK_READBACK_IMAGE : undefined);

recorderTiming({ id: 'machine-lab/sketchbook', file: () => dkm! }, runDir && dkm ? mode : undefined, runDir, image);
