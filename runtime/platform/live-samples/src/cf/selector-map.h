#ifndef LIVE_SELECTOR_MAP_H
#define LIVE_SELECTOR_MAP_H
#include <stdint.h>
/* Four A-bank aliases precede A00 OFF. Physical broker slots may be anywhere
 * in the provider's permitted range; never infer identity from slot order. */
static inline void lv_selector_map(uint32_t bank, uint32_t slot, uint32_t enabled, uint32_t opening,
                                   const uint32_t *slots, uint32_t *out)
{
    if (slot > 1023)
        slot = 0;
    if (enabled && (opening || bank < 128))
        for (uint32_t i = 0; i < 4; ++i)
            if (slots[i] && slot == slots[i]) {
                out[0] = 0;
                out[1] = 3 - i;
                return;
            }
    out[0] = slot;
    out[1] = (slot & 127) + (enabled && slot < 128 ? 4 : 0);
}
static inline uint32_t lv_selector_slot(uint32_t bank, uint32_t rank, uint32_t enabled,
                                        const uint32_t *slots)
{
    if (bank > 1023)
        return 0;
    if (enabled && bank < 128)
        return rank > 131 ? 0 : rank < 4 ? slots[3 - rank] : rank - 4;
    return rank < 128 ? (bank & 0x380) + rank : 0;
}
#endif
