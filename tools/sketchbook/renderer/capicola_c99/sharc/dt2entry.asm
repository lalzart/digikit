// dt2entry.asm -- the firmware's calls into dt2gen.c. GNU AGPL-3.0.
//
// cc_dt2_entry: STRETCH's call site (sw 0x1c6af1) -> cc_dt2_stretch.
// cc_dt2_rp_entry: the shared generator's call site (sw 0x1c6b00), taken by every
// other sample machine: REPITCH, GRID and SLICE (the DSP's machine types 3, 4 and
// 5, the voice's parameter record word 0x13) -> cc_dt2_repitch; any other type
// jumps on to the stock generator at 0x1c4ecf with the call's state untouched
// (only R0, R1 and I4 used, all scratch at a call). Both entries also go to the
// stock code when the voice's CAPI switch (slot 2) is off (parameter record word
// 4 = 0).
//
// The dispatch is compiled code that expects R3, R5, R6, R7 kept across the call
// (as well as R9-R11, R13-R15, which selcc keeps itself); selcc treats R3 and
// R5-R7 as scratch. So: save them, call the C, restore. R4/R8/R12 pass through.
.SECTION/PM seg_pmco;

.GLOBAL cc_dt2_entry.;
cc_dt2_entry.:
// CAPI off (the voice's parameter record word 4, the DSP's on/off copy of the
// SRC page's slot 2, is 0): the stock STRETCH, with the call's state untouched
      R0 = 0x2412CC;                // voice records
      R0 = R4 - R0;
      R1 = 2222;
      R0 = R0 * R1 (SSI);
      R1 = -20;
      R0 = LSHIFT R0 BY R1;         // v = offset * 2222 >> 20 (exact for v < 32)
      R2 = PASS R0;                 // (v, for .pf)
      R1 = -1;
      R0 = LSHIFT R0 BY R1;
      R1 = 0x60;
      R0 = R0 * R1 (SSI);
      R1 = 0x2559BA;
      R0 = R0 + R1;
      I4 = R0;
      R0 = DM(0, I4);
      R1 = 65535;
      R0 = R0 AND R1;
      R1 = 128;
      COMP(R0, R1);
      IF LT JUMP .st_stock;
      R1 = 256;
      COMP(R0, R1);
      IF GT JUMP .st_stock;
      CALL .pf;                     // a right voice its left voice rendered: copied
      R0 = PASS R0;
      IF NE JUMP .pf_ret;
      I7=MODIFY (I7,-0x9)(NW);
      DM(-3, I6) = R3;
      DM(-4, I6) = R5;
      DM(-5, I6) = R6;
      DM(-6, I6) = R7;
      DM(-7, I6) = R4;              // (for the C, if the fast path declines)
      DM(-8, I6) = R8;
      DM(-9, I6) = R12;
      R2 = I6;
      CJUMP cc_bfast2. (DB);   // render.asm: plan B's ordinary block in assembly
      DM(I7, M7) = R2;
      DM(I7, M7) = .bf2_r - 1;
.bf2_r:
      R0 = PASS R0;
      IF NE JUMP .ret;
      R4 = DM(-7, I6);
      R8 = DM(-8, I6);
      R12 = DM(-9, I6);
      R2 = I6;
      CJUMP cc_dt2_stretch. (DB);
      DM(I7, M7) = R2;
      DM(I7, M7) = .ret - 1;
.ret:
      R3 = DM(-3, I6);
      R5 = DM(-4, I6);
      R6 = DM(-5, I6);
      R7 = DM(-6, I6);
      I12 = DM(M7, I6);
      NOP;
      JUMP (M14, I12) (DB);
      NOP;
      RFRAME;
// the stock generator at 0x1c5576, timed: its cycles to cc_diag_stock (dt2gen.c,
// capload's stock figures); R3, R5-R7 kept for the firmware, as cc_dt2_entry does
.st_stock:
#ifdef GEN_NO_DIAG
      JUMP 0x1C5576;              // (a release build: the stock generator untimed, the call's state untouched)
