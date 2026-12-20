#ifndef SKETCHBOOK_PROJECT_OWNER_H
#define SKETCHBOOK_PROJECT_OWNER_H
#include "freeze-save.h"

/* Cheap UI guard, no file calls. Bits 8..15 and 0..7 hold the one-based
 * saved slot and active pattern, or return 0 for an invalid selection.
 * The live stamp and 16 name bytes detect same-slot changes only. Never
 * use this observation as the saved revision or as proof of ownership. */
struct sb_project_view {
    uint32_t cursor, stamp, name[4];
};
void sb_project_observe(struct sb_project_view *out);

/* OS 1.17 may leave the end of a longer former name beyond the first
 * terminator. Full-width names still require all sixteen bytes. */
static inline int sb_name_equal(const volatile uint8_t *a, const volatile uint8_t *b)
{
    for (unsigned i = 0; i < 16; ++i) {
        uint8_t ch = a[i];
        if (ch != b[i])
            return 0;
        if (!ch)
            break;
    }
    return 1;
}

/* On success the caller sets the zero-based track. The other fields identify
 * the saved revision and pattern-owned kit. On failure outputs are untouched.
 * Recheck the live epoch AND cursor after any asynchronous step. A new save
 * stamp, save-as or paste needs separately authenticated link migration. */
int sb_project_owner(struct sb_destination *out, char name[17]);
enum sb_slot_state { SB_SLOT_UNKNOWN, SB_SLOT_EMPTY, SB_SLOT_SAVED, SB_SLOT_CLEARED };
enum sb_slot_state sb_project_slot_state(uint32_t slot, uint32_t *stamp);
#endif
