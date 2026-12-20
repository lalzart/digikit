// Entered only from the LP0 retirement page handler. The CPU stops all
// producers before sending a project drain. Serial numbers never rewind.
// _ex_wait[9] is a closed epoch fence, independent of the eight reply words.
    R0=DM(_lv_request_tag + 4); R1=DM(_ex_wait);
    COMPU(R0,R1); IF LE JUMP _lv_event_returned;
    R11=DM(_lv_request_tag + 8); R1=DM(_ex_wait + 36);
    R0=DM(_lv_request_tag + 24); R0=PASS R0; IF NE JUMP _sb_drain;
    COMPU(R11,R1); IF LE JUMP _lv_event_returned;
    JUMP _sb_retire_accept;

_sb_drain:
    R2=0x53424452; COMP(R0,R2); IF NE JUMP _sb_unlink;
    R11=PASS R11; IF EQ JUMP _lv_event_returned;
    COMPU(R11,R1); IF LT JUMP _lv_event_returned;
    R1=DM(_sb_state + 4); COMPU(R11,R1); IF LT JUMP _lv_event_returned;
    R1=DM(_sb_state + 8); R0=2; COMP(R1,R0); IF EQ JUMP _lv_event_returned;
    R1=DM(_sb_restore + 8); COMPU(R11,R1); IF LT JUMP _lv_event_returned;
    JUMP _sb_drain_interval;

_sb_unlink:
    // A committed unlink applies only to the *open* project. Decode
    // one zero-based restore row, never an F pin or a live descriptor.
    COMPU(R11,R1); IF LE JUMP _lv_event_returned;
    R1=DM(_sb_state + 4); COMP(R11,R1); IF NE JUMP _lv_event_returned;
    R1=DM(_sb_restore + 4); R1=PASS R1; IF NE JUMP _lv_event_returned;
    R2=0x534c0000; R9=R0-R2;
#ifdef SB_PROJECT_CAPACITY
    R2=SB_SAVED_ROWS;
#else
    R2=32;
#endif
    COMPU(R9,R2); IF GE JUMP _lv_event_returned;
    R9=LSHIFT R9 BY 5; R2=_sb_pins + 512; R9=R9+R2;
_sb_drain_interval:
    R12=DM(_lv_request_tag + 12); R12=PASS R12; IF EQ JUMP _lv_event_returned;
    R0=0xffff; COMPU(R12,R0); IF GE JUMP _lv_event_returned;

    // Check the full page interval before deriving either plane address.
    R6=DM(_lv_request_tag + 16); R8=DM(_lv_request_tag + 20);
    R0=_lv_pool_window; COMPU(R6,R0); IF LT JUMP _lv_event_returned;
    COMPU(R6,R8); IF GE JUMP _lv_event_returned;
    R1=R8-R0; R2=0x18800000; COMPU(R1,R2); IF GT JUMP _lv_event_returned;
    R2=R6-R0; R1=R1 OR R2; R3=8191; R1=R1 AND R3; IF NE JUMP _lv_event_returned;
    R0=32; R5=R6+R0; R7=R8-R6; R7=LSHIFT R7 BY -1; R7=R5+R7;
    R0=DM(_lv_request_tag + 24); R1=0x53424452; COMP(R0,R1); IF EQ JUMP _sb_drain_all;

    // Verify token and both absolute and relative planes before the first
    // store. Other descriptors, readers and gain entries remain visible
    // to the regular two-pass scan until they truly stop using this PCM.
    M5=0; L4=0; I4=R9;
    R0=DM(7,I4); COMP(R0,R12); IF NE JUMP _lv_event_returned;
    R0=DM(I4,M5); COMP(R0,R5); IF NE JUMP _lv_event_returned;
    R1=_lv_pool_window;
    R0=DM(5,I4); R0=R0+R1; COMP(R0,R5); IF NE JUMP _lv_event_returned;
    R0=DM(6,I4); R2=0xfffffffe; R2=R0 AND R2; R2=R2+R1;
    COMP(R2,R7); IF NE JUMP _lv_event_returned;
    R1=1; R0=R0 AND R1; IF EQ JUMP _sb_unlink_right;
    R2=R5;
_sb_unlink_right:
    R0=DM(1,I4); COMP(R0,R2); IF NE JUMP _lv_event_returned;
    R0=0; DM(I4,M5)=R0; DM(1,I4)=R0; DM(2,I4)=R0; DM(3,I4)=R0;
    DM(4,I4)=R0; DM(5,I4)=R0; DM(6,I4)=R0; DM(7,I4)=R0;
    JUMP _sb_retire_accept;

