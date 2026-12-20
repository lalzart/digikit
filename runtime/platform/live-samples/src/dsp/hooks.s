// Context-preserving adapters around the shared transport tail and LP0 event.
.SECTION/PM seg_pmco;
.GLOBAL _dl_tail_chain;
.EXTERN _dv_buf_planes;
#ifdef SB_PROJECT_CAPACITY
#include "dsp/project-capacity.inc"
.EXTERN _dv_owner;
#endif
.EXTERN _dv_buf_active;
.EXTERN _dv_buf_trim;
.PKDATA _sb_peak, 4;
// Descriptors keep a two-output playback view. Both absolute readers
// point to the same PCM for mono. Word 6 records the allocation midpoint
// plus a low-bit mono tag, never a pointer to dereference. Gain rows keep
// the untagged midpoint for overlap scans, even after an early stop.
.PKDATA _sb_mid, 4;
.SECTION/PM seg_pmco;
.GLOBAL _lv_lp0_event;
#include "restore_protocol.h"
.EXTERN _lv_pool_window;
.EXTERN _lv_rb_emit;
.EXTERN _lv_rb_latch;
.EXTERN _lv_block_next;
.EXTERN _lv_event_next;
.EXTERN _lv_event_rearm;
.EXTERN _lv_request_tag;
_dl_tail_chain:
    DM(_lv_frame_save)=R0;
    R0=R1; DM(_lv_frame_save + 4)=R0;
    R0=R2; DM(_lv_frame_save + 8)=R0;
    R0=R3; DM(_lv_frame_save + 12)=R0;
    R0=R4; DM(_lv_frame_save + 16)=R0;
    R0=R5; DM(_lv_frame_save + 20)=R0;
    R0=R6; DM(_lv_frame_save + 24)=R0;
    R0=R7; DM(_lv_frame_save + 28)=R0;
    R0=R8; DM(_lv_frame_save + 32)=R0;
    R0=R9; DM(_lv_frame_save + 36)=R0;
    R0=R10; DM(_lv_frame_save + 40)=R0;
    R0=R11; DM(_lv_frame_save + 44)=R0;
    R0=R12; DM(_lv_frame_save + 48)=R0;
    R0=R13; DM(_lv_frame_save + 52)=R0;
    R0=R14; DM(_lv_frame_save + 56)=R0;
    R0=R15; DM(_lv_frame_save + 60)=R0;
    R0=I0; DM(_lv_frame_save + 64)=R0;
    R0=I1; DM(_lv_frame_save + 68)=R0;
    R0=I2; DM(_lv_frame_save + 72)=R0;
    R0=I3; DM(_lv_frame_save + 76)=R0;
    R0=I4; DM(_lv_frame_save + 80)=R0;
    R0=I5; DM(_lv_frame_save + 84)=R0;
    R0=I6; DM(_lv_frame_save + 88)=R0;
    R0=I7; DM(_lv_frame_save + 92)=R0;
    R0=I8; DM(_lv_frame_save + 96)=R0;
    R0=I9; DM(_lv_frame_save + 100)=R0;
    R0=I10; DM(_lv_frame_save + 104)=R0;
    R0=I11; DM(_lv_frame_save + 108)=R0;
    R0=I12; DM(_lv_frame_save + 112)=R0;
    R0=I13; DM(_lv_frame_save + 116)=R0;
    R0=I14; DM(_lv_frame_save + 120)=R0;
    R0=I15; DM(_lv_frame_save + 124)=R0;
    R0=M0; DM(_lv_frame_save + 128)=R0;
    R0=M1; DM(_lv_frame_save + 132)=R0;
    R0=M2; DM(_lv_frame_save + 136)=R0;
    R0=M3; DM(_lv_frame_save + 140)=R0;
    R0=M4; DM(_lv_frame_save + 144)=R0;
    R0=M5; DM(_lv_frame_save + 148)=R0;
    R0=M6; DM(_lv_frame_save + 152)=R0;
    R0=M7; DM(_lv_frame_save + 156)=R0;
    R0=M8; DM(_lv_frame_save + 160)=R0;
    R0=M9; DM(_lv_frame_save + 164)=R0;
    R0=M10; DM(_lv_frame_save + 168)=R0;
    R0=M11; DM(_lv_frame_save + 172)=R0;
    R0=M12; DM(_lv_frame_save + 176)=R0;
    R0=M13; DM(_lv_frame_save + 180)=R0;
    R0=M14; DM(_lv_frame_save + 184)=R0;
    R0=M15; DM(_lv_frame_save + 188)=R0;
    R0=L0; DM(_lv_frame_save + 192)=R0;
    R0=L1; DM(_lv_frame_save + 196)=R0;
    R0=L2; DM(_lv_frame_save + 200)=R0;
    R0=L3; DM(_lv_frame_save + 204)=R0;
    R0=L4; DM(_lv_frame_save + 208)=R0;
    R0=L5; DM(_lv_frame_save + 212)=R0;
    R0=L6; DM(_lv_frame_save + 216)=R0;
    R0=L7; DM(_lv_frame_save + 220)=R0;
    R0=L8; DM(_lv_frame_save + 224)=R0;
    R0=L9; DM(_lv_frame_save + 228)=R0;
    R0=L10; DM(_lv_frame_save + 232)=R0;
    R0=L11; DM(_lv_frame_save + 236)=R0;
    R0=L12; DM(_lv_frame_save + 240)=R0;
    R0=L13; DM(_lv_frame_save + 244)=R0;
    R0=L14; DM(_lv_frame_save + 248)=R0;
    R0=L15; DM(_lv_frame_save + 252)=R0;
    R0=B0; DM(_lv_frame_save + 256)=R0;
    R0=B1; DM(_lv_frame_save + 260)=R0;
    R0=B2; DM(_lv_frame_save + 264)=R0;
    R0=B3; DM(_lv_frame_save + 268)=R0;
    R0=B4; DM(_lv_frame_save + 272)=R0;
    R0=B5; DM(_lv_frame_save + 276)=R0;
    R0=B6; DM(_lv_frame_save + 280)=R0;
    R0=B7; DM(_lv_frame_save + 284)=R0;
    R0=B8; DM(_lv_frame_save + 288)=R0;
    R0=B9; DM(_lv_frame_save + 292)=R0;
    R0=B10; DM(_lv_frame_save + 296)=R0;
    R0=B11; DM(_lv_frame_save + 300)=R0;
    R0=B12; DM(_lv_frame_save + 304)=R0;
    R0=B13; DM(_lv_frame_save + 308)=R0;
    R0=B14; DM(_lv_frame_save + 312)=R0;
    R0=B15; DM(_lv_frame_save + 316)=R0;
    R0=MR0F; DM(_lv_frame_save + 320)=R0;
    R0=MR1F; DM(_lv_frame_save + 324)=R0;
    R0=MR2F; DM(_lv_frame_save + 328)=R0;
    R0=MR0B; DM(_lv_frame_save + 332)=R0;
    R0=MR1B; DM(_lv_frame_save + 336)=R0;
    R0=MR2B; DM(_lv_frame_save + 340)=R0;
    R0=MODE1; DM(_lv_frame_save + 344)=R0;
    R0=LCNTR; DM(_lv_frame_save + 348)=R0;
    R0=STKYX; DM(_lv_frame_save + 352)=R0;
    R0=STKYY; DM(_lv_frame_save + 356)=R0;
    R0=ASTATX; DM(_lv_frame_save + 360)=R0;
    R0=ASTATY; DM(_lv_frame_save + 364)=R0;
    BIT CLR MODE1 0x200000; NOP; NOP;
    R0=DM(-3,I6); DM(_sb_ring)=R0;
    R4=I4;
    M5=0; M6=1; M7=-1; M13=0; M14=1; M15=-1;
    L0=0; L1=0; L2=0; L3=0; L4=0; L5=0; L6=0; L7=0; L8=0; L9=0; L10=0; L11=0; L12=0; L13=0; L14=0; L15=0;
    I7=_lv_frame_stack + 4080; I6=I7; R2=I6;
    CJUMP _lv_rb_emit (DB);
    DM(I7,M7)=R2;
    DM(I7,M7)=_lv_frame_returned-1;
_lv_frame_returned:
// One recorder, four independently published stereo descriptors.
// _sb_state: token, epoch, status, position, target, L, R, duration, lead, (source << 2) | channel.
    R0=DM(_sb_ring); R1=0xaa4; R0=R0+R1; I4=R0;
    R0=DM(I4,M6); R1=0xffff; R2=R0 AND R1;
    R3=LSHIFT R0 BY -16; R1=0x5341;
    COMP(R3,R1); IF LT JUMP _sb_exit;
    R1=0x5344; COMP(R3,R1); IF EQ JUMP _sb_pin;
    R1=0x5345; COMP(R3,R1); IF EQ JUMP _sb_cue;
    R1=0x5347; COMP(R3,R1); IF EQ JUMP _sb_unpin;
