// Read only at a paused emulator checkpoint. No guest jobs or polling in
// the audio callback. Layout follows lv_state and lv_take in live.h.
import { liveProbe, planeCount, takeAddress } from './sketchbook-layout.ts';

export async function arenaReport(live: number, read: (address: number) => Promise<number>) {
  const probe = (index: number) => read(live + liveProbe + index * 4);
  const epoch = await read(live);
  const allocations = [];
  for (let generation = 1; generation <= planeCount; generation++) {
    const address = takeAddress(live, generation);
    const state = await read(address);
    if (!state) continue; // Released rows may retain their old extent.
    const extent = await read(address + 72);
    if (!extent) continue; // A staging request can precede allocation.
    allocations.push({
      generation, state, extent,
      token: await read(address + 4),
      epoch: await read(address + 8),
      block: await read(address + 68),
      exportLeases: await read(address + 76),
      previewLeases: await read(address + 80),
    });
  }
  const requested = await probe(21);
  return {
    epoch,
    phase: await read(live + 12),
    lastResult: (await read(live + 16)) | 0,
    blocks: await probe(12),
    heldBytes: await probe(13),
    highWaterBytes: await probe(14),
    retirementSerial: await probe(40),
    retirements: await probe(10),
    lastRetiredToken: await probe(41),
    lastRetiredBytes: await probe(42),
    sendFailures: await probe(45),
    // A release or a native load can change the space after this scan.
    // Never present these values as a current allocation guarantee.
    lastScan: requested ? {
      requestedBytes: requested,
      freeBytes: await probe(19),
      largestGapBytes: await probe(20),
    } : null,
    quarantinedBytes: allocations.reduce((n, a) => n + (a.state === 3 ? a.extent : 0), 0),
    olderEpochBytes: allocations.reduce((n, a) => n + (a.epoch !== epoch ? a.extent : 0), 0),
    exportLeases: allocations.reduce((n, a) => n + a.exportLeases, 0),
    previewLeases: allocations.reduce((n, a) => n + a.previewLeases, 0),
    allocations,
  };
}
