/* OS 1.17 native sample picker. Row moves already write the kit. NO rolls back.
 * Only a matched plain YES release that closes this view can unlink a BUF. */
#include "source-confirm.h"
#include "main-capture.h"
#include "persistence.h"
#include "port.h"
#include "dk_fw_page.h"
#include "dk_fw_view.h"
#include "dk_fw_window.h"

#if SB_PROJECT_RESIDENCY
extern uint32_t dkrt_irq_mask(void);
extern void dkrt_irq_restore(uint32_t);
#endif

extern int32_t original_selector_key(uint8_t *, const uint32_t *);
extern const uint32_t selector_view_vtable_lit __asm__("cf.samples.site.selector_view_vtable_lit");

struct choice {
    uint32_t view, parent, kit, epoch, track, slot, revision;
};

static struct choice pressed;

void lv_source_opened(void)
{
    pressed.view = 0;
}

static int default_mode(void)
{
    /* The two native predicates consult the four held-step words and an
     * additional edit-mode byte. Refuse any set bit, even outside length. */
    const uint8_t *ui = dk_fw_window_ui_states();
    if (!ui || ui[616])
        return 0;
    const uint32_t *mask = (const uint32_t *)(ui + 600);
    return !(mask[0] | mask[1] | mask[2] | mask[3]);
}

static uint32_t editing_track(void)
{
    uint32_t project = lv_fw_project_singleton();
    uint32_t settings = project ? lv_fw_project_settings(project) : 0;
    return settings ? dk_fw_page_view_track((const uint8_t *)settings) : UINT32_MAX;
}

static uint32_t top(void)
{
    uint8_t *brain = dk_fw_view_brain_instance();
    if (!brain)
        return 0;
    ViewStackController *mgr =
        (ViewStackController *)(brain + offsetof(ViewStackBrain, controller));
    const ViewStackNode *list = (const ViewStackNode *)&mgr->sentinel;
    return list->prev;
}

static int inspect(uint8_t *view, struct choice *c, int bound)
{
    if (!view || *(const uint32_t *)view != selector_view_vtable_lit || view[0xb4] || view[0x30] ||
        !*(uint32_t *)(view + 0xc0) || !*(uint32_t *)(view + 0xd0))
        return 0;
    uint32_t track = *(uint32_t *)(view + 0xd8);
    uint32_t slot = *(uint16_t *)(view + 0xa2);
    if (track >= 16 || slot >= 1024)
        return 0;
    uint32_t kit = *LV_ACTIVE_KIT;
    uint32_t revision = sb_binding_revision(kit, track, slot);
    if ((bound && !revision) || !default_mode() || editing_track() != track)
        return 0;
    const ViewStackNode *node = (const ViewStackNode *)top();
    if (!node || node->view != (uint32_t)view || !node->prev)
        return 0;
    c->view = (uint32_t)view;
    c->parent = node->prev;
    c->kit = kit;
    c->epoch = live_state.epoch;
    c->track = track;
    c->slot = slot;
    c->revision = revision;
    return 1;
}

static int closed(const struct choice *c)
{
    uint32_t now = top();
    if (now == c->parent)
        return 1;
    if (!now)
        return 0;
    /* OS 1.17 sets the view close flag before its dispatcher removes the
     * stack node. Reacquire the top, never follow the saved view address. */
    const ViewStackNode *node = (const ViewStackNode *)now;
    if (node->prev != c->parent || node->view != c->view)
        return 0;
    const volatile uint8_t *current = (const volatile uint8_t *)node->view;
    return *(const volatile uint32_t *)current == selector_view_vtable_lit && current[0x30] == 1;
}

int32_t lv_source_key(uint8_t *view, const uint32_t *event)
{
    enum { YES = 10, PRESS = 1, RELEASE = 16 };
    uint32_t key = event[3], flags = event[4];
    if (key == YES && flags == PRESS) {
        if (!inspect(view, &pressed, 1))
            pressed.view = 0;
    } else if (key == YES && flags == RELEASE && pressed.view == (uint32_t)view) {
        struct choice c;
        pressed.view = 0;
        if (inspect(view, &c, 1) && c.parent == pressed.parent && c.kit == pressed.kit &&
            c.epoch == pressed.epoch && c.track == pressed.track && c.slot == pressed.slot &&
            c.revision == pressed.revision) {
            /* The native call may close the picker or push a child browser. */
            int32_t rc = original_selector_key(view, event);
            if ((uint8_t)rc && closed(&c) && live_state.epoch == c.epoch && default_mode() &&
                editing_track() == c.track) {
#if SB_PROJECT_RESIDENCY
                /* Do not allow a pattern edge between removing the playback
                 * route and invalidating its saved placement. */
                uint32_t mask = dkrt_irq_mask();
#endif
                if (sb_unbind_default(c.kit, c.track, c.slot, c.revision))
                    sb_persist_changed(c.track);
#if SB_PROJECT_RESIDENCY
                dkrt_irq_restore(mask);
#endif
            }
            return rc;
        }
    } else {
        pressed.view = 0;
    }
    return original_selector_key(view, event);
}