#ifdef SB_PROJECT_RESIDENCY
    R1=0x5348; COMP(R3,R1); IF EQ JUMP _sb_check_frozen;
#endif
    R1=0x5346; COMP(R3,R1); IF EQ JUMP _sb_trim_frame;
    IF GT JUMP _sb_exit;
    R1=0; COMP(R2,R1); IF EQ JUMP _sb_exit;
    R5=DM(I4,M6); R6=DM(I4,M6); R7=DM(I4,M6);
    R8=DM(I4,M6); R9=DM(I4,M6);
#ifdef SB_PROJECT_RESIDENCY
    // A delayed frame from a closed project cannot become a fresh RUN.
    R1=DM(_ex_wait + 36); COMPU(R5,R1); IF LE JUMP _sb_exit;
#endif
    R1=DM(_sb_state); COMP(R2,R1); IF EQ JUMP _sb_again;
    // A token cannot be reused or superseded during a write.
    IF LT JUMP _sb_exit;
    R1=DM(_sb_state + 8); R10=2; COMP(R1,R10); IF EQ JUMP _sb_exit;
#ifdef SB_PROJECT_RESIDENCY
    R1=DM(_sb_restore + 4); R1=PASS R1; IF NE JUMP _sb_exit;
    R1=DM(_sb_state + 4); COMPU(R5,R1); IF LT JUMP _sb_exit;
    IF EQ JUMP _sb_capture_epoch;
    // The first recording in the next project must wait for the old
    // gain table and the final (possibly unpublished) extent to drain.
    R1=DM(_dv_buf_active); R1=PASS R1; IF NE JUMP _sb_exit;
    R1=DM(_ex_wait); R0=DM(_ex_wait + 20); COMP(R1,R0); IF NE JUMP _sb_exit;
_sb_capture_epoch:
#endif
    DM(_sb_state)=R2; DM(_sb_state + 4)=R5;
    R1=0xff; R0=R9 AND R1; DM(_sb_state + 16)=R0;
    R0=0; DM(_sb_state + 12)=R0; DM(_sb_peak)=R0;
    R1=0x5341; COMP(R3,R1); IF NE JUMP _sb_aborted;
    // Bits 0..1: target, 8..9: channel, 10..14: MAIN, T1..T16 or EXT (17), 15: KEY.
    R1=0xff03; R0=R9 AND R1; COMP(R0,R9); IF NE JUMP _sb_aborted;
    R1=0x7f00; R0=R9 AND R1; R0=LSHIFT R0 BY -8;
    R1=71; COMPU(R0,R1); IF GT JUMP _sb_aborted;
    DM(_sb_state + 36)=R0;
    R1=141; COMPU(R8,R1); IF LT JUMP _sb_aborted;
    R1=1440000; COMPU(R8,R1); IF GT JUMP _sb_aborted;
    R1=32; COMPU(R6,R1); IF LT JUMP _sb_aborted;
    R1=0x18800000; COMPU(R7,R1); IF GE JUMP _sb_aborted;
    COMPU(R6,R7); IF GE JUMP _sb_aborted;
    R10=8191; R11=32;
    R0=R6 AND R10; COMP(R0,R11); IF NE JUMP _sb_aborted;
    R10=4095; R0=R7 AND R10; COMP(R0,R11); IF NE JUMP _sb_aborted;
    R0=R7-R6; R0=LSHIFT R0 BY 1;
    R1=R1-R6; R1=R1+R11; COMPU(R0,R1); IF GT JUMP _sb_aborted;
    R1=0x300; R1=R9 AND R1; IF NE JUMP _sb_capture_mono;
    R10=LSHIFT R8 BY 2; DM(_sb_mid)=R7;
    JUMP _sb_capture_size;
_sb_capture_mono:
    R10=LSHIFT R8 BY 1;
    R1=1; R1=R7 OR R1; DM(_sb_mid)=R1; R7=R6;
_sb_capture_size:
    R11=96; R10=R10+R11; COMPU(R0,R10); IF LT JUMP _sb_aborted;
    DM(_sb_state + 20)=R6; DM(_sb_state + 24)=R7; DM(_sb_state + 28)=R8;
    R0=2; DM(_sb_state + 8)=R0;
    // Clock events precede MAIN in the DT2 coupled simulator. Leave headroom
    // for publication before the first returning native voice lookup.
    // A panel note has no sequencer lead. Capture its attack immediately.
    R1=0x8000; R1=R9 AND R1; R0=27;
    R1=PASS R1; IF NE R0=R0-R0;
    DM(_sb_state + 32)=R0;
    R1=0x8422b9a8; R6=R6+R1; R7=R7+R1; I2=R6; I3=R7;
    R0=0; R1=8; R2=1;
_sb_prefix:
    DM(I2,M6)=R0; DM(I3,M6)=R0;
    R1=R1-R2; COMP(R1,R0); IF GT JUMP _sb_prefix;
    JUMP _sb_count;
_sb_again:
    R1=DM(_sb_state + 8); R0=2; COMP(R1,R0); IF NE JUMP _sb_exit;
    R1=DM(_sb_state + 4); COMP(R5,R1); IF NE JUMP _sb_aborted;
    R1=0x5343; COMP(R3,R1); IF EQ JUMP _sb_aborted;
_sb_count:
    R4=DM(_sb_state + 12);
    R1=0x5342; COMP(R3,R1); IF EQ JUMP _sb_early;
    R0=DM(_sb_state + 32); R1=0; COMP(R0,R1); IF EQ JUMP _sb_block;
    R1=1; R0=R0-R1; DM(_sb_state + 32)=R0;
    JUMP _sb_exit;
_sb_early:
    R0=141; COMP(R4,R0); IF LT JUMP _sb_aborted;
    JUMP _sb_pad;
_sb_block:
    R5=LSHIFT R4 BY 1; R0=0x8422b9c8; R5=R5+R0;
    R7=DM(_sb_state + 20); R7=R7+R5; I2=R7;
    R7=DM(_sb_state + 24); R7=R7+R5; I3=R7;
    // L R uses both planes. L, R and (L+R)/2 each write just one.
    I0=0x25f180; I1=0x25f200;
    R15=DM(_sb_state + 36);
    // DT2 1.17 track buses: 16 pairs of 32 floats, before master effects.
    R0=LSHIFT R15 BY -2; R1=0; COMP(R0,R1); IF EQ JUMP _sb_channels;
    R1=17; COMP(R0,R1); IF EQ JUMP _sb_ext_input;
    R0=LSHIFT R0 BY 8; R1=0x252cf8; R0=R0+R1; I0=R0;
    R1=0x80; R0=R0+R1; I1=R0;
    JUMP _sb_channels;
_sb_ext_input:
    // OS 1.17 converts the codec receive half into 32 L then 32 R floats
    // before rendering. Read the current block independently of MAIN.
    I0=0x25f280; I1=0x25f300;
_sb_channels:
    R1=3; R15=R15 AND R1;
    R1=1; COMP(R15,R1); IF NE JUMP _sb_not_left;
    I1=I0;
_sb_not_left:
    R1=2; COMP(R15,R1); IF NE JUMP _sb_not_right;
    I0=I1;
_sb_not_right:
    R8=DM(_sb_state + 28); R8=R8-R4;
    R0=32; R8=MIN(R8,R0); R4=R4+R8;
    R9=1; R8=R8+R9; R8=LSHIFT R8 BY -1;
    R6=0x47000000; R12=0xffff; R10=0;
    R13=0x7fff; R14=0xffff8000;
    R5=DM(_sb_peak);
    R11=3; COMP(R15,R11); IF NE JUMP _sb_pair;
    R6=0x46800000; // 16384 instead of 32768, for (L + R) / 2.
_sb_pair:
    R0=DM(I0,M6); R1=DM(I0,M6);
    R2=DM(I1,M6); R3=DM(I1,M6);
    COMP(R15,R11); IF NE JUMP _sb_convert;
    F0=F0+F2; F1=F1+F3; R2=R0; R3=R1;
_sb_convert:
    F0=F0*F6; F1=F1*F6; F2=F2*F6; F3=F3*F6;
    R0=FIX F0; R1=FIX F1; R2=FIX F2; R3=FIX F3;
    R0=MIN(R0,R13); R0=MAX(R0,R14); R1=MIN(R1,R13); R1=MAX(R1,R14);
    R2=MIN(R2,R13); R2=MAX(R2,R14); R3=MIN(R3,R13); R3=MAX(R3,R14);
    // One stereo peak. Ignore the discarded sample in an odd final pair.
    R7=MAX(R0,R2); R5=MAX(R5,R7); R7=MIN(R0,R2); R7=R10-R7; R5=MAX(R5,R7);
    COMP(R8,R9); IF NE JUMP _sb_second;
    R7=R4 AND R9; COMP(R7,R10); IF NE JUMP _sb_pack;
