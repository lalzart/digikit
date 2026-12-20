#ifndef SKETCHBOOK_PERSISTENCE_H
#define SKETCHBOOK_PERSISTENCE_H
#include "live.h"

/* Only set this on a fresh disposable simulator card. The factory state has
 * no trustworthy project identity. It starts T2 on sample 1. */
#ifndef SB_EMULATOR_PROJECT
#define SB_EMULATOR_PROJECT 0
#endif
#if SB_PROJECT_RESIDENCY
uint32_t sb_slot_save_begin(uint32_t slot);
uint32_t sb_manage_name_begin(void);
void sb_manage_name_end(uint32_t epoch);
uint32_t sb_manage_save_begin(uint32_t slot);
uint32_t sb_manage_rename_begin(uint32_t slot);
void sb_manage_end(uint32_t slot, uint32_t epoch, int success);
void sb_manage_cleared(uint32_t slot);
void sb_hold_tick(void);
void sb_slot_save_end(uint32_t slot, uint32_t epoch);
extern volatile uint32_t sb_slot_save_probe[8];
void sb_pattern_snapshot(uint32_t clipboard, uint32_t kit);
void sb_pattern_apply(uint32_t kit, uint32_t clipboard);
extern volatile uint32_t sb_pattern_probe[8];
int sb_persist_editable(uint32_t kit);
int sb_persist_accepts(uint32_t row, uint32_t track);
uint32_t sb_persist_resident_token(uint32_t index);
int sb_persist_resident_label(uint32_t index, uint32_t token, char *out, uint32_t size);
uint32_t sb_src_binding(uint32_t track);
int32_t sb_assign_resident(uint32_t index, uint32_t token, uint32_t track);
int sb_persist_selectable(uint32_t index, uint32_t token);
int32_t sb_persist_selected(uint32_t index, uint32_t token, uint32_t track);
uint32_t sb_persist_unlinked(void);
int sb_persist_drained(void);
void sb_persist_reset(void);
void sb_persist_auto(void);
extern volatile uint32_t sb_transition_probe[8];
#endif
uint32_t sb_persist_revision(void);
int sb_persist_visible(uint32_t index, uint32_t token);
int sb_persist_label(uint32_t index, uint32_t token, char *out, uint32_t size);
int sb_persist_releasable(uint32_t index, uint32_t token, int automatic);
void sb_persist_released(uint32_t index, uint32_t token);
void sb_persist_open(dk_live_save_context *out);
void sb_persist_tick(void);
int32_t sb_persist_retry(void);
void sb_persist_close(void);
void sb_persist_changed(uint32_t track);
int32_t sb_persist_placed(uint32_t row, uint32_t track);
int32_t lv_export_receipt(uint32_t epoch, uint32_t token, uint32_t *bytes, uint32_t *stream_hash,
                          uint32_t *file_hash);
#endif
