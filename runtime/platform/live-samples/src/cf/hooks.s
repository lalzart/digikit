/* OS1.17 sequencer ISR tail. Keep the interrupted register/SR state and
 * resume patchkit's authenticated displaced-instruction tail. */
    .text
    .even
    .globl live_clock_hook
live_clock_hook:
    lea -64(%sp),%sp
    movem.l %d0-%d7/%a0-%a6,(%sp)
    move.w %sr,%d0
    move.l %d0,60(%sp)
    jsr live_clock_observe
    move.l 60(%sp),%d0
    move.w %d0,%sr
    movem.l (%sp),%d0-%d7/%a0-%a6
    lea 64(%sp),%sp
    jmp live_clock_next

    .even
    .globl live_model_init_base
live_model_init_base:
    bsr.w live_init_state
    jmp live_model_init_base_next

    .even
    .globl live_model_init_complete
live_model_init_complete:
    bsr.w live_init_state
    jmp live_model_init_complete_next

/* The stock model constructors initialize adjacent flags. Keep every native
 * state 0..4. Only an invalid word in a new instance is initialized here.
 * The displaced flag stores set the CCR on return. */
live_init_state:
    move.l %d1,-(%sp)
    move.l 0xa4(%a2),%d1
    cmpi.l #4,%d1
    bls.b 1f
    clr.l 0xa4(%a2)
1:  move.l (%sp)+,%d1
    rts