_sb_second:
    R7=MAX(R1,R3); R5=MAX(R5,R7); R7=MIN(R1,R3); R7=R10-R7; R5=MAX(R5,R7);
_sb_pack:
    R0=R0 AND R12; R1=LSHIFT R1 BY 16; R0=R0 OR R1;
    R2=R2 AND R12; R3=LSHIFT R3 BY 16; R2=R2 OR R3;
    DM(I2,M6)=R0;
    R15=PASS R15; IF NE JUMP _sb_pair_done;
    DM(I3,M6)=R2;
_sb_pair_done:
    R8=R8-R9; COMP(R8,R10); IF GT JUMP _sb_pair;
    DM(_sb_peak)=R5;
    DM(_sb_state + 12)=R4;
    R0=DM(_sb_state + 28); COMP(R4,R0); IF LT JUMP _sb_exit;
_sb_pad:
    R5=LSHIFT R4 BY 1; R0=0x8422b9c8; R5=R5+R0;
    R7=DM(_sb_state + 20); R7=R7+R5; I2=R7;
    R7=DM(_sb_state + 24); R7=R7+R5; I3=R7;
    R0=1; R0=R4 AND R0; R1=0; COMP(R0,R1); IF EQ JUMP _sb_even;
    R1=2; R0=I2; R0=R0-R1; I2=R0; R0=I3; R0=R0-R1; I3=R0;
    R1=0xffff; R0=DM(I2,M5); R0=R0 AND R1; DM(I2,M6)=R0;
    R0=DM(I3,M5); R0=R0 AND R1; DM(I3,M6)=R0;
_sb_even:
    R0=0; R1=4; R2=1;
_sb_suffix:
    DM(I2,M6)=R0; DM(I3,M6)=R0;
    R1=R1-R2; COMP(R1,R0); IF GT JUMP _sb_suffix;
    R0=DM(_sb_state + 16); R0=LSHIFT R0 BY 5; R1=_ex_live; R0=R0+R1; I4=R0;
    R1=0x8422b9c8; R6=DM(_sb_state + 20); R7=DM(_sb_state + 24);
    R0=R6+R1; DM(I4,M6)=R0; R0=R7+R1; DM(I4,M6)=R0;
    DM(I4,M6)=R4; R0=48000; DM(I4,M6)=R0;
    R7=DM(_sb_mid);
    R0=1; DM(I4,M6)=R0; DM(I4,M6)=R6; DM(I4,M6)=R7;
    R0=0xfffffffe; R7=R7 AND R0;
    R0=DM(_sb_state); DM(I4,M5)=R0;
    // Reference DT2 1.17 curve 4, VEL/SRC 100, VOL/LEVEL 110.
    // 12.83x nominal, taper only above -1.8 dBFS at capture. The voice
    // applies a separate one-time trim for high default velocities.
    R0=DM(_sb_peak); R1=26624; R0=MAX(R0,R1);
    F0=FLOAT R0; R2=0x40000000; R3=0x48a6ca3d;
    F1=RECIPS F0;
    F5=F0*F1; F5=F2-F5; F1=F1*F5;
    F5=F0*F1; F5=F2-F5; F1=F1*F5;
    F1=F1*F3;
#ifdef SB_PROJECT_CAPACITY
    I4=_dv_buf_planes; R8=SB_GAIN_ROWS; R9=1;
#else
    I4=_dv_buf_planes; R8=32; R9=1;
#endif
_sb_find_free:
    R0=DM(I4,M5); R0=PASS R0; IF EQ JUMP _sb_install;
    R0=DM(I4,M6); R0=DM(I4,M6); R0=DM(I4,M6);
    R8=R8-R9; IF NE JUMP _sb_find_free;
    // Fail dry rather than overwrite any unrelated row.
    JUMP _sb_published;
_sb_install:
    R2=0x8422b9c8;
    R0=R6+R2; DM(I4,M6)=R0; R0=R7+R2; DM(I4,M6)=R0;
    DM(I4,M6)=R1;
    R0=DM(_dv_buf_active); R0=R0+R9; DM(_dv_buf_active)=R0;
#ifdef SB_PROJECT_CAPACITY
    R4=R6; R5=R7; R12=R8; R11=0;
// Both publishers serialize with capture. R4/R5 are validated plane
// offsets, R12 counts remaining gain rows and R11 selects the return.
// Preserve the other half of each word, including adjacent allocations.
// The voice checks the exact address in the row, so clearing that row
// also invalidates both hints without a second retirement handshake.
_sb_index_gain:
    R0=SB_GAIN_AFTER; R12=R0-R12; R14=R4; R15=2;
_sb_index_plane:
    R0=LSHIFT R14 BY -14; R0=LSHIFT R0 BY 2;
    R1=_dv_owner; R0=R0+R1; I1=R0;
    R3=DM(I1,M5); R0=8192; R1=R14 AND R0;
    IF EQ JUMP _sb_index_low;
    R1=0xffff; R3=R3 AND R1; R1=LSHIFT R12 BY 16;
    JUMP _sb_index_write;
_sb_index_low:
    R1=0xffff0000; R3=R3 AND R1; R1=R12;
_sb_index_write:
    R3=R3 OR R1; DM(I1,M5)=R3;
    R0=1; R14=R5; R15=R15-R0; IF NE JUMP _sb_index_plane;
    R11=PASS R11; IF NE JUMP _sb_restore_indexed;
#endif
_sb_published:
    R0=3; DM(_sb_state + 8)=R0;
    JUMP _sb_exit;
// PIN/UNPIN tags use bits 8..11 for 16 frozen rows and 0..1 for 4
// live rows. After the shift to the ACK word, bits 30..31 stay separate.
// Pin only an existing private header whose two planes, length and token
// agree with the CPU's stable idle snapshot. Never accept PCM addresses
// from a request as source data. Keep acknowledgements until the next pin.
_sb_pin:
    R1=0; COMP(R2,R1); IF EQ JUMP _sb_exit;
    R5=DM(I4,M6); R6=DM(I4,M6); R7=DM(I4,M6);
    R8=DM(I4,M6); R9=DM(I4,M6);
    R1=DM(_sb_state + 4); COMP(R5,R1); IF NE JUMP _sb_exit;
    R1=0xf03; R0=R9 AND R1; COMP(R0,R9); IF NE JUMP _sb_exit;
    R1=3; R0=R9 AND R1; R0=LSHIFT R0 BY 5;
    R1=_ex_live; R0=R0+R1; I4=R0;
    R1=LSHIFT R9 BY -8; R1=LSHIFT R1 BY 5;
    R0=_sb_pins; R1=R1+R0; I3=R1;
    R0=DM(I3,M5); R1=0; COMP(R0,R1); IF NE JUMP _sb_exit;
    R10=DM(I4,M6); R11=DM(I4,M6);
    R0=DM(I4,M6); COMP(R0,R8); IF NE JUMP _sb_exit;
    R12=DM(I4,M6); R1=48000; COMP(R12,R1); IF NE JUMP _sb_exit;
    R13=DM(I4,M6); R1=1; COMP(R13,R1); IF NE JUMP _sb_exit;
    R0=DM(I4,M6); COMP(R0,R6); IF NE JUMP _sb_exit;
    R0=DM(I4,M6); COMP(R0,R7); IF NE JUMP _sb_exit;
    R0=DM(I4,M5); COMP(R0,R2); IF NE JUMP _sb_exit;
    DM(I3,M6)=R10; DM(I3,M6)=R11; DM(I3,M6)=R8; DM(I3,M6)=R12;
    DM(I3,M6)=R13; DM(I3,M6)=R6; DM(I3,M6)=R7; DM(I3,M5)=R2;
    R0=LSHIFT R9 BY 16; R0=R0 OR R2;
    DM(_sb_pinned)=R5; DM(_sb_pinned + 4)=R0;
    JUMP _sb_exit;
// UNPIN has the same payload as PIN. Only drop an obsolete generation.
// Never dereference packet addresses. Restored pins have no live origin,
// so origin is a bounded reply tag, not part of the descriptor identity.
_sb_unpin:
#ifdef SB_PROJECT_RESIDENCY
_sb_check_frozen:
#endif
    R1=0; COMP(R2,R1); IF EQ JUMP _sb_exit;
    R1=0xffff; COMP(R2,R1); IF EQ JUMP _sb_exit;
    R5=DM(I4,M6); R6=DM(I4,M6); R7=DM(I4,M6);
    R8=DM(I4,M6); R9=DM(I4,M6);
    R5=PASS R5; IF EQ JUMP _sb_exit;
    R1=DM(_sb_state + 4); COMP(R5,R1); IF NE JUMP _sb_exit;
    R1=DM(_sb_state + 8); R0=2; COMP(R1,R0); IF EQ JUMP _sb_exit;
    R1=DM(_sb_restore + 4); R1=PASS R1; IF NE JUMP _sb_exit;
