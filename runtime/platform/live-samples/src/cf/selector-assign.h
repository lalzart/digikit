/* Private source validation shared by the native view and host adapter. */
#ifndef LIVE_SELECTOR_ASSIGN_H
#define LIVE_SELECTOR_ASSIGN_H
#include "source-confirm.h"
#include "persistence.h"
#if SB_PROJECT_RESIDENCY
#include "main-capture.h"
extern uint32_t dkrt_irq_mask(void);
extern void dkrt_irq_restore(uint32_t);

/* Once handed off, list the saved source only. Keep an F alias that
 * another assignment or cue is still using until its final release. */
static int lv_src_show_pin(uint32_t pin, uint32_t generation)
{
    if (!live_state.project_row[generation - 1u])
        return 1;
    uint32_t mask = dkrt_irq_mask();
    int show = sb_pin_busy(pin);
    dkrt_irq_restore(mask);
    return show;
}
#endif

/* Called only after stock closes the chooser, restores the provisional
 * native slot and the caller validates the original destination again. */
static int32_t lv_src_assign(const struct lv_src_context *s, struct lv_src_choice replacement)
{
    uint32_t id = replacement.binding;
    if (!id || id > LV_SRC_ROWS || replacement.slot)
        return DK_LIVE_E_STALE;
#if SB_PROJECT_RESIDENCY
    /* Both stock close and a project handoff can yield. Recheck the
     * highlighted identity even when the route looks unchanged. */
    if (id > LV_SRC_PUBLIC) {
        uint32_t index = id - LV_SRC_PUBLIC - 1u;
        if (!replacement.token || sb_persist_resident_token(index) != replacement.token)
            return DK_LIVE_E_STALE;
        if (sb_src_binding(s->track) == id)
            return DK_LIVE_OK;
        return sb_assign_resident(index, replacement.token, s->track);
    }
#endif
    if (id > LV_BUFFERS &&
        (!replacement.token || lv_source_frozen_token(id - LV_BUFFERS - 1u) != replacement.token))
        return DK_LIVE_E_STALE;
#if SB_PROJECT_RESIDENCY
    /* Re-selecting a session F pin must not enqueue an unlink. */
    if (sb_src_binding(s->track) == id)
        return DK_LIVE_OK;
#endif
    return lv_assign(id - 1u, s->track);
}
#endif
