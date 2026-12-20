// LP0 runs inside the complete saved event context. The sender reserves
// the block above the stock high-water mark. Recheck all geometry before
// touching DDR and require a continuous transfer into that exact block.
// State: last serial, active identity, epoch, pool start, extent, total,
// next frame, peak, highest admitted token, mono flag. An abort never publishes.
//
// A freshly booted recorder has epoch zero. A successful first publication
// establishes its epoch for normal cue playback and pinned readback.
.PKDATA _sb_restore, 40;
.SECTION/PM seg_pmco;
_sb_restore_page:
    M5=0; M6=1; L0=0; L1=0; L2=0; L3=0; L4=0;
    R9=DM(_lv_request_tag + 32); R0=DM(_sb_restore);
    COMPU(R9,R0); IF LE JUMP _lv_event_returned;
    R0=DM(_lv_request_tag + 36); R1=NOT R9;
    COMP(R0,R1); IF NE JUMP _lv_event_returned;
    R0=DM(_lv_request_tag + 40); R1=SB_RESTORE_KEY;
    COMP(R0,R1); IF NE JUMP _lv_event_returned;
    DM(_sb_restore)=R9;
    R3=DM(_lv_request_tag + 4); R2=DM(_lv_request_tag + 8);
    R4=DM(_lv_request_tag + 12); R5=DM(_lv_request_tag + 16);
    R6=DM(_lv_request_tag + 20); R7=DM(_lv_request_tag + 24);
    R8=DM(_lv_request_tag + 28);
    R15=LSHIFT R5 BY -31; R1=0x7fffffff; R5=R5 AND R1;

#ifdef SB_PROJECT_RESIDENCY
    // Keep the serial and token high-water marks across project loads.
    // No old page can restart a cancelled transfer after its block drains.
    R0=DM(_ex_wait + 36); COMPU(R3,R0); IF LE JUMP _sb_restore_bad;
    // The upper half of the identity is a physical index. Only PIN may
    // populate the lower 16 rows. Reject any bits outside the full range.
    R0=LSHIFT R2 BY -16; R1=16; COMPU(R0,R1); IF LT JUMP _sb_restore_bad;
#ifdef SB_PROJECT_CAPACITY
    R1=SB_PIN_ROWS; COMPU(R0,R1); IF GE JUMP _sb_restore_bad;
#else
    R1=48; COMPU(R0,R1); IF GE JUMP _sb_restore_bad;
#endif
#else
    R0=LSHIFT R2 BY -16; R1=16; COMPU(R0,R1); IF GE JUMP _sb_restore_bad;
#endif
    R0=LSHIFT R0 BY 5; R1=_sb_pins; R0=R1+R0; I4=R0;
    R0=DM(I4,M5); R0=PASS R0; IF NE JUMP _sb_restore_bad;
    R1=0xffff; R10=R2 AND R1; IF EQ JUMP _sb_restore_bad;
    COMP(R10,R1); IF EQ JUMP _sb_restore_bad;
    R0=DM(_sb_state); COMPU(R10,R0); IF LE JUMP _sb_restore_bad;
    R0=DM(_sb_state + 8); R1=2; COMP(R0,R1); IF EQ JUMP _sb_restore_bad;
    R0=0; COMP(R3,R0); IF EQ JUMP _sb_restore_bad;
#ifdef SB_PROJECT_RESIDENCY
    // A previous project that retired its final aborted take normally
    // has no remaining close page. Allow an idle epoch to advance.
    R1=DM(_sb_state + 4); COMPU(R3,R1); IF LT JUMP _sb_restore_bad;
    IF EQ JUMP _sb_restore_epoch;
    R1=DM(_dv_buf_active); R1=PASS R1; IF NE JUMP _sb_restore_bad;
    R1=DM(_ex_wait); R0=DM(_ex_wait + 20); COMP(R1,R0); IF NE JUMP _sb_restore_bad;
#else
    R1=DM(_sb_state + 4); COMP(R1,R0); IF EQ JUMP _sb_restore_epoch;
    COMP(R1,R3); IF NE JUMP _sb_restore_bad;