#endif
      I7=MODIFY (I7,-0x8)(NW);
      DM(-3, I6) = R3;
      DM(-4, I6) = R5;
      DM(-5, I6) = R6;
      DM(-6, I6) = R7;
      DM(-7, I6) = R4;              // the voice record
      R0 = EMUCLK;
      DM(-8, I6) = R0;
      R2 = I6;
      CJUMP 0x1C5576 (DB);
      DM(I7, M7) = R2;
      DM(I7, M7) = .st_stock_ret - 1;
.st_stock_ret:
      R0 = EMUCLK;
      R1 = DM(-8, I6);
      R8 = R0 - R1;                 // its cycles
      R4 = DM(-7, I6);
      R12 = 0;
      R2 = I6;
      CJUMP cc_diag_stock. (DB);
      DM(I7, M7) = R2;
      DM(I7, M7) = .st_stock_dret - 1;
.st_stock_dret:
      R3 = DM(-3, I6);
      R5 = DM(-4, I6);
      R6 = DM(-5, I6);
      R7 = DM(-6, I6);
      I12 = DM(M7, I6);
      NOP;
      JUMP (M14, I12) (DB);
      NOP;
      RFRAME;
.cc_dt2_entry..end:
      .type cc_dt2_entry.,STT_FUNC;

.GLOBAL cc_dt2_rp_entry.;
cc_dt2_rp_entry.:
      R0 = 0x2412CC;                // voice records
      R0 = R4 - R0;                 // offset
      R1 = 2222;
      R0 = R0 * R1 (SSI);
      R1 = -20;
      R0 = LSHIFT R0 BY R1;         // v = offset * 2222 >> 20 (exact for v < 32)
      R2 = PASS R0;                 // (v, for .pf)
      R1 = 0xDC;
      R0 = R0 * R1 (SSI);
      R1 = 0x250738;                // parameter records + 0x4c
      R0 = R0 + R1;
      I4 = R0;
      R0 = DM(0, I4);               // machine type (the DSP's: 3 REPITCH, 4 GRID, 5 SLICE)
      R1 = 3;
      COMP(R0, R1);
      IF LT JUMP .sh_stock;          // SAMPLE, WERP: the stock generator
      R1 = 5;
      COMP(R0, R1);
      IF GT JUMP .sh_stock;
#ifdef GEN_SLICE_MODE
      R1 = 4;                       // a test image (dt2gen.c GEN_SLICE_MODE): GRID and SLICE always ours
      COMP(R0, R1);
      IF GE JUMP .rp_on;
#endif
      R0 = I4;
      R1 = 0x3C;
      R0 = R0 - R1;                 // word 4 of the same record (+0x10)
      I4 = R0;
      R0 = DM(0, I4);
      R0 = PASS R0;
      IF EQ JUMP .sh_stock;          // CAPI off: the stock machine
.rp_on:
      CALL .pf;                     // a right voice its left voice rendered: copied
      R0 = PASS R0;
      IF NE JUMP .pf_ret;
      I7=MODIFY (I7,-0x9)(NW);
      DM(-3, I6) = R3;
      DM(-4, I6) = R5;
      DM(-5, I6) = R6;
      DM(-6, I6) = R7;
      DM(-7, I6) = R4;              // (for the C, if the fast path declines)
      DM(-8, I6) = R8;
      DM(-9, I6) = R12;
      R2 = I6;
      CJUMP cc_bfast3. (DB);   // render.asm: plan B's ordinary block in assembly
      DM(I7, M7) = R2;
      DM(I7, M7) = .bf3_r - 1;
.bf3_r:
      R0 = PASS R0;
      IF NE JUMP .rp_ret;
      R4 = DM(-7, I6);
      R8 = DM(-8, I6);
      R12 = DM(-9, I6);
      R2 = I6;
      CJUMP cc_dt2_repitch. (DB);
      DM(I7, M7) = R2;
      DM(I7, M7) = .rp_ret - 1;
