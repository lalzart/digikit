#ifndef SKETCHBOOK_PIN_H
#define SKETCHBOOK_PIN_H
#include "live.h"
/* The capture/restore phase serializes the pending reservation. Consume a
 * free row before publication or on an ambiguous transfer to the DSP. */
uint32_t sb_pin_next(void);
int sb_pin_claim(uint32_t index, int failed);
int32_t sb_pin_release(uint32_t index, uint32_t token, int automatic);
int sb_pin_releasing(void);
int32_t sb_pin_empty(uint32_t index);
int32_t sb_pin_start(uint32_t target);
uint32_t sb_pin_frame(uint32_t *packet);
void sb_pin_reply(uint32_t epoch, uint32_t identity);
int sb_pin_tick(void);
void sb_pin_invalidate(void);
#if SB_PROJECT_RESIDENCY
void sb_pin_reset(void);
int sb_pin_handoff(uint32_t pin, uint32_t row, uint32_t token);
#endif
int sb_pin_held(uint32_t generation);
#endif