#ifdef SB_PROJECT_RESIDENCY
    R1=0x5348; COMP(R3,R1); IF EQ JUMP _sb_alias_tag;
#endif
    R1=0xf03; R0=R9 AND R1; COMP(R0,R9); IF NE JUMP _sb_exit;
    // While a token is live it could be frozen again or a late PIN could
    // republish it. Both capture and restore admit monotonically new tokens.
    R0=DM(_ex_live + 28); COMP(R0,R2); IF EQ JUMP _sb_exit;
    R0=DM(_ex_live + 60); COMP(R0,R2); IF EQ JUMP _sb_exit;
    R0=DM(_ex_live + 92); COMP(R0,R2); IF EQ JUMP _sb_exit;
    R0=DM(_ex_live + 124); COMP(R0,R2); IF EQ JUMP _sb_exit;
#ifdef SB_PROJECT_RESIDENCY
    JUMP _sb_frozen_geometry;
_sb_alias_tag:
    // Alias a saved F into a free resident descriptor. Both indices are
    // zero-based: (resident << 4) | F. Reject all excess bits before use.
    R1=DM(_ex_wait + 36); COMPU(R5,R1); IF LE JUMP _sb_exit;
    R1=DM(_ex_wait + 8); COMP(R2,R1); IF EQ JUMP _sb_exit;
    R14=R9; R0=LSHIFT R9 BY -4;
#ifdef SB_PROJECT_CAPACITY
    R1=SB_SAVED_ROWS;
#else
    R1=32;
#endif
    COMPU(R0,R1); IF GE JUMP _sb_exit;
    R0=LSHIFT R0 BY 5; R1=_sb_pins + 512; R0=R0+R1; I4=R0;
    R0=DM(I4,M5); R0=PASS R0; IF NE JUMP _sb_exit;
    // Use the same F index and exact source checks as ordinary UNPIN.
    R1=15; R9=R9 AND R1; R9=LSHIFT R9 BY 8;
_sb_frozen_geometry:
#endif
    // Check alignment and both plane bounds without adding untrusted sizes.
    R1=32; R10=R6-R1; R1=8191; R0=R10 AND R1; IF NE JUMP _sb_exit;
    R1=0x18800000; COMPU(R10,R1); IF GE JUMP _sb_exit;
    R0=R1-R10; R0=LSHIFT R0 BY -1;
    R1=0xfffffffe; R11=R7 AND R1;
    R11=R11-R6; COMPU(R11,R0); IF GT JUMP _sb_exit;
    R1=4095; R0=R11 AND R1; IF NE JUMP _sb_exit;
    R1=141; COMPU(R8,R1); IF LT JUMP _sb_exit;
    R1=1440000; COMPU(R8,R1); IF GT JUMP _sb_exit;
    R0=LSHIFT R8 BY 1; R1=1; R1=R7 AND R1;
    IF EQ JUMP _sb_frozen_size;
    R0=R8;
_sb_frozen_size:
    R1=48; R0=R0+R1; COMPU(R11,R0); IF LT JUMP _sb_exit;

    R1=LSHIFT R9 BY -8; R1=LSHIFT R1 BY 5;
    R0=_sb_pins; R1=R1+R0; I3=R1;
    R0=DM(7,I3); COMP(R0,R2); IF NE JUMP _sb_exit;
    R0=DM(5,I3); COMP(R0,R6); IF NE JUMP _sb_exit;
    R0=DM(6,I3); COMP(R0,R7); IF NE JUMP _sb_exit;
    R0=DM(2,I3); COMP(R0,R8); IF NE JUMP _sb_exit;
    R0=DM(3,I3); R1=48000; COMP(R0,R1); IF NE JUMP _sb_exit;
    R0=DM(4,I3); R1=1; COMP(R0,R1); IF NE JUMP _sb_exit;
    R1=_lv_pool_window; R0=R6+R1; R10=DM(I3,M5);
    COMP(R0,R10); IF NE JUMP _sb_exit;
    R0=R7+R1; R11=1; R11=R7 AND R11;
    IF EQ JUMP _sb_frozen_right;
    R0=R10;
_sb_frozen_right:
    R10=DM(1,I3); COMP(R0,R10); IF NE JUMP _sb_exit;
#ifdef SB_PROJECT_RESIDENCY
    R1=0x5348; COMP(R3,R1); IF EQ JUMP _sb_alias_publish;
#endif
    // Invalidate word zero first. Voice rows and PCM stay owned until the
    // separate retirement scan proves that the backing block is quiescent.
    R0=0; DM(I3,M5)=R0; DM(1,I3)=R0; DM(2,I3)=R0; DM(3,I3)=R0;
    DM(4,I3)=R0; DM(5,I3)=R0; DM(6,I3)=R0; DM(7,I3)=R0;
    R0=LSHIFT R9 BY 16; R0=R0 OR R2; R1=0x40000000; R0=R0 OR R1;
    DM(_sb_pinned)=R5; DM(_sb_pinned + 4)=R0;
    JUMP _sb_exit;
#ifdef SB_PROJECT_RESIDENCY
_sb_alias_publish:
    // Publish validity last. Preserve the F, its live BUF, the current
    // readers, gain and PCM. CF redirects routes only after this ACK and
    // can later send an ordinary UNPIN once the BUF has moved on.
    DM(1,I4)=R10; DM(2,I4)=R8; R0=48000; DM(3,I4)=R0;
    R0=1; DM(4,I4)=R0; DM(5,I4)=R6; DM(6,I4)=R7; DM(7,I4)=R2;
    R0=DM(I3,M5); DM(I4,M5)=R0;
    R0=LSHIFT R14 BY 16; R0=R0 OR R2; R1=0x20000000; R0=R0 OR R1;
    DM(_sb_pinned + 4)=R0; DM(_sb_pinned)=R5;
    JUMP _sb_exit;
#endif
_sb_aborted:
    R0=4; DM(_sb_state + 8)=R0;
