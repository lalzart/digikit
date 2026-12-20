| The renderer service owns the two control words while its module is loaded.
| The stock SRC constructor may run before selection or again after it.
    .section .text
    .globl capi_src_rebuild
capi_src_rebuild:
    move.l %d0,-(%sp)
    move.l capi_parameter,%d0
    move.l %d0,0x4293b9c8
    move.l (%sp)+,%d0
    jmp 0x401c4c7c

    .section .rodata
    .balign 4
    .globl capi_host
capi_host:
    .long 0x43504831,1
    .long _dl_area + 523648
    .long capi_parameter
    .long 0x4293b9c8

    .section .bss
    .balign 4
capi_parameter:
    .space 4