#if LV_SRC_BANK_EXPERIMENT
#include "sb-machine.h"
#include "selector-assign.h"
_Static_assert(LV_SRC_BUFFERS == LV_BUFFERS && LV_SRC_FROZEN == LV_SNAPSHOTS,
               "SRC must represent every private source");

uint32_t lv_source_frozen_token(uint32_t pin)
{
    if (pin >= LV_SNAPSHOTS || pin >= live_state.snapshots_issued)
        return 0;
    uint32_t generation = live_state.snapshots[pin].generation;
    if (!generation || generation > LV_GENERATIONS)
        return 0;
    const struct lv_take *take = &live_state.takes[generation - 1u];
    if (take->state != LV_READY || take->epoch != live_state.epoch || take->slot ||
        take->origin != live_state.snapshots[pin].origin || take->origin >= LV_BUFFERS)
        return 0;
#if SB_PROJECT_RESIDENCY
    if (!lv_src_show_pin(pin, generation))
        return 0;
#endif
    /* A verified descriptor for another pattern may still be resident.
     * Recheck the visible owner at open, on redraw and after stock closes. */
    return sb_persist_visible(pin, take->token) ? take->token : 0;
}

/* The SAMP drawer is shared with other views. Only the SRC page
 * editing this track's default may replace its native zero. */
uint32_t lv_source_display_binding(const uint8_t *view)
{
    if (!view || !lv_src_session() || !default_mode())
        return 0;
    uint32_t track = editing_track();
    if (track >= 16 || dk_fw_page_view_track(*(const uint8_t *const *)(view + 0x74)) != track)
        return 0;
#if SB_PROJECT_RESIDENCY
    uint32_t id = sb_src_binding(track);
    if (id > LV_SRC_PUBLIC)
        return sb_persist_resident_token(id - LV_SRC_PUBLIC - 1u) ? id : 0;
#else
    uint32_t id = sb_track_binding(track);
#endif
    return id <= LV_BUFFERS || lv_source_frozen_token(id - LV_BUFFERS - 1u) ? id : 0;
}

static int destination(const struct lv_src_context *s, uint32_t slot)
{
    if (!lv_src_session() || !sb_available() || live_state.phase != LV_IDLE ||
        live_state.epoch != s->epoch || !s->kit || s->kit != *LV_ACTIVE_KIT || s->track >= 16)
        return 0;
    const volatile uint8_t *sound = sb_sound(s->kit, s->track);
    return LV_SOUND_MACHINE(sound) == s->machine && LV_SOUND_SLOT(sound) == slot &&
           sb_binding_revision(s->kit, s->track, slot) == s->revision;
}

int lv_source_snapshot(uint8_t *view, struct lv_src_site *site, struct lv_src_context *s)
{
    struct choice c;
    if (!lv_src_session() || !inspect(view, &c, 0) || !c.kit || c.slot >= 128 ||
        !*(uint32_t *)(view + 0xc4))
        return 0;
    site->parent = c.parent;
    site->saved = *(const uint16_t *)(view + 0xa0);
    if (site->saved >= 1024)
        return 0;
    s->track = c.track;
    s->kit = c.kit;
    s->epoch = c.epoch;
    s->revision = c.revision;
    s->machine = LV_SOUND_MACHINE(sb_sound(c.kit, c.track));
    s->eligible = 1;
    s->current.slot = (uint16_t)c.slot;
#if SB_PROJECT_RESIDENCY
    s->resident_token = sb_persist_resident_token;
    uint32_t id = c.slot ? 0 : sb_src_binding(c.track);
    if (id > LV_SRC_ROWS)
        return 0;
    s->current.binding = (uint8_t)id;
#else
    s->current.binding = (uint8_t)sb_track_binding(c.track);
#endif
    for (uint32_t i = 0; i < LV_SNAPSHOTS; ++i)
        s->frozen[i] = lv_source_frozen_token(i);
#if SB_PROJECT_RESIDENCY
    if (id > LV_SRC_PUBLIC)
        s->current.token = sb_persist_resident_token(id - LV_SRC_PUBLIC - 1u);
    else
#endif
        s->current.token = s->current.binding > LV_BUFFERS
                               ? lv_source_frozen_token(s->current.binding - LV_BUFFERS - 1u)
                               : 0;
    return destination(s, c.slot);
}

int32_t lv_source_place(uint8_t *view, const uint32_t *event, const struct lv_src_site *site,
                        const struct lv_src_context *s, struct lv_src_choice replacement)
{
    /* Stock YES can open the browser for an empty sample. Instead use the
     * selector's NO release path to close and roll back the provisional
     * native selection. Its key and release getters read words 3 and 4.
     * Keep the dispatcher's event untouched. Never follow the old view
     * after the call, even if it returned a handled result. */
    struct choice c;
    c.view = (uint32_t)view;
    c.parent = site->parent;
    uint32_t cancel[5] = {event[0], event[1], event[2], 12u, 16u};
    if (!(uint8_t)original_selector_key(view, cancel) || !closed(&c) || !default_mode() ||
        editing_track() != s->track || !destination(s, site->saved))
        return DK_LIVE_E_STALE;
    return lv_src_assign(s, replacement);
}
#endif