#endif
_sb_restore_epoch:
    R1=1024; COMPU(R4,R1); IF LT JUMP _sb_restore_bad;
    R4=R4-R1; R0=R4 OR R5; R1=8191; R0=R0 AND R1; IF NE JUMP _sb_restore_bad;
    R1=0x18800000; COMPU(R4,R1); IF GE JUMP _sb_restore_bad;
    R1=R1-R4; COMPU(R5,R1); IF GT JUMP _sb_restore_bad;
    R1=141; COMPU(R6,R1); IF LT JUMP _sb_restore_bad;
    R1=1440000; COMPU(R6,R1); IF GT JUMP _sb_restore_bad;
    R1=2; R1=R1-R15; R0=LSHIFT R6 BY R1; R1=96; R0=R0+R1;
    COMPU(R5,R0); IF LT JUMP _sb_restore_bad;

    R0=DM(_sb_restore + 4); R0=PASS R0; IF EQ JUMP _sb_restore_new;
    COMP(R0,R2); IF NE JUMP _sb_restore_bad;
    R0=DM(_sb_restore + 8); COMP(R0,R3); IF NE JUMP _sb_restore_bad;
    R0=DM(_sb_restore + 12); COMP(R0,R4); IF NE JUMP _sb_restore_bad;
    R0=DM(_sb_restore + 16); COMP(R0,R5); IF NE JUMP _sb_restore_bad;
    R0=DM(_sb_restore + 20); COMP(R0,R6); IF NE JUMP _sb_restore_bad;
    R0=DM(_sb_restore + 36); COMP(R0,R15); IF NE JUMP _sb_restore_bad;
    R0=SB_RESTORE_ABORT; COMP(R0,R8); IF EQ JUMP _sb_restore_end;
    R0=DM(_sb_restore + 24); COMP(R0,R7); IF NE JUMP _sb_restore_bad;
    R0=0; COMP(R0,R8); IF EQ JUMP _sb_restore_commit;
    JUMP _sb_restore_data;
_sb_restore_new:
    R0=DM(_sb_restore + 32); COMPU(R10,R0); IF LE JUMP _sb_restore_bad;
    R0=SB_RESTORE_ABORT; COMP(R0,R8); IF NE JUMP _sb_restore_first;
    DM(_sb_restore + 32)=R10;
    JUMP _sb_restore_end;
_sb_restore_first:
    R0=0; COMP(R7,R0); IF NE JUMP _sb_restore_bad;
    COMP(R8,R0); IF EQ JUMP _sb_restore_bad;
_sb_restore_data:
    R0=SB_RESTORE_FRAMES; COMPU(R8,R0); IF GT JUMP _sb_restore_bad;
    R0=1; R1=R0 AND R7; IF NE JUMP _sb_restore_bad;
    R11=R7+R8; COMPU(R11,R6); IF GT JUMP _sb_restore_bad;
    IF EQ JUMP _sb_restore_checked;
    R1=R8 AND R0; IF NE JUMP _sb_restore_bad;
_sb_restore_checked:
    R0=0; COMP(R7,R0); IF NE JUMP _sb_restore_copy;

    // Overlap with another private take would destroy the old recording.
    // The voice table keeps the absolute plane addresses until retirement.
    R0=_lv_pool_window; R12=R4+R0; R13=R12+R5;
    DM(_sb_restore + 36)=R15;
#ifdef SB_PROJECT_CAPACITY
    I1=_dv_buf_planes; R14=SB_GAIN_ROWS; R15=32;
#else
    I1=_dv_buf_planes; R14=32; R15=32;
#endif
_sb_restore_range:
    R0=DM(I1,M6); R1=DM(I1,M6); R11=DM(I1,M6);
    R0=PASS R0; IF EQ JUMP _sb_restore_skip;
    R11=R1-R0; R0=R0-R15; COMPU(R0,R13); IF GE JUMP _sb_restore_skip;
    R1=R1-R15; R1=R1+R11; COMPU(R1,R12); IF GT JUMP _sb_restore_bad;
_sb_restore_skip:
    R0=1; R14=R14-R0; IF NE JUMP _sb_restore_range;
    DM(_sb_restore + 4)=R2; DM(_sb_restore + 8)=R3;
    DM(_sb_restore + 12)=R4; DM(_sb_restore + 16)=R5;
    DM(_sb_restore + 20)=R6; DM(_sb_restore + 32)=R10;
    R0=0; DM(_sb_restore + 28)=R0;
    R1=LSHIFT R5 BY -1; R1=R1+R12; I2=R12; I3=R1;
    R15=DM(_sb_restore + 36); R15=PASS R15; IF EQ JUMP _sb_restore_prefix_ready;
    I3=I2;
_sb_restore_prefix_ready:
    R11=8; R1=1;
_sb_restore_prefix:
    DM(I2,M6)=R0; DM(I3,M6)=R0;
    R11=R11-R1; IF NE JUMP _sb_restore_prefix;

_sb_restore_copy:
    R0=R7+R8; DM(_sb_restore + 24)=R0;
    R0=LSHIFT R7 BY 1; R1=(_lv_pool_window + 32);
    R0=R0+R1; R0=R0+R4; I2=R0;
    R1=LSHIFT R5 BY -1; R1=R1+R0; I3=R1;
    I0=_lv_request_tag + 44;
    R10=DM(_sb_restore + 28); R11=0xffff; R12=0; R13=1; R14=2;
    R15=DM(_sb_restore + 36); R15=PASS R15; IF EQ JUMP _sb_restore_pair;
    // Mono LP0 words carry two frames. Swap halfwords for the private
    // PCM reader and zero the unused half of an odd final pair.
_sb_restore_mono_pair:
    R0=DM(I0,M6); R2=ASHIFT R0 BY -16; R3=LSHIFT R0 BY 16;
    COMP(R8,R13); IF NE JUMP _sb_restore_mono_full;
    R3=0;
