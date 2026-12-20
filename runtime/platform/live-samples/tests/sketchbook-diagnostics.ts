// Offline, read-only adapter. Only explicitly listed fields cross this boundary.
// Guest addresses, card paths, audio, source names and raw errors stay local.
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import type { StatusResult } from '@digi/control-client';
import type { arenaReport } from './arena-report.ts';

type Arena = Awaited<ReturnType<typeof arenaReport>>;
type Allocation = Arena['allocations'][number];
const stages = ['restored', 'exporting', 'failed-link', 'saved', 'retired', 'reused'] as const;
type Stage = (typeof stages)[number];

const count = (v: unknown) => typeof v === 'number' && Number.isSafeInteger(v) && v >= 0 && v <= 0xffffffff;
const meter = (v: unknown) => (typeof v === 'number' && Number.isFinite(v) && v >= 0 ? v : null);

function parseArena(value: unknown) {
  const a = value as Arena;
  const fields = [
    a.epoch,
    a.phase,
    a.blocks,
    a.heldBytes,
    a.highWaterBytes,
    a.retirementSerial,
    a.retirements,
    a.sendFailures,
    a.exportLeases,
    a.previewLeases,
    a.olderEpochBytes,
    a.quarantinedBytes,
  ];
  if (a.lastRetiredToken !== undefined || a.lastRetiredBytes !== undefined)
    fields.push(a.lastRetiredToken, a.lastRetiredBytes);
  if (
    !fields.every(count) ||
    !Number.isSafeInteger(a.lastResult) ||
    !Array.isArray(a.allocations) ||
    a.blocks !== a.allocations.length ||
    a.highWaterBytes < a.heldBytes
  )
    throw Error('Invalid memory counters');
  const seen = new Set<number>();
  for (const item of a.allocations) {
    if (
      ![
        item.generation,
        item.epoch,
        item.token,
        item.state,
        item.extent,
        item.block,
        item.exportLeases,
        item.previewLeases,
      ].every(count) ||
      !item.extent ||
      !item.state ||
      seen.has(item.generation)
    )
      throw Error('Invalid allocation');
    seen.add(item.generation);
  }
  const sorted = [...a.allocations].sort((x, y) => x.block - y.block);
  let end = 0;
  for (const { block, extent } of sorted) {
    if (block < end || block + extent > 0x100000000) throw Error('Overlapping or invalid extent');
    end = block + extent;
  }
  const sum = (value: (x: Allocation) => number) => a.allocations.reduce((total, x) => total + value(x), 0);
  if (
    a.heldBytes !== sum((x) => x.extent) ||
    a.exportLeases !== sum((x) => x.exportLeases) ||
    a.previewLeases !== sum((x) => x.previewLeases) ||
    a.quarantinedBytes !== sum((x) => (x.state === 3 ? x.extent : 0)) ||
    a.olderEpochBytes !== sum((x) => (x.epoch === a.epoch ? 0 : x.extent))
  )
    throw Error('Inconsistent allocation totals');
  const scan = a.lastScan;
  if (
    scan !== null &&
    (![scan.requestedBytes, scan.freeBytes, scan.largestGapBytes].every(count) || scan.largestGapBytes > scan.freeBytes)
  )
    throw Error('Invalid last scan');
  return a;
}

function snapshot(stage: Stage, a: Arena) {
  const {
    epoch,
    phase,
    lastResult,
    blocks,
    heldBytes,
    highWaterBytes,
    exportLeases,
    previewLeases,
    olderEpochBytes,
    quarantinedBytes,
    sendFailures,
    retirementSerial,
    retirements,
    lastScan,
  } = a;
  return {
    stage,
    epoch,
    phase,
    lastResult,
    blocks,
    heldBytes,
    highWaterBytes,
    exportLeases,
    previewLeases,
    olderEpochBytes,
    quarantinedBytes,
    sendFailures,
    retirementSerial,
    retirements,
    lastScan: lastScan && {
      freshness: 'historical',
      requestedBytes: lastScan.requestedBytes,
      freeBytes: lastScan.freeBytes,
      largestGapBytes: lastScan.largestGapBytes,
    },
  };
}

function sameAllocation(a: Allocation, b: Allocation) {
  return (
    a.epoch === b.epoch &&
    a.token === b.token &&
    a.generation === b.generation &&
    a.block === b.block &&
    a.extent === b.extent
  );
}

