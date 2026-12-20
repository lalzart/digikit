#ifndef LIVE_READBACK_PIN_H
#define LIVE_READBACK_PIN_H
#include "readback.h"
#include "../readback_protocol.h"

/* Check the lease at admission and again before every page. The live row
 * can point at another recording by the time a page is issued. */
static inline int32_t lv_readback_pin_check(const struct lv_readback_request *r, uint32_t pin,
                                            uint32_t token)
{
    const struct lv_state *s = &live_state;
    if (pin >= LV_SNAPSHOTS || pin >= s->snapshots_issued || !token || token >= 0xffffu ||
        r->owner != RB_EXPORT || !r->epoch || r->epoch != s->epoch)
        return DK_LIVE_E_STALE;
    uint32_t generation = s->snapshots[pin].generation;
    if (!generation || generation > LV_GENERATIONS)
        return DK_LIVE_E_STALE;
    const struct lv_take *a = &s->takes[generation - 1u];
    if (r->take != a || a->slot || !a->export_leases || a->state != LV_READY ||
        a->epoch != r->epoch || a->token != token || a->origin >= LV_BUFFERS ||
        a->origin != s->snapshots[pin].origin || !sb_private_geometry(a))
        return DK_LIVE_E_STALE;
    return 0;
}

static inline int32_t lv_readback_pin_page(uint32_t *page, const struct lv_readback_request *r)
{
    int32_t rc = lv_readback_pin_check(r, r->pin, r->pin_token);
    if (rc < 0)
        return rc;
    const struct lv_take *a = r->take;
    if (page[0] != RB_MAGIC || page[1] != 1u || page[2] != a->epoch || page[3] != r->token ||
        page[4] != r->serial || page[5] || page[6] != a->block_start || page[7] != a->extent ||
        page[8] != a->frames * 2u || page[9] != 48000u || page[10] != a->stereo ||
        page[11] != r->position || page[12] != r->count || page[14])
        return DK_LIVE_E_ARGUMENT;
    page[1] = RB_PIN_READ;
    page[14] = (r->pin << 16) | r->pin_token;
    return 0;
}
#endif