_sb_restore_mono_full:
    R1=R2 AND R11; R1=R1 OR R3; DM(I2,M6)=R1;
    R3=ASHIFT R3 BY -16;
    R0=MAX(R2,R3); R10=MAX(R10,R0);
    R0=MIN(R2,R3); R0=R12-R0; R10=MAX(R10,R0);
    R8=R8-R14; COMP(R8,R12); IF GT JUMP _sb_restore_mono_pair;
    I3=I2; JUMP _sb_restore_copied;
_sb_restore_pair:
    R0=DM(I0,M6); R1=0;
    COMP(R8,R13); IF EQ JUMP _sb_restore_odd;
    R1=DM(I0,M6);
_sb_restore_odd:
    // Convert two big-endian LR words into two little-endian planar pairs.
    R2=ASHIFT R0 BY -16; R3=ASHIFT R1 BY -16;
    R4=LSHIFT R0 BY 16; R4=ASHIFT R4 BY -16;
    R5=LSHIFT R1 BY 16; R5=ASHIFT R5 BY -16;
    R6=MAX(R2,R3); R7=MAX(R4,R5); R10=MAX(R10,R6); R10=MAX(R10,R7);
    R6=MIN(R2,R3); R7=MIN(R4,R5); R6=MIN(R6,R7); R6=R12-R6; R10=MAX(R10,R6);
    R2=R2 AND R11; R3=LSHIFT R3 BY 16; R2=R2 OR R3;
    R4=R4 AND R11; R5=LSHIFT R5 BY 16; R4=R4 OR R5;
    DM(I2,M6)=R2; DM(I3,M6)=R4;
    R8=R8-R14; COMP(R8,R12); IF GT JUMP _sb_restore_pair;
_sb_restore_copied:
    DM(_sb_restore + 28)=R10;
    R0=DM(_sb_restore + 24); R1=DM(_sb_restore + 20);
    COMP(R0,R1); IF NE JUMP _sb_restore_ok;
    R0=4;
_sb_restore_pad:
    DM(I2,M6)=R12; DM(I3,M6)=R12;
    R0=R0-R13; IF NE JUMP _sb_restore_pad;
    JUMP _sb_restore_ok;

_sb_restore_commit:
    COMP(R7,R6); IF NE JUMP _sb_restore_bad;
#ifdef SB_PROJECT_CAPACITY
    I1=_dv_buf_planes; R12=SB_GAIN_ROWS; R13=1;
#else
    I1=_dv_buf_planes; R12=32; R13=1;
#endif
_sb_restore_find:
    R0=DM(I1,M5); R0=PASS R0; IF EQ JUMP _sb_restore_gain;
    R0=DM(I1,M6); R0=DM(I1,M6); R0=DM(I1,M6);
    R12=R12-R13; IF NE JUMP _sb_restore_find;
    JUMP _sb_restore_bad;
_sb_restore_gain:
    // Reproduce the capture gain from the maximum signed magnitude.
    R0=DM(_sb_restore + 28); R1=26624; R0=MAX(R0,R1);
    F0=FLOAT R0; R2=0x40000000; R3=0x48a6ca3d;
    F1=RECIPS F0;
    F5=F0*F1; F5=F2-F5; F1=F1*F5;
    F5=F0*F1; F5=F2-F5; F1=F1*F5;
    F1=F1*F3;
    R4=DM(_sb_restore + 12); R5=DM(_sb_restore + 16);
    R0=32; R4=R4+R0; R5=LSHIFT R5 BY -1; R5=R5+R4;
    R0=_lv_pool_window; R7=R4+R0; R8=R5+R0;
    DM(I1,M6)=R7; DM(I1,M6)=R8; DM(I1,M6)=R1;
#ifdef SB_PROJECT_CAPACITY
    R11=1; JUMP _sb_index_gain;
_sb_restore_indexed:
#endif
    R0=DM(_dv_buf_active); R0=R0+R13; DM(_dv_buf_active)=R0;
    R0=DM(_sb_restore + 8); DM(_sb_state + 4)=R0;
    // Preserve the midpoint for overlap checks and share the single
    // plane between both native readers. Never add the tag to a PCM pointer.
    R0=DM(_sb_restore + 36); R0=PASS R0; IF EQ JUMP _sb_restore_publish;
    R5=R5 OR R0; R8=R7;
_sb_restore_publish:
    // Native readers test word zero. Publish that word last.
    DM(1,I4)=R8; DM(2,I4)=R6; R0=48000; DM(3,I4)=R0;
    DM(4,I4)=R13; DM(5,I4)=R4; DM(6,I4)=R5; DM(7,I4)=R10;
    DM(I4,M5)=R7;
_sb_restore_end:
    R0=0; DM(_sb_restore + 4)=R0;
_sb_restore_ok:
    R1=SB_RESTORE_OK; JUMP _sb_restore_ack;
_sb_restore_bad:
    R1=SB_RESTORE_REJECT;
_sb_restore_ack:
    R0=DM(_lv_request_tag + 8); R0=R0 OR R1;
    DM(_sb_pinned + 4)=R0; DM(_sb_pinned)=R9;
    JUMP _lv_event_returned;