_sb_exit:
    R0=DM(_lv_frame_save + 356); STKYY=R0;
    R0=DM(_lv_frame_save + 352); STKYX=R0;
    R0=DM(_lv_frame_save + 348); LCNTR=R0;
    R0=DM(_lv_frame_save + 340); MR2B=R0;
    R0=DM(_lv_frame_save + 336); MR1B=R0;
    R0=DM(_lv_frame_save + 332); MR0B=R0;
    R0=DM(_lv_frame_save + 328); MR2F=R0;
    R0=DM(_lv_frame_save + 324); MR1F=R0;
    R0=DM(_lv_frame_save + 320); MR0F=R0;
    R0=DM(_lv_frame_save + 316); B15=R0;
    R0=DM(_lv_frame_save + 312); B14=R0;
    R0=DM(_lv_frame_save + 308); B13=R0;
    R0=DM(_lv_frame_save + 304); B12=R0;
    R0=DM(_lv_frame_save + 300); B11=R0;
    R0=DM(_lv_frame_save + 296); B10=R0;
    R0=DM(_lv_frame_save + 292); B9=R0;
    R0=DM(_lv_frame_save + 288); B8=R0;
    R0=DM(_lv_frame_save + 284); B7=R0;
    R0=DM(_lv_frame_save + 280); B6=R0;
    R0=DM(_lv_frame_save + 276); B5=R0;
    R0=DM(_lv_frame_save + 272); B4=R0;
    R0=DM(_lv_frame_save + 268); B3=R0;
    R0=DM(_lv_frame_save + 264); B2=R0;
    R0=DM(_lv_frame_save + 260); B1=R0;
    R0=DM(_lv_frame_save + 256); B0=R0;
    R0=DM(_lv_frame_save + 252); L15=R0;
    R0=DM(_lv_frame_save + 248); L14=R0;
    R0=DM(_lv_frame_save + 244); L13=R0;
    R0=DM(_lv_frame_save + 240); L12=R0;
    R0=DM(_lv_frame_save + 236); L11=R0;
    R0=DM(_lv_frame_save + 232); L10=R0;
    R0=DM(_lv_frame_save + 228); L9=R0;
    R0=DM(_lv_frame_save + 224); L8=R0;
    R0=DM(_lv_frame_save + 220); L7=R0;
    R0=DM(_lv_frame_save + 216); L6=R0;
    R0=DM(_lv_frame_save + 212); L5=R0;
    R0=DM(_lv_frame_save + 208); L4=R0;
    R0=DM(_lv_frame_save + 204); L3=R0;
    R0=DM(_lv_frame_save + 200); L2=R0;
    R0=DM(_lv_frame_save + 196); L1=R0;
    R0=DM(_lv_frame_save + 192); L0=R0;
    R0=DM(_lv_frame_save + 188); M15=R0;
    R0=DM(_lv_frame_save + 184); M14=R0;
    R0=DM(_lv_frame_save + 180); M13=R0;
    R0=DM(_lv_frame_save + 176); M12=R0;
    R0=DM(_lv_frame_save + 172); M11=R0;
    R0=DM(_lv_frame_save + 168); M10=R0;
    R0=DM(_lv_frame_save + 164); M9=R0;
    R0=DM(_lv_frame_save + 160); M8=R0;
    R0=DM(_lv_frame_save + 156); M7=R0;
    R0=DM(_lv_frame_save + 152); M6=R0;
    R0=DM(_lv_frame_save + 148); M5=R0;
    R0=DM(_lv_frame_save + 144); M4=R0;
    R0=DM(_lv_frame_save + 140); M3=R0;
    R0=DM(_lv_frame_save + 136); M2=R0;
    R0=DM(_lv_frame_save + 132); M1=R0;
    R0=DM(_lv_frame_save + 128); M0=R0;
    R0=DM(_lv_frame_save + 124); I15=R0;
    R0=DM(_lv_frame_save + 120); I14=R0;
    R0=DM(_lv_frame_save + 116); I13=R0;
    R0=DM(_lv_frame_save + 112); I12=R0;
    R0=DM(_lv_frame_save + 108); I11=R0;
    R0=DM(_lv_frame_save + 104); I10=R0;
    R0=DM(_lv_frame_save + 100); I9=R0;
    R0=DM(_lv_frame_save + 96); I8=R0;
    R0=DM(_lv_frame_save + 92); I7=R0;
    R0=DM(_lv_frame_save + 88); I6=R0;
    R0=DM(_lv_frame_save + 84); I5=R0;
    R0=DM(_lv_frame_save + 80); I4=R0;
    R0=DM(_lv_frame_save + 76); I3=R0;
    R0=DM(_lv_frame_save + 72); I2=R0;
    R0=DM(_lv_frame_save + 68); I1=R0;
    R0=DM(_lv_frame_save + 64); I0=R0;
    R0=DM(_lv_frame_save + 60); R15=R0;
    R0=DM(_lv_frame_save + 56); R14=R0;
    R0=DM(_lv_frame_save + 52); R13=R0;
    R0=DM(_lv_frame_save + 48); R12=R0;
    R0=DM(_lv_frame_save + 44); R11=R0;
    R0=DM(_lv_frame_save + 40); R10=R0;
    R0=DM(_lv_frame_save + 36); R9=R0;
    R0=DM(_lv_frame_save + 32); R8=R0;
    R0=DM(_lv_frame_save + 28); R7=R0;
    R0=DM(_lv_frame_save + 24); R6=R0;
    R0=DM(_lv_frame_save + 20); R5=R0;
    R0=DM(_lv_frame_save + 16); R4=R0;
    R0=DM(_lv_frame_save + 12); R3=R0;
    R0=DM(_lv_frame_save + 8); R2=R0;
    R0=DM(_lv_frame_save + 4); R1=R0;
    R0=DM(_lv_frame_save + 344); MODE1=R0;
    NOP; NOP;
    R0=DM(_lv_frame_save + 364); ASTATY=R0;
    R0=DM(_lv_frame_save + 360); ASTATX=R0;
    R0=DM(_lv_frame_save);
    JUMP _lv_block_next;
_lv_lp0_event:
    R4=DM(_lv_request_tag);
    DM(_lv_event_save)=R0;
    R0=R1; DM(_lv_event_save + 4)=R0;
    R0=R2; DM(_lv_event_save + 8)=R0;
    R0=R3; DM(_lv_event_save + 12)=R0;
    R0=R4; DM(_lv_event_save + 16)=R0;
    R0=R5; DM(_lv_event_save + 20)=R0;
    R0=R6; DM(_lv_event_save + 24)=R0;
    R0=R7; DM(_lv_event_save + 28)=R0;
    R0=R8; DM(_lv_event_save + 32)=R0;
    R0=R9; DM(_lv_event_save + 36)=R0;
    R0=R10; DM(_lv_event_save + 40)=R0;
    R0=R11; DM(_lv_event_save + 44)=R0;
    R0=R12; DM(_lv_event_save + 48)=R0;
    R0=R13; DM(_lv_event_save + 52)=R0;
    R0=R14; DM(_lv_event_save + 56)=R0;
    R0=R15; DM(_lv_event_save + 60)=R0;
    R0=I0; DM(_lv_event_save + 64)=R0;
    R0=I1; DM(_lv_event_save + 68)=R0;
    R0=I2; DM(_lv_event_save + 72)=R0;
    R0=I3; DM(_lv_event_save + 76)=R0;
    R0=I4; DM(_lv_event_save + 80)=R0;
    R0=I5; DM(_lv_event_save + 84)=R0;
    R0=I6; DM(_lv_event_save + 88)=R0;
    R0=I7; DM(_lv_event_save + 92)=R0;
    R0=I8; DM(_lv_event_save + 96)=R0;
    R0=I9; DM(_lv_event_save + 100)=R0;
    R0=I10; DM(_lv_event_save + 104)=R0;
    R0=I11; DM(_lv_event_save + 108)=R0;
    R0=I12; DM(_lv_event_save + 112)=R0;
    R0=I13; DM(_lv_event_save + 116)=R0;
    R0=I14; DM(_lv_event_save + 120)=R0;
    R0=I15; DM(_lv_event_save + 124)=R0;
    R0=M0; DM(_lv_event_save + 128)=R0;
    R0=M1; DM(_lv_event_save + 132)=R0;
    R0=M2; DM(_lv_event_save + 136)=R0;
    R0=M3; DM(_lv_event_save + 140)=R0;
    R0=M4; DM(_lv_event_save + 144)=R0;
    R0=M5; DM(_lv_event_save + 148)=R0;
    R0=M6; DM(_lv_event_save + 152)=R0;
    R0=M7; DM(_lv_event_save + 156)=R0;
    R0=M8; DM(_lv_event_save + 160)=R0;
    R0=M9; DM(_lv_event_save + 164)=R0;
    R0=M10; DM(_lv_event_save + 168)=R0;
    R0=M11; DM(_lv_event_save + 172)=R0;
    R0=M12; DM(_lv_event_save + 176)=R0;
    R0=M13; DM(_lv_event_save + 180)=R0;
    R0=M14; DM(_lv_event_save + 184)=R0;
    R0=M15; DM(_lv_event_save + 188)=R0;
    R0=L0; DM(_lv_event_save + 192)=R0;
    R0=L1; DM(_lv_event_save + 196)=R0;
    R0=L2; DM(_lv_event_save + 200)=R0;
    R0=L3; DM(_lv_event_save + 204)=R0;
    R0=L4; DM(_lv_event_save + 208)=R0;
    R0=L5; DM(_lv_event_save + 212)=R0;
    R0=L6; DM(_lv_event_save + 216)=R0;
    R0=L7; DM(_lv_event_save + 220)=R0;
    R0=L8; DM(_lv_event_save + 224)=R0;
    R0=L9; DM(_lv_event_save + 228)=R0;
    R0=L10; DM(_lv_event_save + 232)=R0;
    R0=L11; DM(_lv_event_save + 236)=R0;
    R0=L12; DM(_lv_event_save + 240)=R0;
    R0=L13; DM(_lv_event_save + 244)=R0;
    R0=L14; DM(_lv_event_save + 248)=R0;
    R0=L15; DM(_lv_event_save + 252)=R0;
    R0=B0; DM(_lv_event_save + 256)=R0;
    R0=B1; DM(_lv_event_save + 260)=R0;
    R0=B2; DM(_lv_event_save + 264)=R0;
    R0=B3; DM(_lv_event_save + 268)=R0;
    R0=B4; DM(_lv_event_save + 272)=R0;
    R0=B5; DM(_lv_event_save + 276)=R0;
    R0=B6; DM(_lv_event_save + 280)=R0;
    R0=B7; DM(_lv_event_save + 284)=R0;
    R0=B8; DM(_lv_event_save + 288)=R0;
    R0=B9; DM(_lv_event_save + 292)=R0;
    R0=B10; DM(_lv_event_save + 296)=R0;
    R0=B11; DM(_lv_event_save + 300)=R0;
    R0=B12; DM(_lv_event_save + 304)=R0;
    R0=B13; DM(_lv_event_save + 308)=R0;
    R0=B14; DM(_lv_event_save + 312)=R0;
    R0=B15; DM(_lv_event_save + 316)=R0;
    R0=MR0F; DM(_lv_event_save + 320)=R0;
    R0=MR1F; DM(_lv_event_save + 324)=R0;
    R0=MR2F; DM(_lv_event_save + 328)=R0;
    R0=MR0B; DM(_lv_event_save + 332)=R0;
    R0=MR1B; DM(_lv_event_save + 336)=R0;
    R0=MR2B; DM(_lv_event_save + 340)=R0;
    R0=MODE1; DM(_lv_event_save + 344)=R0;
    R0=LCNTR; DM(_lv_event_save + 348)=R0;
    R0=STKYX; DM(_lv_event_save + 352)=R0;
    R0=STKYY; DM(_lv_event_save + 356)=R0;
    R0=ASTATX; DM(_lv_event_save + 360)=R0;
    R0=ASTATY; DM(_lv_event_save + 364)=R0;
    BIT CLR MODE1 0x200000; NOP; NOP;
    R0=R4; R1=SB_RESTORE_KEY; COMP(R0,R1); IF EQ JUMP _sb_restore_page;
    R0=R4; R1=0x534b4433; COMP(R0,R1); IF EQ JUMP _ex_request;
