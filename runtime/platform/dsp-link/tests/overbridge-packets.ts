import fs from 'node:fs';
import path from 'node:path';
import { word, type Session } from '@digi/test-support';
import { record } from '@digi/regression/runtime/artifacts.ts';
import { portAnchorAddress } from '@digi/regression/runtime/device-data.ts';
import { runFrames } from '@digi/regression/runtime/dsp-state.ts';
import { rpc } from '@digi/regression/runtime/guest-access.ts';
import { pcmStats } from '@digi/regression/runtime/pcm-files.ts';
import { expect } from 'vitest';

// OS 1.17's Overbridge EP3 producer at 0x40003118. The guest owns a ring of 16 packets.
export const ROW_COUNTER = 0x4031b290;
export const POOL = 0x80008c00;
export const PACKET = 1012;
export const ROWS = 7;
export const ROW_BYTES = 140;

/** Run on the paused OS 1.17 session with an empty module selection and no note playing. */
export async function expectQuietOverbridge(session: Session): Promise<void> {
  const anchor = (name: string) => portAnchorAddress(session.options.device, session.options.firmware, name);
  const read = (addr: number) => word(session, addr);
  const poke = (addr: number, value: number) => rpc(session, 'mem.cf.poke', { addr, value });
  const active = anchor('cf.usb.value.active_port');
  await poke(active - 4, anchor('cf.usb.data.port_table') + 6 * 0x28);
  await poke(active, 6);
  // The ordinary device/config reads, SET_CONFIGURATION and SET_INTERFACE for both streaming interfaces.
  for (const setup of [
    '8006000100001200',
    '8006000200000701',
    '0009010000000000',
    '010b030002000000',
    '010b030001000000',
  ]) {
    const reply = await rpc<{ stalled: boolean }>(session, 'usb.ctrl', {
      setup,
      setup_addr: anchor('cf.usb.data.setup'),
      call: anchor('cf.usb.fn.setup_dispatch'),
      send: anchor('cf.usb.fn.ep0_send'),
    });
    expect(reply.stalled, setup).toBe(false);
  }
  const td = await read(0x800001f0);
  expect(td, 'EP3 has a submitted transfer descriptor').toBeGreaterThan(0);
  expect(await read(td + 0x20), 'firmware submitted a complete packet').toBe(PACKET);
  const prefill = await read(ROW_COUNTER);
  await runFrames(session, 800);
  expect(await read(ROW_COUNTER), 'the emulator has no Overbridge host to advance the initial silence queue').toBe(
    prefill,
  );

  // Supply only the established-stream latches and clear startup period correction. The two guest source buffers remain unmodified.
  await poke(0x4031b29c, 1);
  await poke(0x4031b298, 1);
  await poke(0x4031b25c, 0);
  await poke(0x4031b278, 0);
  const wav = path.join(session.runDir, 'overbridge-mix.wav');
  await rpc(session, 'pcm.tap', { action: 'start' });
  await rpc(session, 'pcm.tap', { action: 'capture', path: wav });
  await runFrames(session, 32);
  await rpc(session, 'pcm.tap', { action: 'capture_stop' });

  // A frame stop can interrupt the producer between updating the ring index, the open-packet
  // row count and the sample counter. Identify completed packets by their own guest headers.
  // Leave two packets of margin on each side of the ring to exclude the in-progress write.
  const captured = 12;
  const end = await read(ROW_COUNTER);
  expect(end - prefill, 'a full ring was produced after stream establishment').toBeGreaterThanOrEqual(16 * ROWS);
  const addresses = new Map<number, number>();
  for (let slot = 0; slot < 16; slot++) {
    const address = POOL + slot * PACKET;
    const header = await read(address);
    if (header >>> 24 === ROWS) addresses.set(header & 0xffff, address);
  }
  const packets: Buffer[] = [];
  const peaks = [0, 0, 0, 0];
  let magic = 0;
  let nonzero = 0;
  for (let back = captured + 1; back >= 2; back--) {
    const counter = (end - back * ROWS) & 0xffff;
    const address = addresses.get(counter);
    if (address === undefined)
      throw new Error(`missing completed EP3 packet at sample counter ${counter} (end ${end})`);
    const packet = Buffer.alloc(PACKET);
    for (let offset = 0; offset < PACKET; offset += 4) packet.writeUInt32BE(await read(address + offset), offset);
    packets.push(packet);
    for (let k = 0; k < ROWS; k++) {
      const row = 32 + k * ROW_BYTES;
      if (packet.readUInt32BE(row + 124) === 0xd1a60020) magic++;
      for (let c = 0; c < peaks.length; c++)
        peaks[c] = Math.max(peaks[c]!, Math.abs(packet.readIntBE(row + 122 + 3 * c, 3)));
      for (const byte of packet.subarray(row + 56, row + ROW_BYTES)) if (byte !== 0) nonzero++;
    }
  }
  expect(await read(ROW_COUNTER), 'the guest stayed paused while reading its packet ring').toBe(end);
  fs.writeFileSync(path.join(session.runDir, 'overbridge-ep3.bin'), Buffer.concat(packets));
  const mix = pcmStats(wav);
  record(session.runDir, 'overbridge-ep3', {
    prefill,
    end,
    packets: captured,
    rows: captured * ROWS,
    mix,
    peaks,
    magic,
    nonzero,
  });
  expect(mix.peak, 'DSP mix during the packet capture').toBe(0);
  expect(peaks, 'Reverb L/R and Chorus L/R absolute 24-bit peaks at silence').toEqual([0, 0, 0, 0]);
  expect(nonzero, 'nonzero bytes in all 84 DSP-sourced bytes per silent row').toBe(0);
}
