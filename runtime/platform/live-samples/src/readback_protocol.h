// DT2 OS 1.17. The recorder follows Core diagnostics and ACKs in the reply extension.
// Used by the ColdFire reader, the SHARC emitter and the C algorithm reference.
#ifndef LIVE_READBACK_PROTOCOL_H
#define LIVE_READBACK_PROTOCOL_H
#define RB_MAGIC 0x534B5231
#define RB_MARKER 0x534B4342
// Read an immutable Sketchbook take. Word 5 stays zero. Word 14 packs the
// pin index above the 16-bit take token. Stock READ and CLOSE keep word 14 zero.
#define RB_PIN_READ 3
#define RB_HEADER 36
#define RB_PAYLOAD 84
// The first word commits exactly one record. During a read, one completed
// reply in eight carries controls. The final 36 bytes repeat a closed fence.
#define RB_CONTROL 0x53503141
#define RB_CONTROL_BYTES 84
#define RB_SCHEDULE_MASK 7
#endif
