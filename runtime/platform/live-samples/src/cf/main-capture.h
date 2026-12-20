#ifndef SKETCH_MAIN_CAPTURE_H
#define SKETCH_MAIN_CAPTURE_H
#include "live.h"
int32_t sb_cue_begin(uint32_t row);
void sb_cue_stop(void);
void sb_cue_done(uint32_t ack);
void sb_cue_status(uint32_t *busy, int32_t *result);
int sb_active(void);
int sb_available(void);
uint32_t sb_destinations(void);
void sb_capture_meter(dk_live_meter *out);
int sb_pin_busy(uint32_t index);
void sb_close(void);
#if SB_PROJECT_RESIDENCY
void sb_reopen(void);
#endif
uint32_t sb_binding_revision(uint32_t kit, uint32_t track, uint32_t slot);
void sb_machine_changed(uint32_t kit, uint32_t track, uint32_t type, uint32_t revision);
int sb_unbind_default(uint32_t kit, uint32_t track, uint32_t slot, uint32_t revision);
void sb_leave_kit(uint32_t kit, uint32_t epoch);
void sb_bind(uint32_t kit, uint32_t track, uint32_t origin);
int32_t sb_arm(struct lv_operation *);
void sb_abort(int32_t reason);
void sb_tick(uint32_t project, uint32_t wrapper);
void sb_receive(const volatile uint32_t *reply);
uint32_t sb_frame(uint32_t len, uint16_t *frame, uint32_t *packet);
#endif