// A cleared serial alone can also mean a failed send. Require a matching
// receipt plus exactly one lost allocation and no unrelated replacements.
function released(before?: Arena, after?: Arena) {
  if (
    !before ||
    !after ||
    after.retirementSerial ||
    after.epoch !== before.epoch ||
    after.sendFailures !== before.sendFailures ||
    after.retirements !== before.retirements + 1 ||
    after.blocks !== before.blocks - 1 ||
    !count(after.lastRetiredToken) ||
    !after.lastRetiredToken
  )
    return;
  const lost = before.allocations.filter((a) => !after.allocations.some((b) => sameAllocation(a, b)));
  const only = lost[0];
  if (
    lost.length === 1 &&
    only &&
    only.epoch === after.epoch &&
    !only.exportLeases &&
    !only.previewLeases &&
    only.token === after.lastRetiredToken &&
    only.extent === after.lastRetiredBytes &&
    before.heldBytes - after.heldBytes === only.extent
  )
    return only;
}

function health(value: unknown) {
  const { audio, heartbeat, firmware, load, cf } = value as StatusResult;
  if (
    !count(audio?.missing_blocks) ||
    !count(heartbeat?.underrun_count) ||
    !count(heartbeat?.stall_count) ||
    typeof heartbeat?.stalled !== 'boolean'
  )
    throw Error('Incomplete health counters');
  const sha = firmware?.syx_sha256;
  return {
    imageSha256: typeof sha === 'string' && /^[0-9a-f]{64}$/.test(sha) ? sha : null,
    missingBlocks: audio!.missing_blocks,
    underruns: heartbeat.underrun_count,
    stalls: heartbeat.stall_count,
    stalled: heartbeat.stalled,
    cpuError: cf?.error === undefined ? null : cf.error !== null,
    audioHalted: audio?.halted === undefined ? null : audio.halted !== null,
    modelLoad: load
      ? {
          windowSeconds: meter(load.window_s),
          cpuPercent: meter(load.cf?.model_pct),
          dspPercent: meter(load.dsp?.model_pct),
        }
      : null,
  };
}

export function diagnostics(directory: string) {
  const issues: { file: string; problem: string }[] = [];
  function read<T>(file: string, parse: (value: unknown) => T, required = true) {
    try {
      return parse(JSON.parse(readFileSync(path.join(directory, file), 'utf8')));
    } catch (error) {
      const missing = (error as NodeJS.ErrnoException).code === 'ENOENT';
      if (required || !missing) issues.push({ file, problem: missing ? 'missing' : 'unreadable-or-invalid' });
      return null;
    }
  }
  const status = read('status-final.json', health);
  const samples = new Map<Stage, Arena>();
  for (const stage of stages) {
    const a = read('guard-memory-' + stage + '.json', parseArena, ['restored', 'exporting', 'saved'].includes(stage));
    if (a) samples.set(stage, a);
  }
  const checkpoints = Array.from(samples, ([stage, a]) => snapshot(stage, a));
  const latest = checkpoints.at(-1);
  const failures = checkpoints
    .filter((c) => c.lastResult < 0)
    .map(({ stage, lastResult }) => ({ stage, code: lastResult }));
  const saved = samples.get('saved');
  const early = released(samples.get('failed-link'), saved);
  const retired = samples.get('retired');
  const lost = early ?? released(saved, retired);
  const reuse = samples.get('reused');
  if (reuse && !retired && !issues.some((i) => i.file === 'guard-memory-retired.json'))
    issues.push({ file: 'guard-memory-retired.json', problem: 'missing' });
  const reused =
    lost && retired && reuse && reuse.epoch === lost.epoch
      ? reuse.allocations.some(
          (x) =>
            x.block === lost.block &&
            x.extent === lost.extent &&
            x.state === 2 &&
            x.token !== lost.token &&
            x.token > 0 &&
            x.epoch === lost.epoch,
        )
      : null;
  return {
    schema: 'digikit.sketchbook.diagnostics.v1',
    source: 'emulator',
    issues,
    status,
    checkpoints,
    latestStage: latest?.stage ?? null,
    failures,
    linkFailureObserved: samples.has('failed-link'),
    retirement: {
      pendingSerial: latest?.retirementSerial || null,
      confirmed: lost ? { stage: early ? 'saved' : 'retired', token: lost.token, bytes: lost.extent } : null,
      reused,
    },
  };
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  if (process.argv.length !== 3) throw Error('Pass one run timing directory');
  const result = diagnostics(process.argv[2]!);
  console.log(JSON.stringify(result, null, 2));
  if (result.issues.length) process.exitCode = 1;
}
