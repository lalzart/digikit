.EXTERN _sb_cue_ack;
.EXTERN _sb_state;
.EXTERN _dv_buf_planes;
.EXTERN _dv_buf_active;
.EXTERN _ex_wait;
.EXTERN _ex_pin;
.EXTERN _sb_pinned;
.EXTERN _sb_pins;
.EXTERN _ex_live;
// Relocatable assembly port of dt2-machine-lab's own readback algorithm.
// Algorithm reference: readback-reference.c. Native tables resolve through
// devices/fw; state and stacks are placed by patchkit, with no fixed L2 cave.
// Requires patchkit's immediate-symbol addend correction: each field offset
// below must survive assembly as a relocation addend, not resolve to the base.
#include "readback_protocol.h"
#ifdef SB_PROJECT_CAPACITY
#include "dsp/project-capacity.inc"
#endif
#include "dk_dt2_reply.inc"
.EXTERN _lv_rb_state;
.EXTERN _lv_request_tag;
.EXTERN _lv_slot_table;
.EXTERN _lv_pool_window;
.EXTERN _lv_reply_a;
.EXTERN _lv_reply_b;
.SECTION/PM seg_pmco;
.GLOBAL _lv_rb_latch;
.GLOBAL _lv_rb_emit;
_lv_rb_valid_header:
    I7=MODIFY (I7,-0xB)(NW);
    DM (-0x3,I6)=R9;
    I4=I6;
    I4=MODIFY (I4,0x1)(NW);
    R1=DM (I4,M5);
    I4=I6;
    I4=MODIFY (I4,0x2)(NW);
    R3=DM (I4,M5);
    I4=I6;
    I4=MODIFY (I4,0x3)(NW);
    R5=DM (I4,M5);
    R6 = _lv_slot_table;
    R7 = 0x14;
    R9 = R4 * R7 (SSI);
.NOCOMPRESS;
    R7 = R6 + R9;
.COMPRESS;
    DM (-0x4,I6)=R7;
    R6 = 0x0;
    COMP (R4,R6) , DM (-0x9,I6)=R1;
    DM (-0xA,I6)=R3;
    DM (-0xB,I6)=R5;
    IF EQ JUMP _lv_L_branch_valid_header_1;
    R1 = PASS R4;
    R3 = 0x3FF;
    COMPU (R1,R3);
    IF GT JUMP _lv_L_branch_valid_header_1;
    R1 = PASS R8;
    R3 = 0x400;
    COMPU (R1,R3);
    IF LT JUMP _lv_L_branch_valid_header_1;
    R1 = PASS R12;
    R3 = 0x0;
    COMP (R1,R3);
    IF NE JUMP _lv_L_branch_valid_header_0;
