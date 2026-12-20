// One transfer at a time, exclusively owned by the CF restore worker.
// LP0 data words, excluding the command key:
//   epoch, pin << 16 | take token, block_start, extent, total frames,
//   offset in frames, count, monotone nonzero serial, ~serial, command key,
//   count big-endian stereo words (L << 16 | R), or packed mono pairs
//   (earlier << 16 | later) for an extent with SB_RESTORE_MONO set.
//   A final unpaired mono frame has zero padding in the low half.
// Even data offsets and counts except an odd tail. Count 0 at offset ==
// total commits only after the file hash passes. A matching abort retires
// unfinished data. Wait for the serial and matching pin/token in control
// words 6 and 7. Do not reuse the page or allocation while unacknowledged.
#ifndef SKETCHBOOK_RESTORE_PROTOCOL_H
#define SKETCHBOOK_RESTORE_PROTOCOL_H
#define SB_RESTORE_MONO 0x80000000
#define SB_RESTORE_KEY 0x534b4434
#define SB_RESTORE_HEADER 10
#define SB_RESTORE_FRAMES 512
#define SB_RESTORE_ABORT 0xffffffff
#define SB_RESTORE_OK 0x80000000
#define SB_RESTORE_REJECT 0xc0000000
#endif
