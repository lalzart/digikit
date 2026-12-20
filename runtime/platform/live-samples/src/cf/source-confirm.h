#ifndef LIVE_SOURCE_CONFIRM_H
#define LIVE_SOURCE_CONFIRM_H
#include <stdint.h>

void lv_source_opened(void);
int32_t lv_source_key(uint8_t *view, const uint32_t *event);

/* The old broker-backed alias path and the standalone BUF page are mutually
 * exclusive. The latter requires the active four-buffer Sketchbook session. */
#ifndef LV_SRC_BANK_EXPERIMENT
#define LV_SRC_BANK_EXPERIMENT 1
#endif
#if LV_SRC_BANK_EXPERIMENT
#include "selector-bank.h"
struct lv_src_site {
    uint32_t parent, saved;
};
uint32_t lv_src_session(void);
uint32_t lv_source_frozen_token(uint32_t pin);
uint32_t lv_source_display_binding(const uint8_t *view);
int lv_source_snapshot(uint8_t *view, struct lv_src_site *site, struct lv_src_context *state);
int32_t lv_source_place(uint8_t *view, const uint32_t *event, const struct lv_src_site *site,
                        const struct lv_src_context *state, struct lv_src_choice replacement);
#endif
#endif
