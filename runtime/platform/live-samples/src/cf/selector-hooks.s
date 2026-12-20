/* Native selector ABI from the preserved Sketch117 port. Every destination
 * is an authenticated patchkit site, not a hardcoded firmware address. */
    .text
    .even
    .globl live_selector_count_hook
live_selector_count_hook:
    lea -64(%sp),%sp
    movem.l %d0-%d7/%a0-%a6,(%sp)
    move.w %sr,%d0
    move.l %d0,60(%sp)
    move.l %a3,-(%sp)
    jsr live_selector_count
    addq.l #4,%sp
    move.l %d0,-(%sp)
    move.l 64(%sp),%d1
    move.w %d1,%sr
    move.l (%sp),%a0
    cmpa.l %a0,%a4
    movem.l 4(%sp),%d0-%d7/%a0-%a6
    lea 68(%sp),%sp
    beq.w .Lcount_done
    jmp selector_loop
.Lcount_done:
    jmp selector_count_done
    .globl live_selector_initial_hook
live_selector_initial_hook:
    lea -64(%sp),%sp
    movem.l %d0-%d7/%a0-%a6,(%sp)
    move.w %sr,%d0
    move.l %d0,60(%sp)
    move.l %a2,-(%sp)
    jsr live_selector_active
    addq.l #4,%sp
    tst.l %d0
    beq.w .Linitial_native
    move.l %a2,-(%sp)
    jsr live_selector_initial
    addq.l #4,%sp
    move.l %d0,(%sp)
    move.l 60(%sp),%d0
    move.w %d0,%sr
    movem.l (%sp),%d0-%d7/%a0-%a6
    lea 64(%sp),%sp
    jmp selector_initial_done
.Linitial_native:
    move.l 60(%sp),%d0
    move.w %d0,%sr
    movem.l (%sp),%d0-%d7/%a0-%a6
    lea 64(%sp),%sp
    jmp original_selector_initial
    .globl live_selector_resolve_hook
live_selector_resolve_hook:
    lea -64(%sp),%sp
    movem.l %d0-%d7/%a0-%a6,(%sp)
    move.w %sr,%d0
    move.l %d0,60(%sp)
    jsr live_selector_enabled
    tst.l %d0
    beq.w .Lresolve_native
    move.l (%sp),%d0
    move.l %d0,-(%sp)
    move.l %d2,-(%sp)
    jsr live_selector_resolve
    addq.l #8,%sp
    move.l %d0,(%sp)
    move.l %d0,8(%sp)
    move.l 60(%sp),%d0
    move.w %d0,%sr
    movem.l (%sp),%d0-%d7/%a0-%a6
    lea 64(%sp),%sp
    jmp selector_resolve_done
.Lresolve_native:
    move.l 60(%sp),%d0
    move.w %d0,%sr
    movem.l (%sp),%d0-%d7/%a0-%a6
    lea 64(%sp),%sp
    jmp original_selector_resolve
    .globl live_selector_normal_hook
live_selector_normal_hook:
    lea -64(%sp),%sp
    movem.l %d0-%d7/%a0-%a6,(%sp)
    move.w %sr,%d0
    move.l %d0,60(%sp)
    move.l (%sp),%d0
    move.l %d0,-(%sp)
    move.l (%a2),-(%sp)
    jsr live_selector_normal
    addq.l #8,%sp
    move.l %d0,(%sp)
    move.l 60(%sp),%d0
    move.w %d0,%sr
    movem.l (%sp),%d0-%d7/%a0-%a6
    lea 64(%sp),%sp
    jmp original_selector_normal
    .globl live_selector_format_hook
live_selector_format_hook:
    lea -64(%sp),%sp
    movem.l %d0-%d7/%a0-%a6,(%sp)
    move.w %sr,%d0
    move.l %d0,60(%sp)
    move.l 72(%sp),-(%sp)
    move.l 72(%sp),-(%sp)
    move.l %a0,-(%sp)
    jsr live_selector_format_custom
    lea 12(%sp),%sp
    tst.l %d0
    beq.w .Lformat_native
    move.l 32(%sp),%d0
    move.l %d0,(%sp)
    move.l 60(%sp),%d0
    move.w %d0,%sr
    movem.l (%sp),%d0-%d7/%a0-%a6
    lea 64(%sp),%sp
    rts
.Lformat_native:
    move.l 60(%sp),%d0
    move.w %d0,%sr
    movem.l (%sp),%d0-%d7/%a0-%a6
    lea 64(%sp),%sp
    jmp original_selector_format