_sb_drain_all:
    // First check every overlapping descriptor and gain. A conflicting
    // alias at the end of the table must leave even the first row intact.
    // A cancelled or already unpinned take may have no descriptors.
    M5=0; L4=0; R14=0;
_sb_drain_pass:
    R13=0; R15=32; R9=_ex_live; R10=_ex_live + 128;
_sb_drain_row:
    I4=R9; R0=DM(I4,M5); R0=PASS R0; IF EQ JUMP _sb_drain_next;
    R1=DM(1,I4);
    R14=PASS R14; IF NE JUMP _sb_drain_detach;
    // Gain rows already contain the physical midpoint. A mono descriptor
    // has two identical playback addresses. Recover its midpoint from
    // metadata before checking the complete interval, including slack.
    R2=2; COMP(R13,R2); IF EQ JUMP _sb_drain_geometry;
    R2=DM(6,I4); R3=1; R3=R2 AND R3; IF EQ JUMP _sb_drain_geometry;
    COMP(R1,R0); IF NE JUMP _lv_event_returned;
    R2=R2-R3; R1=_lv_pool_window; R1=R1+R2;
_sb_drain_geometry:
    COMPU(R1,R0); IF LE JUMP _lv_event_returned;
    // A matching token in a different block is a stale address, even
    // when the requested interval itself no longer contains a descriptor.
    R2=2; COMP(R13,R2); IF EQ JUMP _sb_drain_overlap;
    R3=DM(7,I4); COMP(R3,R12); IF NE JUMP _sb_drain_overlap;
    COMP(R0,R5); IF NE JUMP _lv_event_returned;
_sb_drain_overlap:
    R2=32; R3=R0-R2; COMPU(R3,R8); IF GE JUMP _sb_drain_next;
    R3=R1-R0; R3=R3+R1; R3=R3-R2; COMPU(R3,R6); IF LE JUMP _sb_drain_next;
    COMP(R0,R5); IF NE JUMP _lv_event_returned;
    COMP(R1,R7); IF NE JUMP _lv_event_returned;
    R2=2; COMP(R13,R2); IF EQ JUMP _sb_drain_next;
    R0=DM(7,I4); COMP(R0,R12); IF NE JUMP _lv_event_returned;
    R1=_lv_pool_window;
    R0=DM(5,I4); R0=R0+R1; COMP(R0,R5); IF NE JUMP _lv_event_returned;
    R0=DM(6,I4); R2=0xfffffffe; R0=R0 AND R2;
    R0=R0+R1; COMP(R0,R7); IF NE JUMP _lv_event_returned;
    JUMP _sb_drain_next;

_sb_drain_detach:
    COMP(R0,R5); IF NE JUMP _sb_drain_next;
    R0=0; DM(I4,M5)=R0; DM(1,I4)=R0; DM(2,I4)=R0; DM(3,I4)=R0;
    DM(4,I4)=R0; DM(5,I4)=R0; DM(6,I4)=R0; DM(7,I4)=R0;
_sb_drain_next:
    R9=R9+R15; COMPU(R9,R10); IF LT JUMP _sb_drain_row;
    R0=1; R13=R13+R0; COMP(R13,R0); IF NE JUMP _sb_drain_after_pins;
#ifdef SB_PROJECT_CAPACITY
    R9=_sb_pins; R10=_sb_pins + SB_PIN_BYTES; JUMP _sb_drain_row;
#else
    R9=_sb_pins; R10=_sb_pins + 1536; JUMP _sb_drain_row;
#endif
_sb_drain_after_pins:
    R14=PASS R14; IF NE JUMP _sb_retire_accept;
    R0=2; COMP(R13,R0); IF NE JUMP _sb_drain_seal;
    R15=12; R9=_dv_buf_planes;
#ifdef SB_PROJECT_CAPACITY
    R10=_dv_buf_planes + SB_GAIN_BYTES;
#else
    R10=_dv_buf_planes + 384;
#endif
    JUMP _sb_drain_row;

_sb_drain_seal:
    // LP0 serialization guarantees the preceding cancelled restore page
    // has finished. The fence rejects later pages and old frame commands.
    DM(_ex_wait + 36)=R11;
    R0=0; DM(_sb_state + 4)=R0; DM(_sb_restore + 4)=R0;
    DM(_sb_pinned)=R0; DM(_sb_pinned + 4)=R0; DM(_sb_cue_ready)=R0;
    R14=1; JUMP _sb_drain_pass;
    // Active lanes, cached PCM, the gain row and the acknowledgement
    // stay with the normal post-render two-pass retirement protocol.
_sb_retire_accept:
