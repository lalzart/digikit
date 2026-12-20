// Public entry points are jumped to by the stock STRETCH call and the
// checksum-verified window-copy continuation. No host-supplied address is used.
.SECTION/PM seg_pmco;
.NOCOMPRESS;
#include "bridge-targets.inc"
.EXTERN _dl_area;
.GLOBAL _capi_dispatch;
.GLOBAL _capi_copied;

_capi_dispatch:
    DM(_capi_voice_r0) = R0;
    R0 = DM(_capi_ready);
    R0 = PASS R0;
    IF EQ JUMP _capi_stock;
    R0 = DM(_capi_voice_r0);
    JUMP 0x16ed76;
_capi_stock:
    R0 = DM(_capi_voice_r0);
    JUMP 0x1c5576;

_capi_copied:
    // R10 = transfer word zero, R14 = word one; I2 = end of this
    // checksum-verified copy. Keep standard behaviour for all other windows.
    R0 = FEXT R10 BY 30:2;
    R3 = 3;
    COMP(R0, R3);
    IF EQ JUMP CAPI_STW;
    R0 = PASS R0;
    IF NE JUMP CAPI_CDONE;
    // Accept a complete normal window-zero transaction, including transfers
    // that negotiate smaller chunks. Its first and last bytes must be exactly
    // the mailbox's. Earlier chunks must have the same XID and cover the
    // prefix contiguously. Other transfers keep the original continuation.
    R3 = _dl_area; R0 = 523648; R3 = R3 + R0;
    R4 = I2; COMPU(R4,R3); IF LE JUMP CAPI_CDONE;
    R0 = LSHIFT R5 BY 2; R6 = R4 - R0;
    R0 = 528; R0 = R0 + R3; COMPU(R6,R0); IF GE JUMP CAPI_CDONE;
    COMPU(R6,R3); IF LT JUMP _capi_bad_transfer;
    COMPU(R4,R0); IF GT JUMP _capi_bad_transfer;
    R5 = R4 - R3; R6 = R6 - R3;
    R0 = FEXT R14 BY 27:5;               // normal dl link already checks XID != 0
    R13 = PASS R13; IF NE JUMP _capi_more;
    R6 = PASS R6; IF NE JUMP _capi_bad_transfer;
    DM(_capi_xid) = R0; JUMP _capi_chunk;
_capi_more:
    R3 = DM(_capi_xid); COMP(R0,R3); IF NE JUMP _capi_bad_transfer;
    R3 = DM(_capi_prefix); COMP(R6,R3); IF NE JUMP _capi_bad_transfer;
_capi_chunk:
    DM(_capi_prefix) = R5;
    R0 = FEXT R14 BY 25:1; R0 = PASS R0; IF NE JUMP _capi_last;
    R0 = 528; COMP(R5,R0); IF EQ JUMP _capi_bad_transfer;
    JUMP CAPI_CDONE;
_capi_bad_transfer:
    R0 = 0; DM(_capi_ready) = R0; DM(_capi_xid) = R0;
    R0 = -1; DM(_capi_next) = R0; JUMP CAPI_RANGE;
_capi_last:
    R0 = 528; COMP(R5,R0); IF NE JUMP _capi_bad_transfer;
    R0 = 0; DM(_capi_xid) = R0;
    DM(_capi_save10) = R10;
    DM(_capi_save11) = R11;
    DM(_capi_save12) = R12;
    DM(_capi_save13) = R13;
    DM(_capi_save14) = R14;
    DM(_capi_save15) = R15;
    R0 = MODE1;
    DM(_capi_mode) = R0;
    BIT CLR MODE1 0x202000;              // integer wrap, scalar
    NOP; NOP;
    R3 = _dl_area;
    R0 = 523648;
    R3 = R3 + R0;
    I3 = R3;
    R0 = DM(0,I3);
    R3 = 0x43415031;
    COMP(R0,R3);
    IF NE JUMP _capi_bad;
    R0 = DM(3,I3);
    R0 = PASS R0;
    IF NE JUMP _capi_bad;
    R0 = DM(1,I3);
    R3 = 1; COMP(R0,R3); IF EQ JUMP _capi_reset;
    R3 = 2; COMP(R0,R3); IF EQ JUMP _capi_hot;
    R3 = 3; COMP(R0,R3); IF EQ JUMP _capi_cold;
    R3 = 4; COMP(R0,R3); IF EQ JUMP _capi_activate;
    JUMP _capi_bad;

_capi_reset:
    R0 = DM(2,I3); R0 = PASS R0; IF NE JUMP _capi_bad;
    R0 = 0;
    DM(_capi_ready) = R0;
    DM(_capi_next) = R0;
    // Renderer state is private and audio dispatch is already off.
    I2 = 0x200e0000;
    LCNTR = 8192, DO _capi_zero_voice UNTIL LCE;
_capi_zero_voice: DM(I2,M6) = R0;
    I2 = 0x2de9b0;
    LCNTR = 404, DO _capi_zero_hot UNTIL LCE;
_capi_zero_hot: DM(I2,M6) = R0;
    JUMP _capi_good;

_capi_hot:
    R3 = DM(2,I3); R0 = 53; COMPU(R3,R0); IF GE JUMP _capi_bad;
    R4 = DM(_capi_next); COMP(R3,R4); IF NE JUMP _capi_bad;
    R0 = LSHIFT R3 BY 9; R4 = 0x2d7570; R4 = R0 + R4;
    DM(_capi_dst) = R4;
    R4 = 52; COMP(R3,R4); IF EQ JUMP _capi_hot_tail;
    JUMP _capi_full_page;
_capi_hot_tail:
    R4 = 62;                              // ceil((26870 - 52*512)/4)
    JUMP _capi_page;
_capi_cold:
    R3 = DM(2,I3); R0 = 65; COMPU(R3,R0); IF GE JUMP _capi_bad;
    R4 = 53; R4 = R3 + R4;
    R0 = DM(_capi_next); COMP(R4,R0); IF NE JUMP _capi_bad;
    R0 = LSHIFT R3 BY 9; R4 = 0x200b0000; R4 = R0 + R4;
    DM(_capi_dst) = R4;
    R4 = 64; COMP(R3,R4); IF EQ JUMP _capi_cold_tail;
_capi_full_page:
    R4 = 128;
    JUMP _capi_page;
_capi_cold_tail:
    R4 = 117;                             // ceil((33234 - 64*512)/4)
_capi_page:
    DM(_capi_words) = R4;
    R3 = I3; R0 = 16; R3 = R3 + R0; DM(_capi_data) = R3;
    // Sequential op+page was checked. Hash all 512 bytes, including the
    // canonical zero padding. The digest is bound to this exact section/page.
    JUMP _capi_hash_page;
_capi_verified:
    I3 = DM(_capi_data);
    I2 = DM(_capi_dst);
    R4 = DM(_capi_words);
    LCNTR = R4, DO _capi_install_word UNTIL LCE;
        R0 = DM(I3,M6);
_capi_install_word: DM(I2,M6) = R0;
    R0 = DM(_capi_next); R0 = R0 + 1; DM(_capi_next) = R0;
    JUMP _capi_good;
_capi_activate:
    R0 = DM(2,I3); R0 = PASS R0; IF NE JUMP _capi_bad;
    R3 = DM(_capi_next); R0 = 118; COMP(R3,R0); IF NE JUMP _capi_bad;
    // _dl_cdone completes the normal cache maintenance before the next voice.
    R0 = 1; DM(_capi_ready) = R0;
    R0 = -1; DM(_capi_next) = R0;
_capi_good:
    R3 = 1;
    JUMP _capi_leave;
_capi_bad:
    R0 = 0; DM(_capi_ready) = R0;
    R0 = -1; DM(_capi_next) = R0;        // require RESET for any new attempt
    R3 = 0;
_capi_leave:
    R10 = DM(_capi_save10); R11 = DM(_capi_save11);
    R12 = DM(_capi_save12); R13 = DM(_capi_save13);
    R14 = DM(_capi_save14); R15 = DM(_capi_save15);
    R0 = DM(_capi_mode); MODE1 = R0; NOP; NOP;
    R3 = PASS R3;
    IF EQ JUMP CAPI_RANGE;
    JUMP CAPI_CDONE;

#include "page-proof.inc"
.SECTION/DM seg_dmda;
.GLOBAL _capi_ready;
.VAR _capi_ready = 0;
.VAR _capi_next = 0xffffffff;
.VAR _capi_data = 0;
.VAR _capi_dst = 0;
.VAR _capi_words = 0;
.VAR _capi_voice_r0 = 0;
.VAR _capi_mode = 0;
.VAR _capi_prefix = 0;
.VAR _capi_xid = 0;
.VAR _capi_save10 = 0;
.VAR _capi_save11 = 0;
.VAR _capi_save12 = 0;
.VAR _capi_save13 = 0;
.VAR _capi_save14 = 0;
.VAR _capi_save15 = 0;
