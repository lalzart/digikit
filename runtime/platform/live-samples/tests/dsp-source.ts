import { readFileSync } from 'node:fs';
import path from 'node:path';
import { applyConditionals, expandIncludes, ROOT, sharcIncludeDirs } from '@digi/sharc-rig-kit';

// RawRig expands includes only. Apply build guards inside restore.inc too.
export function dspSource(name: string, defines: string[] = []): string {
  const dir = path.join(ROOT, 'runtime/platform/live-samples');
  const text = readFileSync(path.join(dir, 'src/dsp', name), 'utf8');
  return applyConditionals(expandIncludes(text, sharcIncludeDirs(dir)), defines);
}
