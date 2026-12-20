/* OS 1.17 project identity. See findings 110 and 121 and the firmware
 * layout in docs/plans/digikit-project.md. Use the card's listing stamp,
 * since loading a saved project can regenerate its live stamp. */
#include "project-owner.h"
#include "native-layout.h"
#include "port.h"
#include "dk_fw_project.h"

extern volatile uint8_t sb_project_slot_byte;

/* Each of the 128 pattern records has its own kit in a parallel table.
 * Reject transient states where the UI and sequencer point at different
 * indices. No pointer is ever persisted as a project or kit identity. */
static uint32_t position(uintptr_t *data)
{
    uint32_t slot = sb_project_slot_byte;
    if (slot >= 128)
        return 0;
    uintptr_t project = dk_fw_project_singleton();
    if (!project)
        return 0;
    uintptr_t base = *(const volatile uintptr_t *)(project + LV_PROJECT_DATA);
    uint32_t n = *(const volatile uint32_t *)(project + LV_PROJECT_INDEX);
    if (!base || n >= 128 ||
        *LV_ACTIVE_PATTERN != base + LV_PATTERN_BASE + n * ROUTE_PATTERN_STRIDE ||
        *LV_ACTIVE_KIT != base + LV_KIT_BASE + n * ROUTE_KIT_STRIDE ||
        sb_project_slot_byte != slot)
        return 0;
    *data = base;
    return ((slot + 1u) << 8) | (n + 1u);
}

void sb_project_observe(struct sb_project_view *out)
{
    uintptr_t data;
    out->cursor = position(&data);
    out->stamp = out->cursor ? *(const volatile uint32_t *)(data + 8) : 0;
    uint8_t *name = (uint8_t *)out->name;
    unsigned end = !out->cursor;
    for (unsigned i = 0; i < 16; ++i) {
        name[i] = end ? 0 : *(const volatile uint8_t *)(data + 0xc + i);
        if (!name[i])
            end = 1;
    }
}

int sb_project_owner(struct sb_destination *out, char name[17])
{
    uintptr_t data, check;
    uint32_t cursor = position(&data);
    if (!cursor || !out || !name)
        return 0;
    /* A reload can change the live stamp without moving either active
     * pointer. Check it for stability during this read only. It need not
     * equal the revision on the card. */
    const volatile uint32_t *live_stamp = (const volatile uint32_t *)(data + 8);
    uint32_t incarnation = *live_stamp;
    uintptr_t fs = dk_fw_project_mmcfs();
    if (!fs)
        return 0;
    uint32_t slot = (cursor >> 8) - 1u;
    const volatile uint8_t *rec = (const volatile uint8_t *)(fs + 0x10 + slot * 0x1cu);
    const volatile uint8_t *live = (const volatile uint8_t *)(data + 0xc);
    const volatile uint32_t *stamp = (const volatile uint32_t *)(rec + 0x18);
    uint32_t revision = *stamp;
    if (!rec[0] || !revision || revision == UINT32_MAX)
        return 0;

    /* A stock clear can preserve the previous stamp and reset the name.
     * Stay in RAM for that ambiguous case. A different name gets its
     * own map even when the slot and save stamp are unchanged. */
    static const char cleared[] = "NEW PROJECT";
    uint8_t bytes[16];
    int is_clear = 1, end = 0;
    for (uint32_t i = 0; i < 16; ++i) {
        bytes[i] = end ? 0 : rec[8 + i];
        if (!end && bytes[i] != live[i])
            return 0;
        if (!bytes[i])
            end = 1;
        if (i < sizeof cleared && bytes[i] != (uint8_t)cleared[i])
            is_clear = 0;
    }
    /* A listing refresh runs on another task. Reacquire both roots before
     * using the old addresses and read the revision after the second name. */
    if (!bytes[0] || is_clear || dk_fw_project_mmcfs() != fs || position(&check) != cursor ||
        check != data)
        return 0;
    if (!sb_name_equal(rec + 8, bytes) || !sb_name_equal(live, bytes))
        return 0;
    if (!rec[0] || *stamp != revision || *live_stamp != incarnation || sb_project_slot_byte != slot)
        return 0;
    for (uint32_t i = 0; i < 16; ++i)
        name[i] = (char)bytes[i];
    name[16] = 0;
    out->project = revision;
    out->kit = cursor;
    out->pattern = (cursor & 255u) - 1u;
    out->track = 0;
    return 1;
}

#if SB_PROJECT_RESIDENCY
/* Read a stable native listing entry before a Save As and after a clear.
 * A cleared project still has an occupied row and may keep its stamp. */
enum sb_slot_state sb_project_slot_state(uint32_t slot, uint32_t *stamp)
{
    if (slot >= 128)
        return SB_SLOT_UNKNOWN;
    uintptr_t fs = dk_fw_project_mmcfs();
    if (!fs)
        return SB_SLOT_UNKNOWN;
    const volatile uint8_t *row = (const volatile uint8_t *)(fs + 0x10 + slot * 0x1cu);
    uint8_t bytes[28];
    for (unsigned i = 0; i < sizeof bytes; ++i)
        bytes[i] = row[i];
    if (dk_fw_project_mmcfs() != fs)
        return SB_SLOT_UNKNOWN;
    for (unsigned i = 0; i < sizeof bytes; ++i)
        if (bytes[i] != row[i])
            return SB_SLOT_UNKNOWN;
    if (!bytes[0]) {
        /* A fresh native row has format -1 and no name or stamp. Zeroed
         * rows during a listing refresh and ERROR are not empty slots. */
        for (unsigned i = 0; i < sizeof bytes; ++i)
            if (bytes[i] != (i >= 4 && i < 8 ? 0xffu : 0))
                return SB_SLOT_UNKNOWN;
        *stamp = 0;
        return SB_SLOT_EMPTY;
    }
    *stamp = (uint32_t)bytes[24] << 24 | (uint32_t)bytes[25] << 16 | (uint32_t)bytes[26] << 8 |
             bytes[27];
    static const char cleared[] = "NEW PROJECT";
    for (unsigned i = 0; i < sizeof cleared; ++i)
        if (bytes[8 + i] != (uint8_t)cleared[i])
            return SB_SLOT_SAVED;
    return SB_SLOT_CLEARED;
}
#endif