.rp_ret:
      R3 = DM(-3, I6);
      R5 = DM(-4, I6);
      R6 = DM(-5, I6);
      R7 = DM(-6, I6);
      I12 = DM(M7, I6);
      NOP;
      JUMP (M14, I12) (DB);
      NOP;
      RFRAME;
// the stock generator at 0x1c4ecf, timed: its cycles to cc_diag_stock (dt2gen.c,
// capload's stock figures); R3, R5-R7 kept for the firmware, as cc_dt2_entry does
.sh_stock:
#ifdef GEN_NO_DIAG
      JUMP 0x1C4ECF;              // (a release build: the stock generator untimed, the call's state untouched)
#endif
      I7=MODIFY (I7,-0x8)(NW);
      DM(-3, I6) = R3;
      DM(-4, I6) = R5;
      DM(-5, I6) = R6;
      DM(-6, I6) = R7;
      DM(-7, I6) = R4;              // the voice record
      R0 = EMUCLK;
      DM(-8, I6) = R0;
      R2 = I6;
      CJUMP 0x1C4ECF (DB);
      DM(I7, M7) = R2;
      DM(I7, M7) = .sh_stock_ret - 1;
.sh_stock_ret:
      R0 = EMUCLK;
      R1 = DM(-8, I6);
      R8 = R0 - R1;                 // its cycles
      R4 = DM(-7, I6);
      R12 = 1;
      R2 = I6;
      CJUMP cc_diag_stock. (DB);
      DM(I7, M7) = R2;
      DM(I7, M7) = .sh_stock_dret - 1;
.sh_stock_dret:
      R3 = DM(-3, I6);
      R5 = DM(-4, I6);
      R6 = DM(-5, I6);
      R7 = DM(-6, I6);
      I12 = DM(M7, I6);
      NOP;
      JUMP (M14, I12) (DB);
      NOP;
      RFRAME;
.cc_dt2_rp_entry..end:
      .type cc_dt2_rp_entry.,STT_FUNC;

// .pf: a right voice (v = R2 odd) whose left voice rendered its channel this
// frame (dt2gen.c gen_wsola's stereo pass: GEN_TAPE_INFO at 0x2dee38 = {v - 1,
// n}): its n = R12 samples copied from GEN_ROUT (0x2de9b0) to out (R8), the info
// marked used (-1); the left voice has set this voice's state and PHASE. R0 = 1
// when done so; else R0 = 0 and R4, R8, R12 as they were (for the C). Uses R0,
// R1, R4, I4; I5 kept.
.pf:
      R1 = 1;
      R1 = R2 AND R1;
      IF EQ JUMP .pf_no;            // a left voice
      R0 = DM(0x2DEE38);            // the voice that rendered this frame's right channel
      R1 = 1;
      R1 = R2 - R1;
      COMP(R0, R1);
      IF NE JUMP .pf_no;
      R0 = DM(0x2DEE3C);            // and its n
      COMP(R0, R12);
      IF NE JUMP .pf_no;
      R12 = PASS R12;
      IF LE JUMP .pf_no;
      R0 = -1;
      DM(0x2DEE38) = R0;
      R4 = I5;
      I5 = R8;
      I4 = 0x2DE9B0;
      R1 = 1;
.pf_cp:
      R0 = DM(0, I4);
      I4=MODIFY (I4,0x1)(NW);
      DM(0, I5) = R0;
      I5=MODIFY (I5,0x1)(NW);
      R12 = R12 - R1;
      IF GT JUMP .pf_cp;
      I5 = R4;
      R0 = 1;
      RTS;
.pf_no:
      R0 = 0;
      RTS;
// the return of an entry that .pf served
.pf_ret:
      I12 = DM(M7, I6);
      NOP;
      JUMP (M14, I12) (DB);
      NOP;
      RFRAME;

// cc_emuclk: the core's cycle counter (GEN_DIAG's load figures)
.GLOBAL cc_emuclk.;
cc_emuclk.:
      R0 = EMUCLK;
      I12 = DM(M7, I6);
      JUMP (M14, I12) (DB);
      NOP;
      RFRAME;
