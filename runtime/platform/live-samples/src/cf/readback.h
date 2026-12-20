#ifndef LIVE_READBACK_H
#define LIVE_READBACK_H
#include "live.h"
enum lv_readback_phase { RB_IDLE, RB_PENDING, RB_READY, RB_FAILED, RB_CLOSING, RB_CLOSED };
enum lv_readback_owner { RB_NO_OWNER, RB_EXPORT, RB_PREVIEW };
struct lv_readback_request {
    volatile uint32_t phase, received, age;
    uint32_t serial, epoch, token, position, count;
    uint8_t *destination;
    const struct lv_take *take;
    uint32_t owner;
    uint32_t pin, pin_token; /* Zero token selects the stock reader. */
};
extern struct lv_readback_request live_readback;
int32_t lv_readback_open(const struct lv_take *take, uint32_t token);
int32_t lv_readback_open_pin(const struct lv_take *take, uint32_t token, uint32_t pin,
                             uint32_t take_token);
int32_t lv_readback_read(uint32_t position, uint8_t *destination, uint32_t count);
int32_t lv_readback_close(void);
void lv_export_wake(void);
void lv_preview_wake(void);
int32_t lv_readback_claim(uint32_t owner);
uint32_t lv_readback_token(void);
void lv_readback_release(uint32_t owner);
#endif
