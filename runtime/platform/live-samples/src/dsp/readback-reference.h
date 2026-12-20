/* Symbols below are resolved by module.toml, with no fixed L2 state address. */
#include <stdint.h>
#include "../readback_protocol.h"
#include "../dsp/contract/dk_dt2_reply.inc"
#ifndef DSP_STATE
extern uint32_t _lv_rb_state[41], _lv_request_tag, _lv_slot_table, _lv_pool_window;
extern uint32_t _lv_reply_a, _lv_reply_b;
#define DSP_STATE ((uintptr_t)_lv_rb_state)
#define LP0_REQUEST ((uintptr_t)&_lv_request_tag + 4u)
#define SLOTS ((uintptr_t)&_lv_slot_table)
#define WINDOW ((uintptr_t)&_lv_pool_window)
extern uint32_t _sb_pins[128], _sb_cue_ack, _sb_state[10], _ex_wait[10], _ex_live[32];
#define RB_VOICE(n) (*(volatile uint32_t *)(uintptr_t)(0x2412ccu + 0x1d8u * (n)))
#endif
#define CHUNK 0x1000u
#define POOL_BYTES 0x18800000u
#define READBACK_MAX_CHANNEL_BYTES 0x2bf200u