.cc_emuclk..end:
      .type cc_emuclk.,STT_FUNC;


.SECTION/SW seg_cold;
.EXTERN lab_capi_status.;
.GLOBAL lab_capi_frame;
lab_capi_frame:
BIT CLR MODE1 0x200000;
DM(0x9d14c3c8)=R0;
R0=R1; DM(0x9d14c3cc)=R0;
R0=R2; DM(0x9d14c3d0)=R0;
R0=R3; DM(0x9d14c3d4)=R0;
R0=R4; DM(0x9d14c3d8)=R0;
R0=R5; DM(0x9d14c3dc)=R0;
R0=R6; DM(0x9d14c3e0)=R0;
R0=R7; DM(0x9d14c3e4)=R0;
R0=R8; DM(0x9d14c3e8)=R0;
R0=R9; DM(0x9d14c3ec)=R0;
R0=R10; DM(0x9d14c3f0)=R0;
R0=R11; DM(0x9d14c3f4)=R0;
R0=R12; DM(0x9d14c3f8)=R0;
R0=R13; DM(0x9d14c3fc)=R0;
R0=R14; DM(0x9d14c400)=R0;
R0=R15; DM(0x9d14c404)=R0;
R0=I0; DM(0x9d14c408)=R0;
R0=I1; DM(0x9d14c40c)=R0;
R0=I2; DM(0x9d14c410)=R0;
R0=I3; DM(0x9d14c414)=R0;
R0=I4; DM(0x9d14c418)=R0;
R0=I5; DM(0x9d14c41c)=R0;
R0=I6; DM(0x9d14c420)=R0;
R0=I7; DM(0x9d14c424)=R0;
R0=I8; DM(0x9d14c428)=R0;
R0=I9; DM(0x9d14c42c)=R0;
R0=I10; DM(0x9d14c430)=R0;
R0=I11; DM(0x9d14c434)=R0;
R0=I12; DM(0x9d14c438)=R0;
R0=I13; DM(0x9d14c43c)=R0;
R0=I14; DM(0x9d14c440)=R0;
R0=I15; DM(0x9d14c444)=R0;
R0=M0; DM(0x9d14c448)=R0;
R0=M1; DM(0x9d14c44c)=R0;
R0=M2; DM(0x9d14c450)=R0;
R0=M3; DM(0x9d14c454)=R0;
R0=M4; DM(0x9d14c458)=R0;
R0=M5; DM(0x9d14c45c)=R0;
R0=M6; DM(0x9d14c460)=R0;
R0=M7; DM(0x9d14c464)=R0;
R0=M8; DM(0x9d14c468)=R0;
R0=M9; DM(0x9d14c46c)=R0;
R0=M10; DM(0x9d14c470)=R0;
R0=M11; DM(0x9d14c474)=R0;
R0=M12; DM(0x9d14c478)=R0;
R0=M13; DM(0x9d14c47c)=R0;
R0=M14; DM(0x9d14c480)=R0;
R0=M15; DM(0x9d14c484)=R0;
R0=L0; DM(0x9d14c488)=R0;
R0=L1; DM(0x9d14c48c)=R0;
R0=L2; DM(0x9d14c490)=R0;
R0=L3; DM(0x9d14c494)=R0;
R0=L4; DM(0x9d14c498)=R0;
R0=L5; DM(0x9d14c49c)=R0;
R0=L6; DM(0x9d14c4a0)=R0;
R0=L7; DM(0x9d14c4a4)=R0;
R0=L8; DM(0x9d14c4a8)=R0;
R0=L9; DM(0x9d14c4ac)=R0;
R0=L10; DM(0x9d14c4b0)=R0;
R0=L11; DM(0x9d14c4b4)=R0;
R0=L12; DM(0x9d14c4b8)=R0;
R0=L13; DM(0x9d14c4bc)=R0;
R0=L14; DM(0x9d14c4c0)=R0;
R0=L15; DM(0x9d14c4c4)=R0;
M5=0; M6=1; M7=-1; M14=1;
L0=0; L1=0; L2=0; L3=0; L4=0; L5=0; L6=0; L7=0; L8=0; L9=0; L10=0; L11=0; L12=0; L13=0; L14=0; L15=0;
I7=0x9d1478c8; I6=I7; R2=I6;
CJUMP lab_capi_status. (DB);
DM(I7,M7)=R2; DM(I7,M7)=lab_capi_frame_return-1;
lab_capi_frame_return:
R0=DM(0x9d14c4c4); L15=R0;
R0=DM(0x9d14c4c0); L14=R0;
R0=DM(0x9d14c4bc); L13=R0;
R0=DM(0x9d14c4b8); L12=R0;
R0=DM(0x9d14c4b4); L11=R0;
R0=DM(0x9d14c4b0); L10=R0;
R0=DM(0x9d14c4ac); L9=R0;
R0=DM(0x9d14c4a8); L8=R0;
R0=DM(0x9d14c4a4); L7=R0;
R0=DM(0x9d14c4a0); L6=R0;
R0=DM(0x9d14c49c); L5=R0;
R0=DM(0x9d14c498); L4=R0;
R0=DM(0x9d14c494); L3=R0;
R0=DM(0x9d14c490); L2=R0;
R0=DM(0x9d14c48c); L1=R0;
R0=DM(0x9d14c488); L0=R0;
R0=DM(0x9d14c484); M15=R0;
R0=DM(0x9d14c480); M14=R0;
R0=DM(0x9d14c47c); M13=R0;
R0=DM(0x9d14c478); M12=R0;
R0=DM(0x9d14c474); M11=R0;
R0=DM(0x9d14c470); M10=R0;
R0=DM(0x9d14c46c); M9=R0;
R0=DM(0x9d14c468); M8=R0;
R0=DM(0x9d14c464); M7=R0;
R0=DM(0x9d14c460); M6=R0;
R0=DM(0x9d14c45c); M5=R0;
R0=DM(0x9d14c458); M4=R0;
R0=DM(0x9d14c454); M3=R0;
R0=DM(0x9d14c450); M2=R0;
R0=DM(0x9d14c44c); M1=R0;
R0=DM(0x9d14c448); M0=R0;
R0=DM(0x9d14c444); I15=R0;
R0=DM(0x9d14c440); I14=R0;
R0=DM(0x9d14c43c); I13=R0;
R0=DM(0x9d14c438); I12=R0;
R0=DM(0x9d14c434); I11=R0;
R0=DM(0x9d14c430); I10=R0;
R0=DM(0x9d14c42c); I9=R0;
R0=DM(0x9d14c428); I8=R0;
R0=DM(0x9d14c424); I7=R0;
R0=DM(0x9d14c420); I6=R0;
R0=DM(0x9d14c41c); I5=R0;
R0=DM(0x9d14c418); I4=R0;
R0=DM(0x9d14c414); I3=R0;
R0=DM(0x9d14c410); I2=R0;
R0=DM(0x9d14c40c); I1=R0;
R0=DM(0x9d14c408); I0=R0;
R0=DM(0x9d14c404); R15=R0;
R0=DM(0x9d14c400); R14=R0;
R0=DM(0x9d14c3fc); R13=R0;
R0=DM(0x9d14c3f8); R12=R0;
R0=DM(0x9d14c3f4); R11=R0;
R0=DM(0x9d14c3f0); R10=R0;
R0=DM(0x9d14c3ec); R9=R0;
R0=DM(0x9d14c3e8); R8=R0;
R0=DM(0x9d14c3e4); R7=R0;
R0=DM(0x9d14c3e0); R6=R0;
R0=DM(0x9d14c3dc); R5=R0;
R0=DM(0x9d14c3d8); R4=R0;
R0=DM(0x9d14c3d4); R3=R0;
R0=DM(0x9d14c3d0); R2=R0;
R0=DM(0x9d14c3cc); R1=R0;
R0=DM(0x9d14c3c8);
JUMP 0x1c75a5;