#ifdef SB_PROJECT_RESIDENCY
    // The historical laboratory pages have no owner or token. This
    // experiment publishes exclusively through MAIN, PIN and RESTORE.
    R0=R4; R1=0x534b4431; COMP(R0,R1); IF EQ JUMP _lv_event_returned;
    R1=0x534b4432; COMP(R0,R1); IF EQ JUMP _lv_event_returned;
#else
    R0=R4; R1=0x534b4431; COMP(R0,R1); IF EQ JUMP _ex_header;
    R1=0x534b4432; COMP(R0,R1); IF EQ JUMP _ex_snapshot;
#endif
    R0=R4; R1=0x534b5231; COMP(R0,R1); IF NE JUMP _lv_event_stock;
    M5=0; M6=1; M7=-1; M13=0; M14=1; M15=-1;
    L0=0; L1=0; L2=0; L3=0; L4=0; L5=0; L6=0; L7=0; L8=0; L9=0; L10=0; L11=0; L12=0; L13=0; L14=0; L15=0;
    I7=_lv_event_stack + 4080; I6=I7; R2=I6;
    CJUMP _lv_rb_latch (DB);
    DM(I7,M7)=R2;
    DM(I7,M7)=_lv_event_returned-1;
_lv_event_returned:
    R0=DM(_lv_event_save + 356); STKYY=R0;
    R0=DM(_lv_event_save + 352); STKYX=R0;
    R0=DM(_lv_event_save + 348); LCNTR=R0;
    R0=DM(_lv_event_save + 340); MR2B=R0;
    R0=DM(_lv_event_save + 336); MR1B=R0;
    R0=DM(_lv_event_save + 332); MR0B=R0;
    R0=DM(_lv_event_save + 328); MR2F=R0;
    R0=DM(_lv_event_save + 324); MR1F=R0;
    R0=DM(_lv_event_save + 320); MR0F=R0;
    R0=DM(_lv_event_save + 316); B15=R0;
    R0=DM(_lv_event_save + 312); B14=R0;
    R0=DM(_lv_event_save + 308); B13=R0;
    R0=DM(_lv_event_save + 304); B12=R0;
    R0=DM(_lv_event_save + 300); B11=R0;
    R0=DM(_lv_event_save + 296); B10=R0;
    R0=DM(_lv_event_save + 292); B9=R0;
    R0=DM(_lv_event_save + 288); B8=R0;
    R0=DM(_lv_event_save + 284); B7=R0;
    R0=DM(_lv_event_save + 280); B6=R0;
    R0=DM(_lv_event_save + 276); B5=R0;
    R0=DM(_lv_event_save + 272); B4=R0;
    R0=DM(_lv_event_save + 268); B3=R0;
    R0=DM(_lv_event_save + 264); B2=R0;
    R0=DM(_lv_event_save + 260); B1=R0;
    R0=DM(_lv_event_save + 256); B0=R0;
    R0=DM(_lv_event_save + 252); L15=R0;
    R0=DM(_lv_event_save + 248); L14=R0;
    R0=DM(_lv_event_save + 244); L13=R0;
    R0=DM(_lv_event_save + 240); L12=R0;
    R0=DM(_lv_event_save + 236); L11=R0;
    R0=DM(_lv_event_save + 232); L10=R0;
    R0=DM(_lv_event_save + 228); L9=R0;
    R0=DM(_lv_event_save + 224); L8=R0;
    R0=DM(_lv_event_save + 220); L7=R0;
    R0=DM(_lv_event_save + 216); L6=R0;
    R0=DM(_lv_event_save + 212); L5=R0;
    R0=DM(_lv_event_save + 208); L4=R0;
    R0=DM(_lv_event_save + 204); L3=R0;
    R0=DM(_lv_event_save + 200); L2=R0;
    R0=DM(_lv_event_save + 196); L1=R0;
    R0=DM(_lv_event_save + 192); L0=R0;
    R0=DM(_lv_event_save + 188); M15=R0;
    R0=DM(_lv_event_save + 184); M14=R0;
    R0=DM(_lv_event_save + 180); M13=R0;
    R0=DM(_lv_event_save + 176); M12=R0;
    R0=DM(_lv_event_save + 172); M11=R0;
    R0=DM(_lv_event_save + 168); M10=R0;
    R0=DM(_lv_event_save + 164); M9=R0;
    R0=DM(_lv_event_save + 160); M8=R0;
    R0=DM(_lv_event_save + 156); M7=R0;
    R0=DM(_lv_event_save + 152); M6=R0;
    R0=DM(_lv_event_save + 148); M5=R0;
    R0=DM(_lv_event_save + 144); M4=R0;
    R0=DM(_lv_event_save + 140); M3=R0;
    R0=DM(_lv_event_save + 136); M2=R0;
    R0=DM(_lv_event_save + 132); M1=R0;
    R0=DM(_lv_event_save + 128); M0=R0;
    R0=DM(_lv_event_save + 124); I15=R0;
    R0=DM(_lv_event_save + 120); I14=R0;
    R0=DM(_lv_event_save + 116); I13=R0;
    R0=DM(_lv_event_save + 112); I12=R0;
    R0=DM(_lv_event_save + 108); I11=R0;
    R0=DM(_lv_event_save + 104); I10=R0;
    R0=DM(_lv_event_save + 100); I9=R0;
    R0=DM(_lv_event_save + 96); I8=R0;
    R0=DM(_lv_event_save + 92); I7=R0;
    R0=DM(_lv_event_save + 88); I6=R0;
    R0=DM(_lv_event_save + 84); I5=R0;
    R0=DM(_lv_event_save + 80); I4=R0;
    R0=DM(_lv_event_save + 76); I3=R0;
    R0=DM(_lv_event_save + 72); I2=R0;
    R0=DM(_lv_event_save + 68); I1=R0;
    R0=DM(_lv_event_save + 64); I0=R0;
    R0=DM(_lv_event_save + 60); R15=R0;
    R0=DM(_lv_event_save + 56); R14=R0;
    R0=DM(_lv_event_save + 52); R13=R0;
    R0=DM(_lv_event_save + 48); R12=R0;
    R0=DM(_lv_event_save + 44); R11=R0;
    R0=DM(_lv_event_save + 40); R10=R0;
    R0=DM(_lv_event_save + 36); R9=R0;
    R0=DM(_lv_event_save + 32); R8=R0;
    R0=DM(_lv_event_save + 28); R7=R0;
    R0=DM(_lv_event_save + 24); R6=R0;
    R0=DM(_lv_event_save + 20); R5=R0;
    R0=DM(_lv_event_save + 16); R4=R0;
    R0=DM(_lv_event_save + 12); R3=R0;
    R0=DM(_lv_event_save + 8); R2=R0;
    R0=DM(_lv_event_save + 4); R1=R0;
    R0=DM(_lv_event_save + 344); MODE1=R0;
    NOP; NOP;
    R0=DM(_lv_event_save + 364); ASTATY=R0;
    R0=DM(_lv_event_save + 360); ASTATX=R0;
    R0=DM(_lv_event_save);
    JUMP _lv_event_rearm;