_lv_L_branch_valid_header_1:
    R1 = 0x0;
    R0 = PASS R1;
    R9=DM (-0x3,I6);
    I7=MODIFY (I7,0xB)(NW);
    I12=DM (M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
_lv_L_branch_valid_header_0:
    R1 = PASS R8;
    R3 = 0x400;
    R5 = R1 - R3;
    DM (-0x5,I6)=R5;
    R1 = 0x19000000;
    COMPU (R5,R1);
    IF GE JUMP _lv_L_branch_valid_header_3;
    R1 = PASS R12;
    R3 = 0x19000000;
    R5=DM (-0x5,I6);
    R6 = R3 - R5;
    COMPU (R1,R6);
    IF LE JUMP _lv_L_branch_valid_header_2;
_lv_L_branch_valid_header_3:
    R1 = 0x0;
    R0 = PASS R1;
    R9=DM (-0x3,I6);
    I7=MODIFY (I7,0xB)(NW);
    I12=DM (M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
_lv_L_branch_valid_header_2:
    R1=DM (-0x5,I6);
.NOCOMPRESS;
    R3 = R1 + R12;
.COMPRESS;
    DM (-0x6,I6)=R3;
    R1=DM (-0x4,I6);
    I4=R1;
    R3=DM (I4,M5);
    DM (-0x7,I6)=R3;
    R3 = 0x4;
.NOCOMPRESS;
    R5 = R1 + R3;
.COMPRESS;
    I4=R5;
    R1=DM (I4,M5);
    DM (-0x8,I6)=R1;
    R1 = 0x0;
    R3=DM (-0x9,I6);
    COMP (R3,R1) , DM (-0x9,I6)=R3;
    IF EQ JUMP _lv_L_branch_valid_header_5;
    R3=DM (-0x9,I6);
    R1 = PASS R3;
    R5 = 0x1;
    R6 = R1 AND R5;
    R1 = 0x0;
    COMP (R6,R1) , DM (-0x9,I6)=R3;
    IF NE JUMP _lv_L_branch_valid_header_5;
    R3=DM (-0xA,I6);
    R1 = PASS R3;
    R5 = 0xBB80;
    COMPU (R1,R5) , DM (-0xA,I6)=R3;
    IF NE JUMP _lv_L_branch_valid_header_5;
    R3=DM (-0xB,I6);
    R1 = PASS R3;
    R5 = 0x1;
    COMPU (R1,R5) , DM (-0xB,I6)=R3;
    IF LE JUMP _lv_L_branch_valid_header_4;
_lv_L_branch_valid_header_5:
    R1 = 0x0;
    R0 = PASS R1;
    R9=DM (-0x3,I6);
    I7=MODIFY (I7,0xB)(NW);
    I12=DM (M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
_lv_L_branch_valid_header_4:
    R1=DM (-0x4,I6);
    R3 = 0x8;
.NOCOMPRESS;
    R5 = R1 + R3;
.COMPRESS;
    I4=R5;
    R1=DM (I4,M5);
    R3=DM (-0x9,I6);
    COMPU (R1,R3) , DM (-0x9,I6)=R3;
    IF NE JUMP _lv_L_branch_valid_header_7;
    R1=DM (-0x4,I6);
    R3 = 0xC;
.NOCOMPRESS;
    R5 = R1 + R3;
.COMPRESS;
    I4=R5;
    R1=DM (I4,M5);
    R3=DM (-0xA,I6);
    COMPU (R1,R3);
    IF NE JUMP _lv_L_branch_valid_header_7;
    R1 = _lv_slot_table;
    R3 = 0x14;
    R5 = R4 * R3 (SSI);
.NOCOMPRESS;
    R3 = R1 + R5;
.COMPRESS;
    R1 = 0x10;
.NOCOMPRESS;
    R5 = R3 + R1;
.COMPRESS;
    R1 = -0x4;
    R3 = R5 AND R1;
    I4=R3;
    R1=DM (I4,M5);
    R3 = 0x3;
    R6 = R5 AND R3;
    R5 = LSHIFT R6 BY R3;
    R3 = -R5;
    R5 = LSHIFT R1 BY R3;
    R1 = 0xFF;
    R3 = R5 AND R1;
    R1=DM (-0xB,I6);
    COMPU (R3,R1) , DM (-0xB,I6)=R1;
    IF EQ JUMP _lv_L_branch_valid_header_6;
_lv_L_branch_valid_header_7:
    R1 = 0x0;
    R0 = PASS R1;
    R9=DM (-0x3,I6);
    I7=MODIFY (I7,0xB)(NW);
    I12=DM (M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
_lv_L_branch_valid_header_6:
    R1=DM (-0x7,I6);
    R3=DM (-0x5,I6);
    COMPU (R1,R3);
    IF LT JUMP _lv_L_branch_valid_header_9;
    R1=DM (-0x7,I6);
    R3=DM (-0x6,I6);
    COMPU (R1,R3);
    IF GE JUMP _lv_L_branch_valid_header_9;
    R3=DM (-0x9,I6);
    R1 = PASS R3 , R5=DM (-0x6,I6);
    R6=DM (-0x7,I6);
    R7 = R5 - R6;
    COMPU (R1,R7) , DM (-0x9,I6)=R3;
    IF LE JUMP _lv_L_branch_valid_header_8;
_lv_L_branch_valid_header_9:
    R1 = 0x0;
    R0 = PASS R1;
    R9=DM (-0x3,I6);
    I7=MODIFY (I7,0xB)(NW);
    I12=DM (M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
_lv_L_branch_valid_header_8:
    R3=DM (-0xB,I6);
    R1 = PASS R3;
    R3 = 0x0;
    COMP (R1,R3);
    IF EQ JUMP _lv_L_branch_valid_header_10;
    R1=DM (-0x8,I6);
    R3=DM (-0x5,I6);
    COMPU (R1,R3);
    IF LT JUMP _lv_L_branch_valid_header_11;
    R1=DM (-0x8,I6);
    R3=DM (-0x6,I6);
    COMPU (R1,R3);
    IF GE JUMP _lv_L_branch_valid_header_11;
    R3=DM (-0x9,I6);
    R1 = PASS R3;
    R3=DM (-0x6,I6);
    R5=DM (-0x8,I6);
    R6 = R3 - R5;
    COMPU (R1,R6);
    IF LE JUMP _lv_L_branch_valid_header_10;
_lv_L_branch_valid_header_11:
    R1 = 0x0;
    R0 = PASS R1;
    R9=DM (-0x3,I6);
    I7=MODIFY (I7,0xB)(NW);
    I12=DM (M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
_lv_L_branch_valid_header_10:
    R1 = 0x1;
    R0 = PASS R1;
    R9=DM (-0x3,I6);
    I7=MODIFY (I7,0xB)(NW);
    I12=DM (M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
// R4 points at request word 0, either the incoming page or its committed copy.
// On success R0=1, R6/R7 are checked pool-relative plane offsets. No reads of
// PCM here. Never resolve a live buffer or a native slot on the pin path.
_lv_rb_valid_pin:
    I4=R4;
    R0=0;
    R1=DM(5,I4); COMP(R1,R0); IF NE JUMP _lv_rb_pin_return;
    R1=DM(2,I4); R2=DM(_sb_state + 4);
    COMP(R1,R2); IF NE JUMP _lv_rb_pin_return;
    R1=DM(14,I4); R2=0xffff; R5=R1 AND R2;
    COMP(R5,R0); IF EQ JUMP _lv_rb_pin_return;
    COMP(R5,R2); IF EQ JUMP _lv_rb_pin_return;
    R1=LSHIFT R1 BY -16; R2=16;
    COMPU(R1,R2); IF GE JUMP _lv_rb_pin_return;
    R1=LSHIFT R1 BY 5; R2=_sb_pins; R1=R1+R2; I3=R1;

    // A block starts 1024 bytes before its recorder address. Bound the
    // entire allocation before deriving either plane, including guard space.
    R6=DM(6,I4); R1=1024; COMPU(R6,R1); IF LT JUMP _lv_rb_pin_return;
    R6=R6-R1; R4=DM(7,I4);
    R1=R6 OR R4; R2=8191; R1=R1 AND R2; IF NE JUMP _lv_rb_pin_return;
    R1=0x18800000; COMPU(R6,R1); IF GE JUMP _lv_rb_pin_return;
    R1=R1-R6; COMPU(R4,R1); IF GT JUMP _lv_rb_pin_return;
    R3=DM(8,I4); R1=282; COMPU(R3,R1); IF LT JUMP _lv_rb_pin_return;
    R1=0x2bf200; COMPU(R3,R1); IF GT JUMP _lv_rb_pin_return;
    R1=1; R2=R3 AND R1; IF NE JUMP _lv_rb_pin_return;
    R2=DM(10,I4); COMPU(R2,R1); IF GT JUMP _lv_rb_pin_return;
    R1=48000; R2=DM(9,I4); COMP(R2,R1); IF NE JUMP _lv_rb_pin_return;
    R2=DM(10,I4); R1=LSHIFT R3 BY R2; R2=96; R1=R1+R2;
    COMPU(R4,R1); IF LT JUMP _lv_rb_pin_return;
    R1=32; R6=R6+R1; R7=LSHIFT R4 BY -1; R7=R7+R6;

    // Check all eight words of the descriptor published by _sb_pin.
    R1=_lv_pool_window; R2=R1+R6; R4=DM(I3,M6);
    COMP(R4,R2); IF NE JUMP _lv_rb_pin_return;
    R4=DM(10,I4); R4=PASS R4; IF EQ JUMP _lv_rb_pin_right;
    R2=R1+R7;
_lv_rb_pin_right:
    R4=DM(I3,M6); COMP(R4,R2); IF NE JUMP _lv_rb_pin_return;
    R2=LSHIFT R3 BY -1; R4=DM(I3,M6); COMP(R4,R2); IF NE JUMP _lv_rb_pin_return;
    R2=48000; R4=DM(I3,M6); COMP(R4,R2); IF NE JUMP _lv_rb_pin_return;
    R2=1; R4=DM(I3,M6); COMP(R4,R2); IF NE JUMP _lv_rb_pin_return;
    R4=DM(I3,M6); COMP(R4,R6); IF NE JUMP _lv_rb_pin_return;
    R4=DM(10,I4); R1=1; R1=R1-R4; R1=R7 OR R1;
    R4=DM(I3,M6); COMP(R4,R1); IF NE JUMP _lv_rb_pin_return;
    R4=DM(I3,M5); COMP(R4,R5); IF NE JUMP _lv_rb_pin_return;
    R0=1;
_lv_rb_pin_return:
    I12=DM(M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;

.GLOBAL _lv_rb_latch;
_lv_rb_latch:
    I7=MODIFY (I7,-0x17)(NW);
    DM (-0x3,I6)=R8;
    DM (-0x4,I6)=R12;
    R1 = (_lv_request_tag + 20);
    I4=R1;
    R1=DM (I4,M5);
    DM (-0x6,I6)=R1;
    R1 = (_lv_request_tag + 48);
    I4=R1;
    R1=DM (I4,M5);
    DM (-0x7,I6)=R1;
    R1 = (_lv_request_tag + 52);
    I4=R1;
    R1=DM (I4,M5);
    DM (-0x8,I6)=R1;
    R1 = (_lv_request_tag + 36);
    I4=R1;
    R1=DM (I4,M5);
    DM (-0x9,I6)=R1;
    R1 = (_lv_request_tag + 44);
    I4=R1;
    R1=DM (I4,M5);
    DM (-0xA,I6)=R1;
    // Reserve word 14 for PIN_READ. Ordinary reads and CLOSE must leave
    // it zero, and every operation shares the serial and framing checks.
    R1=DM(_lv_request_tag + 4); R3=RB_MAGIC;
    COMP(R1,R3); IF NE JUMP _lv_L_branch_readback_latch_3;
    R1=DM(_lv_request_tag + 64); R3=RB_MARKER;
    COMP(R1,R3); IF NE JUMP _lv_L_branch_readback_latch_3;
    R1=DM(_lv_request_tag + 56); R3=DM(-0x6,I6); R3=NOT R3;
    COMP(R1,R3); IF NE JUMP _lv_L_branch_readback_latch_3;
    R1=DM(_lv_request_tag + 8); R3=RB_PIN_READ;
    COMP(R1,R3); IF EQ JUMP _lv_rb_opcode_ok;
    R3=1; R1=R1-R3; COMPU(R1,R3); IF GT JUMP _lv_L_branch_readback_latch_3;
    R1=DM(_lv_request_tag + 60); R3=0;
    COMP(R1,R3); IF NE JUMP _lv_L_branch_readback_latch_3;
_lv_rb_opcode_ok:
    R1=0; DM(-0xC,I6)=R1;
    R1 = (_lv_request_tag + 12);
    I4=R1;
    R1=DM (I4,M5);
    R3 = 0x0;
    COMP (R1,R3);
    IF EQ JUMP _lv_L_branch_readback_latch_3;
    R1=DM (-0x6,I6);
    R3 = 0x0;
    COMP (R1,R3);
    IF EQ JUMP _lv_L_branch_readback_latch_3;
    R1=DM (-0x6,I6);
    R3 = (_lv_rb_state + 16);
    I4=R3;
    R3=DM (I4,M5);
    COMPU (R1,R3);
    IF LE JUMP _lv_L_branch_readback_latch_3;
    R1 = (_lv_rb_state + 0);
    I4=R1;
    R1=DM (I4,M5);
    R3 = -0x1;
    COMPU (R1,R3);
    IF NE JUMP _lv_L_branch_readback_latch_2;
_lv_L_branch_readback_latch_3:
    R1 = 0x1;
    DM (-0xC,I6)=R1;
_lv_L_branch_readback_latch_2:
    R1 = (_lv_request_tag + 16);
    I4=R1;
    R1=DM (I4,M5);
    R3 = 0x7FFB0001;
    COMPU (R1,R3);
    IF LT JUMP _lv_L_branch_readback_latch_5;
    R1 = (_lv_request_tag + 16);
    I4=R1;
    R1=DM (I4,M5);
    R3 = 0x7FFBFFFF;
    COMPU (R1,R3);
    IF LE JUMP _lv_L_branch_readback_latch_4;
_lv_L_branch_readback_latch_5:
    R1 = 0x1;
    DM (-0xC,I6)=R1;
_lv_L_branch_readback_latch_4:
    R1 = (_lv_request_tag + 8);
    I4=R1;
    R1=DM (I4,M5);
    R3 = 0x2;
    COMPU (R1,R3);
    IF NE JUMP _lv_L_branch_readback_latch_6;
    R1=DM (-0x8,I6);
    R3 = 0x0;
    COMP (R1,R3);
    IF NE JUMP _lv_L_branch_readback_latch_9;
    R1=DM (-0x7,I6);
    R3 = 0x0;
    COMP (R1,R3);
    IF EQ JUMP _lv_L_branch_readback_latch_8;
_lv_L_branch_readback_latch_9:
    R1 = 0x1;
    DM (-0xC,I6)=R1;
_lv_L_branch_readback_latch_8:
    JUMP _lv_L_branch_readback_latch_7;
_lv_L_branch_readback_latch_6:
    R1=DM (-0x8,I6);
    R3 = 0x0;
    COMP (R1,R3);
    IF EQ JUMP _lv_L_branch_readback_latch_11;
    R1=DM (-0x8,I6);
    R3 = 0x1000;
    COMPU (R1,R3);
    IF GT JUMP _lv_L_branch_readback_latch_11;
    R1=DM (-0x9,I6);
    R3 = 0x2BF200;
    COMPU (R1,R3);
    IF GT JUMP _lv_L_branch_readback_latch_11;
    R1=DM (-0xA,I6);
    R3 = 0x1;
    COMPU (R1,R3);
    IF LE JUMP _lv_L_branch_readback_latch_10;
_lv_L_branch_readback_latch_11:
    R1 = 0x1;
    DM (-0xC,I6)=R1;
_lv_L_branch_readback_latch_10:
    R1=DM (-0x9,I6);
    DM (-0xD,I6)=R1;
    R1=DM (-0xA,I6);
    R3 = 0x0;
    COMP (R1,R3);
    IF EQ JUMP _lv_L_branch_readback_latch_12;
    R1=DM (-0x9,I6);
    R3 = 0x1;
    R4 = LSHIFT R1 BY R3;
    DM (-0xD,I6)=R4;
_lv_L_branch_readback_latch_12:
    R1=DM (-0x7,I6);
    R3=DM (-0xD,I6);
    COMPU (R1,R3);
    IF GE JUMP _lv_L_branch_readback_latch_14;
    R1=DM (-0x8,I6);
    R3=DM (-0xD,I6);
    R4=DM (-0x7,I6);
    R5 = R3 - R4;
    COMPU (R1,R5);
    IF LE JUMP _lv_L_branch_readback_latch_13;
_lv_L_branch_readback_latch_14:
    R1 = 0x1;
    DM (-0xC,I6)=R1;
_lv_L_branch_readback_latch_13:
    R1=DM(_lv_request_tag + 8); R3=RB_PIN_READ;
    COMP(R1,R3); IF NE JUMP _lv_rb_latch_slot;
    R4=(_lv_request_tag + 4);
    R2=I6;
    CJUMP _lv_rb_valid_pin (DB);
    DM(I7,M7)=R2;
    DM(I7,M7)=_lv_rb_pin_latched-1;
_lv_rb_pin_latched:
    DM(-0x13,I6)=R6; DM(-0x14,I6)=R7;
    JUMP _lv_rb_latch_checked;
_lv_rb_latch_slot:
    R1 = (_lv_request_tag + 24);
    I4=R1;
    R1=DM (I4,M5);
    R3 = (_lv_request_tag + 28);
    I4=R3;
    R3=DM (I4,M5);
    R4 = (_lv_request_tag + 32);
    I4=R4;
    R4=DM (I4,M5);
    R5=DM (-0x9,I6);
    R6 = (_lv_request_tag + 40);
    I4=R6;
    R6=DM (I4,M5);
    R7=DM (-0xA,I6);
    DM (I7,M7)=R7;
    DM (I7,M7)=R6;
    DM (I7,M7)=R5;
    DM (-0x12,I6)=R4;
    R4 = PASS R1;
    R8 = PASS R3 , R1=DM (-0x12,I6);
    R12 = PASS R1;
    R2=I6;
    CJUMP _lv_rb_valid_header (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_lv_L_ret_readback_latch_valid_header_0-1;
_lv_L_ret_readback_latch_valid_header_0:
    I7=MODIFY (I7,0x3)(NW);
_lv_rb_latch_checked:
    R1 = PASS R0;
    R3 = 0x0;
    COMP (R1,R3);
    IF NE JUMP _lv_L_branch_readback_latch_15;
    R1 = 0x1;
    DM (-0xC,I6)=R1;
_lv_L_branch_readback_latch_7:
_lv_L_branch_readback_latch_15:
    R1=DM (-0xC,I6);
    R3 = 0x0;
    COMP (R1,R3);
    IF EQ JUMP _lv_L_branch_readback_latch_16;
    R1 = (_lv_rb_state + 80);
    I4=R1;
    R3=DM (I4,M5);
    R4 = 0x1;
.NOCOMPRESS;
    R5 = R3 + R4;
.COMPRESS;
    I4=R1;
    DM (I4,M5)=R5;
    R12=DM (-0x4,I6);
    R8=DM (-0x3,I6);
    I7=MODIFY (I7,0x17)(NW);
    I12=DM (M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
_lv_L_branch_readback_latch_16:
    R1 = 0x1;
    DM (-0x5,I6)=R1;
_lv_L_branch_readback_latch_17:
    R1=DM (-0x5,I6);
    R3 = 0x10;
    COMPU (R1,R3);
    IF GE JUMP _lv_L_branch_readback_latch_19;
    R1 = (_lv_request_tag + 4);
    R3=DM (-0x5,I6);
    R4 = 0x2;
    R5 = LSHIFT R3 BY R4;
.NOCOMPRESS;
    R6 = R1 + R5;
.COMPRESS;
    I4=R6;
    R1=DM (I4,M5);
    R5 = (_lv_rb_state + 0);
    R6 = LSHIFT R3 BY R4;
.NOCOMPRESS;
    R3 = R5 + R6;
.COMPRESS;
    I4=R3;
    DM (I4,M5)=R1;
    R1=DM (-0x5,I6);
    R3 = 0x1;
.NOCOMPRESS;
    R4 = R1 + R3;
.COMPRESS;
    DM (-0x5,I6)=R4;
    JUMP _lv_L_branch_readback_latch_17;
_lv_L_branch_readback_latch_19:
    R1 = 0x0;
    R3 = (_lv_rb_state + 64);
    I4=R3;
    DM (I4,M5)=R1;
    R3 = 0x2;
    R4 = (_lv_request_tag + 8);
    I4=R4;
    R5=DM (I4,M5);
    R6 = 0x1;
    R7 = PASS R1;
    R8 = PASS R1;
    COMPU (R5,R3);
    IF EQ R8 = PASS R6;
    COMP (R8,R1);
    IF NE R7 = PASS R3;
    R1 = (_lv_rb_state + 68);
    I4=R1;
    DM (I4,M5)=R7;
    I4=R4;
    R1=DM (I4,M5);
    COMPU (R1,R3);
    IF EQ JUMP _lv_L_branch_readback_latch_20;
    R3=RB_PIN_READ; COMP(R1,R3); IF NE JUMP _lv_rb_latch_slot_copy;
    R6=DM(-0x13,I6); R7=DM(-0x14,I6);
    DM(_lv_rb_state + 96)=R6; DM(_lv_rb_state + 100)=R7;
    JUMP _lv_L_branch_readback_latch_20;
_lv_rb_latch_slot_copy:
    R1 = 0x0;
    DM (-0x5,I6)=R1;
    LCNTR = 0x5 , DO (PC,_lv_L_doloop_end_readback_latch_23)UNTIL LCE;
    R1 = _lv_slot_table;
    R3 = (_lv_request_tag + 24);
    I4=R3;
    R3=DM (I4,M5);
    R4 = 0x14;
    R5 = R3 * R4 (SSI);
.NOCOMPRESS;
    R3 = R1 + R5;
.COMPRESS;
    R1=DM (-0x5,I6);
    R4 = 0x2;
    R5 = LSHIFT R1 BY R4;
.NOCOMPRESS;
    R6 = R3 + R5;
.COMPRESS;
    I4=R6;
    R3=DM (I4,M5);
    R5 = (_lv_rb_state + 0);
    R6 = 0x18;
.NOCOMPRESS;
    R7 = R6 + R1;
.COMPRESS;
    R1 = LSHIFT R7 BY R4;
.NOCOMPRESS;
    R4 = R5 + R1;
.COMPRESS;
    I4=R4;
    DM (I4,M5)=R3;
    R1=DM (-0x5,I6);
    R3 = 0x1;
.NOCOMPRESS;
    R4 = R1 + R3;
.COMPRESS;
_lv_L_doloop_end_readback_latch_23:
    DM (-0x5,I6)=R4;
_lv_L_branch_readback_latch_20:
    R1 = (_lv_rb_state + 0);
    I4=R1;
    R3=DM (I4,M5);
    R4 = 0x1;
.NOCOMPRESS;
    R5 = R3 + R4;
.COMPRESS;
    I4=R1;
    DM (I4,M5)=R5;
    R12=DM (-0x4,I6);
    R8=DM (-0x3,I6);
    I7=MODIFY (I7,0x17)(NW);
    I12=DM (M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
_lv_rb_put32:
    I7=MODIFY (I7,-0x4)(NW);
    DM (-0x3,I6)=R9;
    DM (-0x4,I6)=R10;
    DM (-0x5,I6)=R11;
    DM (-0x6,I6)=R13;
    R0 = -0x18;
    R1 = LSHIFT R12 BY R0;
    R0 = 0xFF;
    R3 = R1 AND R0;
    R1 = R3 AND R0;
    R3 = 0x1;
    R5 = R8 XOR R3;
.NOCOMPRESS;
    R6 = R4 + R5;
.COMPRESS;
    R5 = -0x4;
    R7 = R6 AND R5;
    I4=R7;
    R9=DM (I4,M5);
    R10 = 0x3;
    R11 = R6 AND R10;
    R6 = LSHIFT R11 BY R10;
    R11 = LSHIFT R0 BY R6;
    R13 = NOT R11;
    R11 = R9 AND R13;
    R9 = R1 AND R0;
    R1 = LSHIFT R9 BY R6;
    R6 = R11 OR R1;
    I4=R7;
    DM (I4,M5)=R6;
    R1 = -0x10;
    R6 = LSHIFT R12 BY R1;
    R1 = R6 AND R0;
    R6 = R1 AND R0;
.NOCOMPRESS;
    R1 = R8 + R3;
.COMPRESS;
    R7 = R1 XOR R3;
.NOCOMPRESS;
    R1 = R4 + R7;
.COMPRESS;
    R7 = R1 AND R5;
    I4=R7;
    R11 = R1 AND R10 , R9=DM (I4,M5);
    R1 = LSHIFT R11 BY R10;
    R11 = LSHIFT R0 BY R1;
    R13 = NOT R11;
    R11 = R9 AND R13;
    R9 = R6 AND R0;
    R6 = LSHIFT R9 BY R1;
    R1 = R11 OR R6;
    I4=R7;
    DM (I4,M5)=R1;
    R1 = -0x8;
    R6 = LSHIFT R12 BY R1;
    R1 = R6 AND R0;
    R6 = R1 AND R0;
    R1 = 0x2;
.NOCOMPRESS;
    R7 = R8 + R1;
.COMPRESS;
    R1 = R7 XOR R3;
.NOCOMPRESS;
    R7 = R4 + R1;
.COMPRESS;
    R1 = R7 AND R5;
    I4=R1;
    R11 = R7 AND R10 , R9=DM (I4,M5);
    R7 = LSHIFT R11 BY R10;
    R11 = LSHIFT R0 BY R7;
    R13 = NOT R11;
    R11 = R9 AND R13;
    R9 = R6 AND R0;
    R6 = LSHIFT R9 BY R7;
    R7 = R11 OR R6;
    I4=R1;
    R1 = R12 AND R0 , DM (I4,M5)=R7;
    R6 = R1 AND R0;
.NOCOMPRESS;
    R1 = R8 + R10;
.COMPRESS;
    R7 = R1 XOR R3;
.NOCOMPRESS;
    R1 = R4 + R7;
.COMPRESS;
    R3 = R1 AND R5;
    I4=R3;
    R7 = R1 AND R10 , R5=DM (I4,M5);
    R1 = LSHIFT R7 BY R10;
    R7 = LSHIFT R0 BY R1;
    R9 = NOT R7;
    R7 = R5 AND R9;
    R5 = R6 AND R0;
    R0 = LSHIFT R5 BY R1;
    R1 = R7 OR R0;
    I4=R3;
    DM (I4,M5)=R1;
    R13=DM (-0x6,I6);
    R11=DM (-0x5,I6);
    R10=DM (-0x4,I6);
    R9=DM (-0x3,I6);
    I7=MODIFY (I7,0x4)(NW);
    I12=DM (M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
.GLOBAL _lv_rb_emit;
_lv_rb_emit:
    I7=MODIFY (I7,-0x1F)(NW);
    DM (-0x3,I6)=R8;
    DM (-0x4,I6)=R9;
    DM (-0x5,I6)=R10;
    DM (-0x6,I6)=R11;
    DM (-0x7,I6)=R12;
    DM (-0x8,I6)=R4;
    R1 = (_lv_rb_state + 0);
    I4=R1;
    R1=DM (I4,M5);
    DM (-0xB,I6)=R1;
    R1 = (_lv_rb_state + 64);
    I4=R1;
    R1=DM (I4,M5);
    DM (-0xC,I6)=R1;
    R1 = 0x0;
    DM (-0xE,I6)=R1;
    R1 = (_lv_rb_state + 16);
    I4=R1;
    R1=DM (I4,M5);
    DM (-0x16,I6)=R1;
    R1 = (_lv_rb_state + 8);
    I4=R1;
    R1=DM (I4,M5);
    DM (-0x17,I6)=R1;
    R1 = (_lv_rb_state + 12);
    I4=R1;
    R1=DM (I4,M5);
    DM (-0x18,I6)=R1;
    R1 = (_lv_rb_state + 44);
    I4=R1;
    R1=DM (I4,M5);
    DM (-0x19,I6)=R1;
    R1 = _lv_reply_a;
    COMPU (R4,R1);
    IF EQ JUMP _lv_L_branch_readback_emit_0;
    R1=DM (-0x8,I6);
    R3 = _lv_reply_b;
    COMPU (R1,R3);
    IF EQ JUMP _lv_L_branch_readback_emit_0;
    R1=DM (-0x8,I6);
    R3 = (_lv_reply_a + 0x28000000);
    COMPU (R1,R3);
    IF EQ JUMP _lv_L_branch_readback_emit_0;
    R1=DM (-0x8,I6);
    R3 = (_lv_reply_b + 0x28000000);
    COMPU (R1,R3);
    IF EQ JUMP _lv_L_branch_readback_emit_0;
    // No observation this block. A previous quiet pass has expired.
    R1=0; DM(_ex_wait + 32)=R1;
    R12=DM (-0x7,I6);
    R11=DM (-0x6,I6);
    R10=DM (-0x5,I6);
    R9=DM (-0x4,I6);
    R8=DM (-0x3,I6);
    I7=MODIFY (I7,0x1F)(NW);
    I12=DM (M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
_lv_L_branch_readback_emit_0:
    R1=DM (-0x8,I6);
    R3 = DK_REPLY_RECORDER;
.NOCOMPRESS;
    R5 = R1 + R3;
.COMPRESS;
    DM (-0x9,I6)=R5;
    R1 = 0x0;
    DM (-0x1A,I6)=R4;
    R4 = PASS R5;
    R8 = PASS R1;
    R12 = PASS R1;
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_lv_L_ret_readback_emit_put32_0-1;
_lv_L_ret_readback_emit_put32_0:
    R1 = PASS R0;
    R1=DM (-0xB,I6);
    R3 = 0x0;
    COMP (R1,R3);
    IF EQ JUMP _lv_rb_control;
    // S[21] commits a cached CLOSE by revision. A new request always
    // increments S[0]. S[18] belongs only to the emitter and survives latches.
    R3=DM(_lv_rb_state + 84);
    COMP(R1,R3); IF EQ JUMP _lv_rb_replay;
    // A pending second pass must observe the very next render, even
    // during export. Defer one payload without advancing its cursor.
    R3=DM(_ex_wait + 32); R3=PASS R3; IF EQ JUMP _sb_rb_schedule;
    R1=DM(_ex_wait); R3=DM(_ex_wait + 20);
    COMP(R1,R3); IF NE JUMP _lv_rb_control;
_sb_rb_schedule:
    R1=DM(_lv_rb_state + 72);
    R3=1;
    R1=R1+R3;
    R3=RB_SCHEDULE_MASK;
    R1=R1 AND R3;
    DM(_lv_rb_state + 72)=R1;
    R3=0; COMP(R1,R3); IF NE JUMP _lv_L_branch_readback_emit_1;
_lv_rb_control:
    // Invalidate a stale payload in the alternate DMA buffer.
    R1=DM(-0x9,I6); R3=RB_CONTROL_BYTES; R1=R1+R3;
    I4=R1; R3=0; DM(I4,M5)=R3;
    JUMP _lv_rb_scan;
_lv_rb_replay:
    // An entire checksum-protected zero-payload header fits after word 20.
    R1=DM(-0x9,I6); R3=RB_CONTROL_BYTES; R1=R1+R3;
    I4=R1; I3=(_lv_rb_state + 128); R3=9; R5=1;
_lv_rb_replay_word:
    R1=DM(I3,M6); DM(I4,M6)=R1;
    R3=R3-R5; IF NE JUMP _lv_rb_replay_word;
_lv_rb_scan:
// After the stock render, a control reply can confirm one pending retirement.
// Fields in _ex_wait are serial, epoch, token, begin, end, acknowledgement,
// scanned active passes, cleared cached lanes, and pass state.
    R0=DM(_ex_wait);
    R1=0; COMP(R0,R1); IF EQ JUMP _ex_scan_done;
    R1=DM(_ex_wait + 20);
    COMP(R0,R1); IF EQ JUMP _ex_scan_done;
    R6=DM(_ex_wait + 12);
    R7=DM(_ex_wait + 16);
    COMPU(R6,R7); IF GE JUMP _ex_scan_busy;
    R1=DM(_ex_live); COMPU(R1,R6); IF LT JUMP _ex_no_live;
    COMPU(R1,R7); IF LT JUMP _ex_scan_busy;
_ex_no_live:
    R1=DM(_ex_live + 32); COMPU(R1,R6); IF LT JUMP _sb_no_live1;
    COMPU(R1,R7); IF LT JUMP _ex_scan_busy;
_sb_no_live1:
    R1=DM(_ex_live + 64); COMPU(R1,R6); IF LT JUMP _sb_no_live2;
    COMPU(R1,R7); IF LT JUMP _ex_scan_busy;
_sb_no_live2:
    R1=DM(_ex_live + 96); COMPU(R1,R6); IF LT JUMP _sb_no_live3;
    COMPU(R1,R7); IF LT JUMP _ex_scan_busy;
_sb_no_live3:
    R1=DM(_ex_pin); COMPU(R1,R6); IF LT JUMP _ex_no_pin;
    COMPU(R1,R7); IF LT JUMP _ex_scan_busy;
_ex_no_pin:
#ifdef SB_PROJECT_RESIDENCY
    // Scan the ordinary rows and all project aliases before dropping the gain.
#ifdef SB_PROJECT_CAPACITY
    R3=_sb_pins; R8=32; R5=SB_PIN_BYTES; R5=R3+R5;
#else
    R3=_sb_pins; R8=32; R5=1536; R5=R3+R5;
#endif
#else
    R3=_sb_pins; R8=32; R5=512; R5=R3+R5;
#endif
_sb_scan_pin:
    I4=R3; R1=DM(I4,M5); COMPU(R1,R6); IF LT JUMP _sb_scan_advance;
    COMPU(R1,R7); IF LT JUMP _ex_scan_busy;
_sb_scan_advance:
    R3=R3+R8; COMPU(R3,R5); IF LT JUMP _sb_scan_pin;
    R3=0x2412cc;
    R5=0x244dcc;
    R8=0x1d8;
    // OS 1.17 param record +0x4c, one selector per mono lane.
    R4=0x250738;
_ex_scan_lane:
    I4=R3;
    R1=DM (I4,M5);
    COMPU(R1,R6); IF LT JUMP _ex_scan_next;
    COMPU(R1,R7); IF GE JUMP _ex_scan_next;
    R2=0x1b8;
    R2=R3+R2; I4=R2; R1=DM (I4,M5);
    R12=R1;
    R2=0xff00ff; R1=R1 AND R2;
    R2=0; COMP(R1,R2); IF NE JUMP _ex_scan_busy;
    // WERP drops ACTIVE between grains. Its stop byte (+0x1b9) also
    // pulses for one block before a new grain. Keep the pointer intact
    // through the first stop indication so the next render can rearm it.
    I4=R4; R1=DM(I4,M5);
    R2=1; COMP(R1,R2); IF EQ JUMP _sb_scan_werp;
    R2=2; COMP(R1,R2); IF NE JUMP _sb_scan_idle;
    // STRETCH uses ACTIVE for the whole reader and can end without
    // setting the WERP stop byte. Require both idle passes here too.
    JUMP _sb_scan_confirm;
_sb_scan_werp:
    R2=0xff00; R1=R12 AND R2;
    R1=PASS R1; IF EQ JUMP _ex_scan_busy;
_sb_scan_confirm:
    R1=DM(_ex_wait + 32);
    R1=PASS R1; IF EQ JUMP _ex_scan_next;
_sb_scan_idle:
    R2=0;
    // Only invalidate cached PCM of an inactive reader inside this retired range.
    I4=R3;
    DM (I4,M5)=R2;
    R1=DM(_ex_wait + 28); R2=1; R1=R1+R2; DM(_ex_wait + 28)=R1;
_ex_scan_next:
    R2=0xdc; R4=R4+R2;
    R3=R3+R8;
    COMPU(R3,R5); IF LT JUMP _ex_scan_lane;
    R2=DM(_ex_wait + 32); R1=1; DM(_ex_wait + 32)=R1;
    COMP(R2,R1); IF NE JUMP _ex_scan_done;
    // After two clean scans, drop this allocation's gain before the
    // CPU can authorize reuse. An aborted capture never installed a row.
#ifdef SB_PROJECT_CAPACITY
    R3=_dv_buf_planes; R8=12; R5=SB_GAIN_BYTES; R5=R3+R5;
#else
    R3=_dv_buf_planes; R8=12; R5=384; R5=R3+R5;
#endif
_sb_release_find:
    I4=R3; R1=DM(I4,M5);
    COMPU(R1,R6); IF LT JUMP _sb_release_next;
    COMPU(R1,R7); IF GE JUMP _sb_release_next;
    R1=0; DM(I4,M6)=R1; DM(I4,M6)=R1; DM(I4,M6)=R1;
    R2=DM(_dv_buf_active); R1=1; R2=R2-R1; DM(_dv_buf_active)=R2;
    JUMP _sb_release_complete;
_sb_release_next:
    R3=R3+R8; COMPU(R3,R5); IF LT JUMP _sb_release_find;
_sb_release_complete:
    DM(_ex_wait + 20)=R0;
    JUMP _ex_scan_done;
_ex_scan_busy:
    R1=0; DM(_ex_wait + 32)=R1;
    R1=DM(_ex_wait + 24); R2=1; R1=R1+R2; DM(_ex_wait + 24)=R1;
_ex_scan_done:
    R4=DM (-0x9,I6);
    R8=32;
    R12=DM(_ex_wait + 0);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_ex_ack_0-1;
_ex_ack_0:
    R4=DM (-0x9,I6);
    R8=36;
    R12=DM(_ex_wait + 4);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_ex_ack_1-1;
_ex_ack_1:
    R4=DM (-0x9,I6);
    R8=40;
    R12=DM(_ex_wait + 8);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_ex_ack_2-1;
_ex_ack_2:
    R4=DM (-0x9,I6);
    R8=44;
    R12=DM(_ex_wait + 12);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_ex_ack_3-1;
_ex_ack_3:
    R4=DM (-0x9,I6);
    R8=48;
    R12=DM(_ex_wait + 16);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_ex_ack_4-1;
_ex_ack_4:
    R4=DM (-0x9,I6);
    R8=52;
    R12=DM(_ex_wait + 20);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_ex_ack_5-1;
_ex_ack_5:
    R4=DM (-0x9,I6);
    R8=56;
    R12=DM(_ex_wait + 24);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_ex_ack_6-1;
_ex_ack_6:
    R4=DM (-0x9,I6);
    R8=60;
    R12=DM(_ex_wait + 28);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_ex_ack_7-1;
_ex_ack_7:
    // Control word 1 acknowledges only completed audition requests.
    R4=DM (-0x9,I6);
    R8=4;
    R12=DM(_sb_cue_ack);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_sb_cue_sent-1;
_sb_cue_sent:
    R4=DM (-0x9,I6);
    R8=8;
    R12=DM(_ex_live + 20);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_ex_probe_1-1;
_ex_probe_1:
    R4=DM (-0x9,I6);
    R8=12;
    R12=DM(_ex_live + 24);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_ex_probe_2-1;
_ex_probe_2:
    R4=DM (-0x9,I6);
    R8=16;
    R12=DM(0x2412cc);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_ex_probe_3-1;
_ex_probe_3:
    R4=DM (-0x9,I6);
    R8=20;
    R12=DM(0x2414a4);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_ex_probe_4-1;
_ex_probe_4:
    R4=DM (-0x9,I6);
    R8=24;
    R12=DM(_sb_pinned);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_ex_probe_5-1;
_ex_probe_5:
    R4=DM (-0x9,I6);
    R8=28;
    R12=DM(_sb_pinned + 4);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_ex_probe_6-1;
_ex_probe_6:
    R4=DM (-0x9,I6);
    R8=64;
    R12=DM(_sb_state + 0);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_sb_ack_0-1;
_sb_ack_0:
    R4=DM (-0x9,I6);
    R8=68;
    R12=DM(_sb_state + 4);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_sb_ack_1-1;
_sb_ack_1:
    R4=DM (-0x9,I6);
    R8=72;
    R12=DM(_sb_state + 8);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_sb_ack_2-1;
_sb_ack_2:
    R4=DM (-0x9,I6);
    R8=76;
    R12=DM(_sb_state + 12);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_sb_ack_3-1;
_sb_ack_3:
    R4=DM (-0x9,I6);
    R8=80;
    R12=DM(_sb_state + 16);
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_sb_ack_4-1;
_sb_ack_4:
    R4=DM (-0x9,I6);
    R8=0;
    R12=RB_CONTROL;
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_lv_rb_committed-1;
_lv_rb_committed:
    R12=DM (-0x7,I6);
    R11=DM (-0x6,I6);
    R10=DM (-0x5,I6);
    R9=DM (-0x4,I6);
    R8=DM (-0x3,I6);
    I7=MODIFY (I7,0x1F)(NW);
    I12=DM (M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
_lv_L_branch_readback_emit_1:
    R1 = (_lv_rb_state + 124);
    I4=R1;
    R1=DM (I4,M5);
    R3 = 0x0;
    COMP (R1,R3);
    IF EQ JUMP _lv_L_branch_readback_emit_2;
    R1 = (_lv_rb_state + 4);
    I4=R1;
    R1=DM (I4,M5);
    R3 = 0x2;
    COMPU (R1,R3);
    IF EQ JUMP _lv_L_branch_readback_emit_2;
    R12=DM (-0x7,I6);
    R11=DM (-0x6,I6);
    R10=DM (-0x5,I6);
    R9=DM (-0x4,I6);
    R8=DM (-0x3,I6);
    I7=MODIFY (I7,0x1F)(NW);
    I12=DM (M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
_lv_L_branch_readback_emit_2:
    R1 = (_lv_rb_state + 68);
    I4=R1;
    R1=DM (I4,M5);
    R3 = 0x2;
    COMPU (R1,R3);
    IF NE JUMP _lv_L_branch_readback_emit_3;
    R1 = 0x2;
    DM (-0xE,I6)=R1;
    R1 = 0x0;
    DM (-0xD,I6)=R1;
    JUMP _lv_L_branch_readback_emit_4;
_lv_L_branch_readback_emit_3:
    R1=DM(_lv_rb_state + 4); R3=RB_PIN_READ;
    COMP(R1,R3); IF NE JUMP _lv_rb_emit_slot;
    // Revalidate before every data reply, including after a control gap.
    // A changed pin or stale offset returns status 1 and no PCM.
    R4=_lv_rb_state;
    R2=I6;
    CJUMP _lv_rb_valid_pin (DB);
    DM(I7,M7)=R2;
    DM(I7,M7)=_lv_rb_pin_checked-1;
_lv_rb_pin_checked:
    R1=0; COMP(R0,R1); IF EQ JUMP _lv_rb_emit_reject;
    R1=DM(_lv_rb_state + 96); COMP(R6,R1); IF NE JUMP _lv_rb_emit_reject;
    R1=DM(_lv_rb_state + 100); COMP(R7,R1); IF NE JUMP _lv_rb_emit_reject;
    JUMP _lv_L_branch_readback_emit_9;
_lv_rb_emit_slot:
    R1 = _lv_slot_table;
    R3 = (_lv_rb_state + 20);
    I4=R3;
    R3=DM (I4,M5);
    R5 = 0x14;
    R6 = R3 * R5 (SSI);
.NOCOMPRESS;
    R3 = R1 + R6;
.COMPRESS;
    DM (-0xA,I6)=R3;
    R1 = 0x0;
    DM (-0xF,I6)=R1;
_lv_L_branch_readback_emit_5:
    R1=DM (-0xF,I6);
    R3 = 0x5;
    COMPU (R1,R3);
    IF GE JUMP _lv_L_branch_readback_emit_7;
    R1=DM (-0xA,I6);
    R3=DM (-0xF,I6);
    R5 = 0x2;
    R6 = LSHIFT R3 BY R5;
.NOCOMPRESS;
    R7 = R1 + R6;
.COMPRESS;
    I4=R7;
    R1=DM (I4,M5);
    R6 = (_lv_rb_state + 0);
    R7 = 0x18;
.NOCOMPRESS;
    R8 = R7 + R3;
.COMPRESS;
    R3 = LSHIFT R8 BY R5;
.NOCOMPRESS;
    R5 = R6 + R3;
.COMPRESS;
    I4=R5;
    R3=DM (I4,M5);
    COMPU (R1,R3);
    IF EQ JUMP _lv_L_branch_readback_emit_8;
    R1 = 0x1;
    DM (-0xE,I6)=R1;
_lv_L_branch_readback_emit_8:
    R1=DM (-0xF,I6);
    R3 = 0x1;
.NOCOMPRESS;
    R5 = R1 + R3;
.COMPRESS;
    DM (-0xF,I6)=R5;
    JUMP _lv_L_branch_readback_emit_5;
_lv_L_branch_readback_emit_7:
    R1 = (_lv_rb_state + 20);
    I4=R1;
    R1=DM (I4,M5);
    R3 = (_lv_rb_state + 24);
    I4=R3;
    R3=DM (I4,M5);
    R5 = (_lv_rb_state + 28);
    I4=R5;
    R5=DM (I4,M5);
    R6 = (_lv_rb_state + 32);
    I4=R6;
    R6=DM (I4,M5);
    R7 = (_lv_rb_state + 36);
    I4=R7;
    R7=DM (I4,M5);
    R8 = (_lv_rb_state + 40);
    I4=R8;
    R8=DM (I4,M5);
    DM (I7,M7)=R8;
    DM (I7,M7)=R7;
    R4 = PASS R1 , DM (I7,M7)=R6;
    R8 = PASS R3;
    R12 = PASS R5;
    R2=I6;
    CJUMP _lv_rb_valid_header (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_lv_L_ret_readback_emit_valid_header_1-1;
_lv_L_ret_readback_emit_valid_header_1:
    I7=MODIFY (I7,0x3)(NW);
    R1 = PASS R0;
    R3 = 0x0;
    COMP (R1,R3);
    IF NE JUMP _lv_L_branch_readback_emit_9;
_lv_rb_emit_reject:
    R1 = 0x1;
    DM (-0xE,I6)=R1;
_lv_L_branch_readback_emit_9:
    R1 = (_lv_rb_state + 48);
    I4=R1;
    R1=DM (I4,M5);
    R3=DM (-0xC,I6);
    R5 = R1 - R3;
    DM (-0xD,I6)=R5;
    R1 = RB_PAYLOAD;
    COMPU (R5,R1);
    IF LE JUMP _lv_L_branch_readback_emit_10;
    R1 = RB_PAYLOAD;
    DM (-0xD,I6)=R1;
_lv_L_branch_readback_emit_10:
    R1=DM (-0xE,I6);
    R3 = 0x0;
    COMP (R1,R3);
    IF EQ JUMP _lv_L_branch_readback_emit_11;
    R1 = 0x0;
    DM (-0xD,I6)=R1;
_lv_L_branch_readback_emit_4:
_lv_L_branch_readback_emit_11:
    R1=DM (-0x9,I6);
    R3 = 0x4;
    R4 = PASS R1 , R5=DM (-0x16,I6);
    R8 = PASS R3;
    R12 = PASS R5;
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_lv_L_ret_readback_emit_put32_2-1;
_lv_L_ret_readback_emit_put32_2:
    R1 = PASS R0;
    R1=DM (-0x9,I6);
    R3 = 0x8;
    R4 = PASS R1 , R5=DM (-0x17,I6);
    R8 = PASS R3;
    R12 = PASS R5;
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_lv_L_ret_readback_emit_put32_3-1;
_lv_L_ret_readback_emit_put32_3:
    R1 = PASS R0;
    R1=DM (-0x9,I6);
    R3 = 0xC;
    R4 = PASS R1 , R5=DM (-0x18,I6);
    R8 = PASS R3;
    R12 = PASS R5;
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_lv_L_ret_readback_emit_put32_4-1;
_lv_L_ret_readback_emit_put32_4:
    R1 = PASS R0;
    R1=DM (-0x9,I6);
    R3 = 0x10;
    R4 = PASS R1 , R5=DM (-0x19,I6);
    R8 = PASS R3;
    R12 = PASS R5;
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_lv_L_ret_readback_emit_put32_5-1;
_lv_L_ret_readback_emit_put32_5:
    R1 = PASS R0;
    R1=DM (-0x9,I6);
    R3 = 0x14;
    R4 = PASS R1 , R5=DM (-0xC,I6);
    R8 = PASS R3;
    R12 = PASS R5;
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_lv_L_ret_readback_emit_put32_6-1;
_lv_L_ret_readback_emit_put32_6:
    R1 = PASS R0;
    R1=DM (-0x9,I6);
    R3 = 0x18;
    R4 = PASS R1 , R5=DM (-0xD,I6);
    R8 = PASS R3;
    R12 = PASS R5;
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_lv_L_ret_readback_emit_put32_7-1;
_lv_L_ret_readback_emit_put32_7:
    R1 = PASS R0;
    R1=DM (-0x9,I6);
    R3 = 0x1C;
    R4 = PASS R1 , R5=DM (-0xE,I6);
    R8 = PASS R3;
    R12 = PASS R5;
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_lv_L_ret_readback_emit_put32_8-1;
_lv_L_ret_readback_emit_put32_8:
    R1 = 0x0;
    DM (-0xF,I6)=R1;
_lv_L_branch_readback_emit_12:
    R1=DM (-0xF,I6);
    R3=DM (-0xD,I6);
    COMPU (R1,R3);
    IF GE JUMP _lv_L_branch_readback_emit_14;
    R1=DM (-0x19,I6);
    R3=DM (-0xC,I6);
.NOCOMPRESS;
    R5 = R1 + R3;
.COMPRESS;
    R1=DM (-0xF,I6);
.NOCOMPRESS;
    R3 = R5 + R1;
.COMPRESS;
    DM (-0x11,I6)=R3;
    R1 = -0x1;
    R5 = LSHIFT R3 BY R1;
    R1 = 0x0;
    DM (-0x13,I6)=R1;
    DM (-0x14,I6)=R5;
    R3 = (_lv_rb_state + 40);
    I4=R3;
    R3=DM (I4,M5);
    COMP (R3,R1);
    IF EQ JUMP _lv_L_branch_readback_emit_15;
    R1 = PASS R5;
    R3 = 0x1;
    R5 = R1 AND R3;
    DM (-0x13,I6)=R5;
    R3 = -0x1;
    R5 = LSHIFT R1 BY R3;
    DM (-0x14,I6)=R5;
_lv_L_branch_readback_emit_15:
    R1 = _lv_pool_window;
    R3 = (_lv_rb_state + 0);
    R5 = 0x18;
    R6=DM (-0x13,I6);
.NOCOMPRESS;
    R7 = R5 + R6;
.COMPRESS;
    R5 = 0x2;
    R6 = LSHIFT R7 BY R5;
.NOCOMPRESS;
    R5 = R3 + R6;
.COMPRESS;
    I4=R5;
    R3=DM (I4,M5);
.NOCOMPRESS;
    R5 = R1 + R3;
.COMPRESS;
    R1=DM (-0x14,I6);
    R3 = 0x1;
    R6 = LSHIFT R1 BY R3;
.NOCOMPRESS;
    R1 = R5 + R6;
.COMPRESS;
    R5=DM (-0x11,I6);
    R6 = R5 AND R3;
    R5 = R6 XOR R3;
.NOCOMPRESS;
    R6 = R1 + R5;
.COMPRESS;
    R1 = -0x4;
    R5 = R6 AND R1;
    I4=R5;
    R5=DM (I4,M5);
    R7 = 0x3;
    R8 = R6 AND R7;
    R6 = LSHIFT R8 BY R7;
    R8 = -R6;
    R6 = LSHIFT R5 BY R8;
    R5 = 0xFF;
    R8 = R6 AND R5;
    R6 = R8 AND R5;
    R8 = R6 AND R5;
    R6=DM (-0x9,I6);
    R9 = 0x24;
    R10=DM (-0xF,I6);
.NOCOMPRESS;
    R11 = R9 + R10;
.COMPRESS;
    R9 = R11 XOR R3;
.NOCOMPRESS;
    R10 = R6 + R9;
.COMPRESS;
    R6 = R10 AND R1;
    I4=R6;
    R9 = R10 AND R7 , R1=DM (I4,M5);
    R10 = LSHIFT R9 BY R7;
    R7 = LSHIFT R5 BY R10;
    R9 = NOT R7;
    R7 = R1 AND R9;
    R1 = R8 AND R5;
    R5 = LSHIFT R1 BY R10;
    R1 = R7 OR R5;
    I4=R6;
    DM (I4,M5)=R1;
    R1=DM (-0xF,I6);
.NOCOMPRESS;
    R5 = R1 + R3;
.COMPRESS;
    DM (-0xF,I6)=R5;
    JUMP _lv_L_branch_readback_emit_12;
_lv_L_branch_readback_emit_14:
    R1 = -0x7EE3623B;
    DM (-0x15,I6)=R1;
    R1 = 0x0;
    DM (-0xF,I6)=R1;
    LCNTR = 0x20 , DO (PC,_lv_L_doloop_end_readback_emit_18)UNTIL LCE;
    R1 = 0x534B5231;
    R3 = 0x18;
    R5=DM (-0xF,I6);
    R6 = 0x3;
    R7 = LSHIFT R5 BY R6;
    R8 = R3 - R7;
    R3 = -R8;
    R7 = LSHIFT R1 BY R3;
    R1 = 0xFF;
    R3 = R7 AND R1;
    R7=DM (-0x9,I6);
    R8 = 0x1;
    R9 = R5 XOR R8;
.NOCOMPRESS;
    R10 = R7 + R9;
.COMPRESS;
    R7 = -0x4;
    R9 = R10 AND R7;
    I4=R9;
    R9 = R10 AND R6 , R7=DM (I4,M5);
    R10 = LSHIFT R9 BY R6;
    R6 = -R10;
    R9 = LSHIFT R7 BY R6;
    R6 = R9 AND R1;
    R1 = 0x4;
    R7 = 0x0;
    R9 = PASS R6;
    R6 = PASS R8;
    COMPU (R5,R1);
    IF LT R7 = PASS R6;
    R1 = 0x0;
    COMP (R7,R1);
    IF NE R9 = PASS R3;
    R1=DM (-0x15,I6);
    R3 = R1 XOR R9;
    R1 = 0x1000193;
    R6 = R3 * R1 (SSI);
    R1 = R5 + R8 , DM (-0x15,I6)=R6;
_lv_L_doloop_end_readback_emit_18:
    DM (-0xF,I6)=R1;
    R1 = 0x0;
    DM (-0xF,I6)=R1;
_lv_L_branch_readback_emit_19:
    R1=DM (-0xF,I6);
    R3=DM (-0xD,I6);
    COMPU (R1,R3);
    IF GE JUMP _lv_L_branch_readback_emit_21;
    R1=DM (-0x15,I6);
    R3=DM (-0x9,I6);
    R5 = 0x24;
    R6=DM (-0xF,I6);
.NOCOMPRESS;
    R7 = R5 + R6;
.COMPRESS;
    R5 = 0x1;
    R8 = R7 XOR R5;
.NOCOMPRESS;
    R7 = R3 + R8;
.COMPRESS;
    R3 = -0x4;
    R8 = R7 AND R3;
    I4=R8;
    R3=DM (I4,M5);
    R8 = 0x3;
    R9 = R7 AND R8;
    R7 = LSHIFT R9 BY R8;
    R8 = -R7;
    R7 = LSHIFT R3 BY R8;
    R3 = 0xFF;
    R8 = R7 AND R3;
    R3 = R1 XOR R8;
    R1 = 0x1000193;
    R7 = R3 * R1 (SSI);
    R1 = R6 + R5 , DM (-0x15,I6)=R7;
    DM (-0xF,I6)=R1;
    JUMP _lv_L_branch_readback_emit_19;
_lv_L_branch_readback_emit_21:
    R1=DM (-0x9,I6);
    R3 = 0x20;
    R4 = PASS R1 , R5=DM (-0x15,I6);
    R8 = PASS R3;
    R12 = PASS R5;
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_lv_L_ret_readback_emit_put32_9-1;
_lv_L_ret_readback_emit_put32_9:
    R1 = (_lv_rb_state + 0);
    I4=R1;
    R1=DM (I4,M5);
    R3=DM (-0xB,I6);
    COMPU (R1,R3);
    IF EQ JUMP _lv_L_branch_readback_emit_22;
    R12=DM (-0x7,I6);
    R11=DM (-0x6,I6);
    R10=DM (-0x5,I6);
    R9=DM (-0x4,I6);
    R8=DM (-0x3,I6);
    I7=MODIFY (I7,0x1F)(NW);
    I12=DM (M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
_lv_L_branch_readback_emit_22:
    R1=DM (-0x9,I6);
    R3 = 0x0;
    R5 = 0x534B5231;
    R4 = PASS R1;
    R8 = PASS R3;
    R12 = PASS R5;
    R2=I6;
    CJUMP _lv_rb_put32 (DB);
    DM (I7,M7)=R2;
    DM (I7,M7)=_lv_L_ret_readback_emit_put32_10-1;
_lv_L_ret_readback_emit_put32_10:
    // Retain exactly the validated wire bytes, including the original hash.
    // If a new request arrives its revision will differ from the saved one.
    R1=DM(-0xE,I6); R3=2; COMP(R1,R3); IF NE JUMP _lv_rb_after_cache;
    R1=DM(-0x9,I6); I4=R1; I3=(_lv_rb_state + 128); R3=9; R5=1;
_lv_rb_cache_word:
    R1=DM(I4,M6); DM(I3,M6)=R1;
    R3=R3-R5; IF NE JUMP _lv_rb_cache_word;
    R1=DM(-0xB,I6); DM(_lv_rb_state + 84)=R1;
_lv_rb_after_cache:
    R1 = PASS R0;
    R1=DM (-0xC,I6);
    R3=DM (-0xD,I6);
.NOCOMPRESS;
    R5 = R1 + R3;
.COMPRESS;
    DM (-0xC,I6)=R5;
    R1 = (_lv_rb_state + 48);
    I4=R1;
    R1=DM (I4,M5);
    COMPU (R5,R1);
    IF NE JUMP _lv_L_branch_readback_emit_23;
    R1 = 0x0;
    DM (-0xC,I6)=R1;
_lv_L_branch_readback_emit_23:
    R1=DM (-0xC,I6);
    R3 = (_lv_rb_state + 64);
    I4=R3;
    DM (I4,M5)=R1;
    R1=DM (-0xE,I6);
    R3 = (_lv_rb_state + 68);
    I4=R3;
    DM (I4,M5)=R1;
    R1 = (_lv_rb_state + 76);
    I4=R1;
    R3=DM (I4,M5);
    R5 = 0x1;
.NOCOMPRESS;
    R6 = R3 + R5;
.COMPRESS;
    I4=R1;
    DM (I4,M5)=R6;
    R12=DM (-0x7,I6);
    R11=DM (-0x6,I6);
    R10=DM (-0x5,I6);
    R9=DM (-0x4,I6);
    R8=DM (-0x3,I6);
    I7=MODIFY (I7,0x1F)(NW);
    I12=DM (M7,I6);
    JUMP (M14,I12) (DB);
    RFRAME;
    NOP;
.ENDSEG;
