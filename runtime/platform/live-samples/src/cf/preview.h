#ifndef LIVE_PREVIEW_H
#define LIVE_PREVIEW_H
#include "live.h"
int32_t lv_preview_begin(uint32_t row);
void lv_preview_stop(void);
void lv_preview_quiesce(void);
void lv_preview_status(uint32_t *busy, int32_t *result);
int lv_preview_id(uint32_t id);
int32_t lv_preview_open(const uint32_t *key, uint32_t *handle, uintptr_t caller);
int32_t lv_preview_size(uint32_t id);
int32_t lv_preview_read(uint8_t *destination, uint32_t count, uint32_t *handle, uintptr_t caller);
int32_t lv_preview_close(uint32_t *handle);
#endif