_lv_event_stock:
    R0=DM(_lv_event_save + 356); STKYY=R0;
    R0=DM(_lv_event_save + 352); STKYX=R0;
    R0=DM(_lv_event_save + 348); LCNTR=R0;
    R0=DM(_lv_event_save + 340); MR2B=R0;
    R0=DM(_lv_event_save + 336); MR1B=R0;
    R0=DM(_lv_event_save + 332); MR0B=R0;
    R0=DM(_lv_event_save + 328); MR2F=R0;
    R0=DM(_lv_event_save + 324); MR1F=R0;
    R0=DM(_lv_event_save + 320); MR0F=R0;
    R0=DM(_lv_event_save + 316); B15=R0;
    R0=DM(_lv_event_save + 312); B14=R0;
    R0=DM(_lv_event_save + 308); B13=R0;
    R0=DM(_lv_event_save + 304); B12=R0;
    R0=DM(_lv_event_save + 300); B11=R0;
    R0=DM(_lv_event_save + 296); B10=R0;
    R0=DM(_lv_event_save + 292); B9=R0;
    R0=DM(_lv_event_save + 288); B8=R0;
    R0=DM(_lv_event_save + 284); B7=R0;
    R0=DM(_lv_event_save + 280); B6=R0;
    R0=DM(_lv_event_save + 276); B5=R0;
    R0=DM(_lv_event_save + 272); B4=R0;
    R0=DM(_lv_event_save + 268); B3=R0;
    R0=DM(_lv_event_save + 264); B2=R0;
    R0=DM(_lv_event_save + 260); B1=R0;
    R0=DM(_lv_event_save + 256); B0=R0;
    R0=DM(_lv_event_save + 252); L15=R0;
    R0=DM(_lv_event_save + 248); L14=R0;
    R0=DM(_lv_event_save + 244); L13=R0;
    R0=DM(_lv_event_save + 240); L12=R0;
    R0=DM(_lv_event_save + 236); L11=R0;
    R0=DM(_lv_event_save + 232); L10=R0;
    R0=DM(_lv_event_save + 228); L9=R0;
    R0=DM(_lv_event_save + 224); L8=R0;
    R0=DM(_lv_event_save + 220); L7=R0;
    R0=DM(_lv_event_save + 216); L6=R0;
    R0=DM(_lv_event_save + 212); L5=R0;
    R0=DM(_lv_event_save + 208); L4=R0;
    R0=DM(_lv_event_save + 204); L3=R0;
    R0=DM(_lv_event_save + 200); L2=R0;
    R0=DM(_lv_event_save + 196); L1=R0;
    R0=DM(_lv_event_save + 192); L0=R0;
    R0=DM(_lv_event_save + 188); M15=R0;
    R0=DM(_lv_event_save + 184); M14=R0;
    R0=DM(_lv_event_save + 180); M13=R0;
    R0=DM(_lv_event_save + 176); M12=R0;
    R0=DM(_lv_event_save + 172); M11=R0;
    R0=DM(_lv_event_save + 168); M10=R0;
    R0=DM(_lv_event_save + 164); M9=R0;
    R0=DM(_lv_event_save + 160); M8=R0;
    R0=DM(_lv_event_save + 156); M7=R0;
    R0=DM(_lv_event_save + 152); M6=R0;
    R0=DM(_lv_event_save + 148); M5=R0;
    R0=DM(_lv_event_save + 144); M4=R0;
    R0=DM(_lv_event_save + 140); M3=R0;
    R0=DM(_lv_event_save + 136); M2=R0;
    R0=DM(_lv_event_save + 132); M1=R0;
    R0=DM(_lv_event_save + 128); M0=R0;
    R0=DM(_lv_event_save + 124); I15=R0;
    R0=DM(_lv_event_save + 120); I14=R0;
    R0=DM(_lv_event_save + 116); I13=R0;
    R0=DM(_lv_event_save + 112); I12=R0;
    R0=DM(_lv_event_save + 108); I11=R0;
    R0=DM(_lv_event_save + 104); I10=R0;
    R0=DM(_lv_event_save + 100); I9=R0;
    R0=DM(_lv_event_save + 96); I8=R0;
    R0=DM(_lv_event_save + 92); I7=R0;
    R0=DM(_lv_event_save + 88); I6=R0;
    R0=DM(_lv_event_save + 84); I5=R0;
    R0=DM(_lv_event_save + 80); I4=R0;
    R0=DM(_lv_event_save + 76); I3=R0;
    R0=DM(_lv_event_save + 72); I2=R0;
    R0=DM(_lv_event_save + 68); I1=R0;
    R0=DM(_lv_event_save + 64); I0=R0;
    R0=DM(_lv_event_save + 60); R15=R0;
    R0=DM(_lv_event_save + 56); R14=R0;
    R0=DM(_lv_event_save + 52); R13=R0;
    R0=DM(_lv_event_save + 48); R12=R0;
    R0=DM(_lv_event_save + 44); R11=R0;
    R0=DM(_lv_event_save + 40); R10=R0;
    R0=DM(_lv_event_save + 36); R9=R0;
    R0=DM(_lv_event_save + 32); R8=R0;
    R0=DM(_lv_event_save + 28); R7=R0;
    R0=DM(_lv_event_save + 24); R6=R0;
    R0=DM(_lv_event_save + 20); R5=R0;
    R0=DM(_lv_event_save + 16); R4=R0;
    R0=DM(_lv_event_save + 12); R3=R0;
    R0=DM(_lv_event_save + 8); R2=R0;
    R0=DM(_lv_event_save + 4); R1=R0;
    R0=DM(_lv_event_save + 344); MODE1=R0;
    NOP; NOP;
    R0=DM(_lv_event_save + 364); ASTATY=R0;
    R0=DM(_lv_event_save + 360); ASTATX=R0;
    R0=DM(_lv_event_save);
    JUMP _lv_event_next;

// Protocol state is read on the first audio frame: load explicit zeros.
// The last nine words retain a complete CLOSE header for retransmission.
.PKDATA _lv_rb_state, 164;
.PKBSS _lv_frame_save, 400;
.PKBSS _lv_event_save, 400;
.PKBSS _lv_frame_stack, 4096;
.PKBSS _lv_event_stack, 4096;

.SECTION/PM seg_pmco;
.GLOBAL _ex_private;
.EXTERN _ex_default;
.EXTERN _ex_copy;
// At the stock fallback all valid stock indices have already branched away.
// R2 is scratch here. All five copy words are already in reader units.
_ex_private:
    R2=0x401; COMP(R4,R2); IF LT JUMP _sb_fallback;
    R2=0x404; COMP(R4,R2); IF GT JUMP _sb_frozen;
    R2=0x401; R2=R4-R2; R2=LSHIFT R2 BY 5;
    I4=_ex_live; R0=I4; R0=R0+R2; I4=R0;
    R2=DM(I4,M5); R2=PASS R2; IF NE JUMP _ex_copy;
    JUMP _sb_fallback;
_sb_frozen:
#ifdef SB_PROJECT_RESIDENCY
    // F1..F16 retain their normal codes. Resident rows start at 0x415.
#ifdef SB_PROJECT_CAPACITY
#ifdef SB_PROJECT_WIDE_ROUTES
    // Lookup fixture only. Keep the 16 volatile rows ahead of all 1,024 files.
    R2=0x814; COMP(R4,R2); IF GT JUMP _sb_fallback;
#else
    R2=SB_LAST_SOURCE; COMP(R4,R2); IF GT JUMP _sb_fallback;
#endif
#else
    R2=0x434; COMP(R4,R2); IF GT JUMP _sb_fallback;
#endif
#else
    R2=0x414; COMP(R4,R2); IF GT JUMP _sb_fallback;
#endif
    R2=0x405; R2=R4-R2; R2=LSHIFT R2 BY 5;
    I4=_sb_pins; R0=I4; R0=R0+R2; I4=R0;
    R2=DM(I4,M5); R2=PASS R2; IF NE JUMP _ex_copy;
_sb_fallback:
    R2=0x14; JUMP _ex_default;
_ex_header:
    R0=DM(0x268260); R1=4; COMPU(R0,R1); IF GE JUMP _lv_event_returned;
    R0=LSHIFT R0 BY 5; R1=_ex_live; R0=R0+R1; I4=R0;
    R0=DM(0x268244); DM(I4,M6)=R0;
    R0=DM(0x268248); DM(I4,M6)=R0;
    R0=DM(0x26824c); DM(I4,M6)=R0;
    R0=DM(0x268250); DM(I4,M6)=R0;
    R0=DM(0x268254); DM(I4,M6)=R0;
    R0=DM(0x268258); DM(I4,M6)=R0;
    R0=DM(0x26825c); DM(I4,M6)=R0;
    JUMP _lv_event_returned;
_ex_snapshot:
    R0=DM(0x268244); DM(_ex_pin + 0)=R0;
    R0=DM(0x268248); DM(_ex_pin + 4)=R0;
    R0=DM(0x26824c); DM(_ex_pin + 8)=R0;
    R0=DM(0x268250); DM(_ex_pin + 12)=R0;
    R0=DM(0x268254); DM(_ex_pin + 16)=R0;
    R0=DM(0x268258); DM(_ex_pin + 20)=R0;
    R0=DM(0x26825c); DM(_ex_pin + 24)=R0;
    JUMP _lv_event_returned;
.PKDATA _ex_live, 128;
.PKDATA _sb_state, 40;
.PKDATA _sb_ring, 4;
.PKDATA _ex_pin, 32;
#ifdef SB_PROJECT_RESIDENCY
#ifdef SB_PROJECT_CAPACITY
#ifdef SB_PROJECT_WIDE_ROUTES
.PKDATA _sb_pins, 33280;
#else
.PKDATA _sb_pins, SB_PIN_BYTES;
#endif
#else
.PKDATA _sb_pins, 1536;
#endif
#else
.PKDATA _sb_pins, 512;
#endif
.PKDATA _sb_pinned, 8;

