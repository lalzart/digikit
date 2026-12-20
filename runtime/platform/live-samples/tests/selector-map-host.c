#include <assert.h>
#include "../src/cf/selector-map.h"
int main(void)
{
    /* Noncontiguous allocation with other SDK modules occupying the holes. */
    const uint32_t slots[4] = {1008, 1011, 1016, 1022};
    uint32_t out[2];
    for (uint32_t slot = 0; slot < 1024; ++slot) {
        lv_selector_map(0, slot, 0, 1, slots, out);
        assert(out[0] == slot && out[1] == (slot & 127));
        assert(lv_selector_slot(out[0], out[1], 0, slots) == slot);
        lv_selector_map(0, slot, 1, 1, slots, out);
        assert(lv_selector_slot(out[0], out[1], 1, slots) == slot);
        /* Crossing a backing row in H must never jump to A/BUF. */
        lv_selector_map(896, slot, 1, 0, slots, out);
        assert(out[0] == slot && out[1] == (slot & 127) + (slot < 128 ? 4 : 0));
    }
    for (uint32_t i = 0; i < 4; ++i) {
        lv_selector_map(896, slots[i], 1, 1, slots, out);
        assert(out[0] == 0 && out[1] == 3 - i);
        assert(lv_selector_slot(0, 3 - i, 1, slots) == slots[i]);
    }
    assert(lv_selector_slot(0, 4, 1, slots) == 0); /* A00 OFF */
    assert(lv_selector_slot(0, 131, 1, slots) == 127);
    assert(lv_selector_slot(0, 132, 1, slots) == 0);
    /* Occupied legacy H124-H127 are ordinary rows unless actually leased. */
    lv_selector_map(0, 1020, 1, 1, slots, out);
    assert(out[0] == 1020 && out[1] == 124);
    return 0;
}