.SECTION/PM seg_pmco;
_ex_request:
#ifdef SB_PROJECT_RESIDENCY
#include "dsp/drain.inc"
#endif
    R0=0; DM(_ex_wait)=R0;
    DM(_ex_wait + 20)=R0; DM(_ex_wait + 24)=R0; DM(_ex_wait + 28)=R0; DM(_ex_wait + 32)=R0;
    R0=DM(0x268248); DM(_ex_wait + 4)=R0;
    R0=DM(0x26824c); DM(_ex_wait + 8)=R0;
    R0=DM(0x268250); DM(_ex_wait + 12)=R0;
    R0=DM(0x268254); DM(_ex_wait + 16)=R0;
    R0=DM(0x268244); DM(_ex_wait)=R0;
    JUMP _lv_event_returned;
.PKDATA _ex_wait, 40;
#include "dsp/restore.inc"

// One-shot audition of an existing RAM descriptor. Never chase wire addresses.
// Command carries token, project epoch, row, frame count and a unique play ID.
// Require a matching command on every block. Stop drops it. No reader keeps
// a sample pointer across blocks. The master sees one block of floats only.
.PKDATA _sb_cue_id, 4;
.PKDATA _sb_cue_pos, 4;
.PKDATA _sb_cue_ack, 4;
.PKDATA _sb_cue_ready, 4;
.PKDATA _sb_cue_block, 256;
.GLOBAL _sb_cue_master;
.EXTERN _sb_master_buf;
.EXTERN _sb_converter;
.SECTION/PM seg_pmco;
_sb_trim_frame:
#ifdef SB_PROJECT_RESIDENCY
    // An active recorder can share this frame with a kit change. Its token
    // occupies the command's low half and its epoch follows the trim words.
    R10=R2;
#endif
    // Four tracks per word. All entries are attenuation in 1/256 units.
    I3=_dv_buf_trim; R4=4; R1=255; R5=1;
_sb_trim_next:
    R0=DM(I4,M6);
    R2=R0 AND R1; DM(I3,M6)=R2; R0=LSHIFT R0 BY -8;
    R2=R0 AND R1; DM(I3,M6)=R2; R0=LSHIFT R0 BY -8;
    R2=R0 AND R1; DM(I3,M6)=R2; R0=LSHIFT R0 BY -8;
    DM(I3,M6)=R0;
    R4=R4-R5; IF NE JUMP _sb_trim_next;
#ifdef SB_PROJECT_RESIDENCY
    R10=PASS R10; IF EQ JUMP _sb_exit;
    R0=DM(_sb_state); COMP(R10,R0); IF NE JUMP _sb_exit;
    R0=DM(_sb_state + 4); R5=DM(I4,M5); COMP(R5,R0); IF NE JUMP _sb_exit;
    R0=DM(_sb_state + 8); R1=2; COMP(R0,R1); IF NE JUMP _sb_exit;
    R3=0x5341; JUMP _sb_count;
#else
    JUMP _sb_exit;
#endif
_sb_cue:
    R5=DM(I4,M6); R6=DM(I4,M6); R7=DM(I4,M6); R8=DM(I4,M6);
    R0=DM(_sb_cue_id); COMPU(R8,R0); IF LT JUMP _sb_exit;
    IF EQ JUMP _sb_cue_current;
    DM(_sb_cue_id)=R8; R0=0; DM(_sb_cue_pos)=R0;
_sb_cue_current:
    R0=DM(_sb_cue_ack);
    R1=0x7fffffff; R0=R0 AND R1; COMP(R8,R0); IF EQ JUMP _sb_exit;
    R0=DM(_sb_state + 4); COMP(R5,R0); IF NE JUMP _sb_cue_error;
    R0=DM(_sb_state + 8); R1=2; COMP(R0,R1); IF EQ JUMP _sb_cue_error;
    R0=20; COMPU(R6,R0); IF GE JUMP _sb_cue_error;
    R1=4; COMP(R6,R1); IF LT JUMP _sb_cue_live;
    R6=R6-R1; R0=_sb_pins; JUMP _sb_cue_read;
_sb_cue_live:
    R0=_ex_live;
_sb_cue_read:
    R1=LSHIFT R6 BY 5; R0=R0+R1; I4=R0;
    R10=DM(I4,M6); R11=DM(I4,M6);
    R0=DM(I4,M6); COMP(R7,R0); IF NE JUMP _sb_cue_error;
    R0=141; COMPU(R7,R0); IF LT JUMP _sb_cue_error;
    R0=1440000; COMPU(R7,R0); IF GT JUMP _sb_cue_error;
    R0=DM(I4,M6); R1=48000; COMP(R0,R1); IF NE JUMP _sb_cue_error;
    R0=DM(I4,M6); R1=1; COMP(R0,R1); IF NE JUMP _sb_cue_error;
    R12=DM(I4,M6); R13=DM(I4,M6);
    R0=DM(I4,M5); COMP(R0,R2); IF NE JUMP _sb_cue_error;
    R0=8191; R1=32; R3=R12 AND R0; COMP(R3,R1); IF NE JUMP _sb_cue_error;
    R0=0xfffffffe; R14=R13 AND R0; R0=4095; R3=R14 AND R0;
    COMP(R3,R1); IF NE JUMP _sb_cue_error;
    R0=0x18800000; COMPU(R14,R0); IF GE JUMP _sb_cue_error;
    COMPU(R12,R14); IF GE JUMP _sb_cue_error;
    R3=R14-R12; R0=R0-R14; R0=R0+R1; COMPU(R3,R0); IF GT JUMP _sb_cue_error;
    R1=LSHIFT R7 BY 1; COMP(R13,R14); IF EQ JUMP _sb_cue_size;
    R1=R7; R13=R12;
_sb_cue_size:
    R0=48; R1=R1+R0; COMPU(R3,R1); IF LT JUMP _sb_cue_error;
    R1=0x8422b9c8; R0=R12+R1; COMP(R0,R10); IF NE JUMP _sb_cue_error;
    R0=R13+R1; COMP(R0,R11); IF NE JUMP _sb_cue_error;
    R4=DM(_sb_cue_pos); COMPU(R4,R7); IF GE JUMP _sb_cue_error;
    R0=LSHIFT R4 BY 1; R10=R10+R0; R11=R11+R0; I0=R10; I1=R11;
    I2=_sb_cue_block; I3=_sb_cue_block + 128;
    // Both planes have a cleared suffix shorter than a DSP block. Never
    // read a full block for the tail. Odd final words already have zero high.
    R9=R7-R4; R0=32; R9=MIN(R9,R0); R4=R4+R9;
    R1=1; R9=R9+R1; R9=LSHIFT R9 BY -1;
    R0=16; R6=R0-R9;
    R14=0xffff0000; R15=0x30000000;
_sb_cue_pairs:
    R0=DM(I0,M6); R3=DM(I1,M6);
    R2=LSHIFT R0 BY 16; R0=R0 AND R14;
    F2=FLOAT R2; F0=FLOAT R0; F2=F2*F15; F0=F0*F15;
    DM(I2,M6)=R2; DM(I2,M6)=R0;
    R2=LSHIFT R3 BY 16; R3=R3 AND R14;
    F2=FLOAT R2; F3=FLOAT R3; F2=F2*F15; F3=F3*F15;
    DM(I3,M6)=R2; DM(I3,M6)=R3;
    R9=R9-R1; IF NE JUMP _sb_cue_pairs;
    R0=0; COMP(R6,R0); IF EQ JUMP _sb_cue_staged;
_sb_cue_tail:
    DM(I2,M6)=R0; DM(I2,M6)=R0;
    DM(I3,M6)=R0; DM(I3,M6)=R0;
    R6=R6-R1; IF NE JUMP _sb_cue_tail;
_sb_cue_staged:
    DM(_sb_cue_ready)=R8; DM(_sb_cue_pos)=R4;
    COMP(R4,R7); IF LT JUMP _sb_exit;
    DM(_sb_cue_ack)=R8; JUMP _sb_exit;
_sb_cue_error:
    R0=0x80000000; R0=R0 OR R8; DM(_sb_cue_ack)=R0;
    JUMP _sb_exit;

// The final stereo output has already passed through the master chain.
// Only r0-r3 and i4 are scratch. Consume each staged block exactly once.
_sb_cue_master:
    R0=DM(_sb_cue_ready); R0=PASS R0; IF EQ JUMP _sb_converter;
    R0=0; DM(_sb_cue_ready)=R0;
    R2=_sb_cue_block; R3=_sb_master_buf;
_sb_cue_mix:
    I4=R2; R0=DM(I4,M5); I4=R3; R1=DM(I4,M5);
    F0=F0+F1; R1=0x3f7fffff; F0=CLIP F0 BY F1;
    DM(I4,M5)=R0; R1=4; R2=R2+R1; R3=R3+R1;
    R0=_sb_cue_block + 256; COMP(R2,R0); IF NE JUMP _sb_cue_mix;
    JUMP _sb_converter;
