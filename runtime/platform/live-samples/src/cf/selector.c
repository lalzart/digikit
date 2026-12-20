/* Native SRC aliases follow broker leases. Presentation ranks never enter
 * project storage. Ordinary bank H navigation and durable keys stay native. */
#include "selector-map.h"
#include "source-confirm.h"
#include "live.h"
#include "dk_fw_input.h"
#include "dk_fw_draw.h"
#include "dk_fw_text.h"
#include "dk_fw_samples.h"
#include "dk_fw_string.h"
#include "dk_fw_view.h"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("no-jump-tables", "no-tree-switch-conversion",                                \
                     "no-tree-loop-distribute-patterns")
#endif
extern void original_selector_build(uint8_t *);
extern void original_selector_cursor(uint8_t *, uint32_t);
extern int32_t original_selector_rotate(uint8_t *, const uint32_t *);
extern const uint32_t selector_view_vtable_lit __asm__("cf.samples.site.selector_view_vtable_lit");
extern const uint32_t selector_choice_lit __asm__("cf.samples.site.selector_choice_lit");
extern int32_t original_selector_key(uint8_t *, const uint32_t *);
struct lv_selector_state {
    uint8_t *view;
    uint32_t epoch, enabled, scaler_ready, opted_in;
    int32_t error;
    uint32_t slots[4];
    uint8_t scaler[256];
};
struct lv_selector_state live_selector;
static int reserve_rows(void)
{
    for (uint32_t i = 0; i < 4; ++i) {
        int32_t rc = lv_reserve_row(i);
        if (rc < 0)
            return rc;
        live_selector.slots[i] = lv_reserved_slot(i);
    }
    return 0;
}
void lv_selector_enable(void)
{
    live_selector.opted_in = 1;
}
int32_t live_selector_active(const uint8_t *view)
{
    return view && view == live_selector.view && live_selector.enabled &&
           live_selector.epoch == live_state.epoch;
}
static int active(const uint8_t *view)
{
    return view == live_selector.view && live_selector.enabled &&
           live_selector.epoch == live_state.epoch;
}
int32_t live_selector_enabled(void)
{
    return active(live_selector.view);
}
static uint32_t bank(const uint8_t *view)
{
    return *(const uint16_t *)(view + 0xa2);
}
static uint32_t selected_rank(uint8_t *view)
{
    uint8_t *list = view + 0x4c;
    return ((uint32_t (*)(uint8_t *))(*(uint32_t **)list)[9])(list);
}
static void move_rank(uint8_t *view, uint32_t rank)
{
    uint8_t *list = view + 0x4c;
    ((void (*)(uint8_t *, uint32_t, uint32_t))(*(uint32_t **)list)[8])(list, rank, 0);
    dk_fw_view_invalidate(view);
}
#if LV_SRC_BANK_EXPERIMENT
#include "persistence.h"
#include "selector-page.h"
extern const uint32_t src_font_lit __asm__("cf.view.site.font_value_lit");

static void src_text(uint8_t *bitmap, int32_t x, int32_t y, const char *label)
{
    uint32_t font[2];
    dk_fw_text_font_construct(font, (const void *)(uintptr_t)src_font_lit);
    dk_fw_text_draw_fmt(bitmap, (uint8_t *)font, x, y, 2, "%s", label);
    dk_fw_text_font_destruct(font);
}
#endif

extern void original_selector_draw(uint8_t *, uint8_t *);
void live_selector_draw(uint8_t *view, uint8_t *bitmap)
{
    original_selector_draw(view, bitmap);
#if LV_SRC_BANK_EXPERIMENT
    if (!on_page(view) || page.picker.opened.epoch != live_state.epoch || bank(view) >= 128u)
        return;
    /* The OS 1.17 strip sits just above the list. Undo the stock A
     * inversion and replace the left arrow with the selected BUF tab. */
    int32_t x = *(const int32_t *)(view + 0xa4);
    int32_t y = *(const int32_t *)(view + 0xac) + *(const int32_t *)(view + 0xb0) - 8;
    dk_fw_draw_fill_rect(bitmap, x + 16, y, x + 20, y + 6, -1);
    dk_fw_draw_fill_rect(bitmap, x + 2, y, x + 14, y + 6, 0);
    src_text(bitmap, x + 8, y + 1, "BUF");
    dk_fw_draw_fill_rect(bitmap, x + 2, y, x + 14, y + 6, -1);
#endif
}

/* A parameter page can be drawn under an overlay. Scope the SAMP
 * substitution to this draw, including the machines service's stock
 * fallback, without relying on the topmost window being the page. */
static const uint8_t *drawing_source;
extern void original_source_draw(uint8_t *, uint8_t *);
void live_source_draw(uint8_t *view, uint8_t *bitmap)
{
    const uint8_t *previous = drawing_source;
    drawing_source = view;
    original_source_draw(view, bitmap);
    drawing_source = previous;
}

extern void original_sample_tile(uint32_t, uint32_t, uint8_t *, int32_t, int32_t, uint32_t);
void live_sample_tile(uint32_t context, uint32_t slot, uint8_t *bitmap, int32_t x, int32_t y,
                      uint32_t compact)
{
    original_sample_tile(context, slot, bitmap, x, y, compact);
#if LV_SRC_BANK_EXPERIMENT
    char label[5];
    if (slot || live_selector.opted_in ||
        !lv_src_tile_name(lv_source_display_binding(drawing_source), label))
        return;
    /* Keep the native frame and the SAMP caption in both knob layouts. */
    int32_t top = y + ((uint8_t)compact ? -10 : 1);
    int32_t bottom = y + ((uint8_t)compact ? -2 : 15);
    dk_fw_draw_fill_rect(bitmap, x, top + 1, x + 18, bottom - 1, 0);
    src_text(bitmap, x + 9, top + ((uint8_t)compact ? 2 : 5), label);
#endif
}

void live_selector_cursor(uint8_t *view, uint32_t slot)
{
#if LV_SRC_BANK_EXPERIMENT
    if (on_page(view)) {
        if ((slot & 0xffffu) == bank(view))
            return;
        page_leave(view);
    }
#endif
    if (!active(view)) {
        original_selector_cursor(view, slot);
        return;
    }
    /* Native subscription callbacks carry flags above the uint16_t slot.
       The displaced stock getter read only the low stack word. */
    slot &= 0xffffu;
    uint32_t before = bank(view), mapping[2];
    lv_selector_map(before, slot, active(view), 0, live_selector.slots, mapping);
    *(uint16_t *)(view + 0xa2) = (uint16_t)mapping[0];
    if ((before < 128u) != (mapping[0] < 128u))
        original_selector_build(view);
    move_rank(view, mapping[1]);
}
void live_selector_build(uint8_t *view)
{
#if LV_SRC_BANK_EXPERIMENT
    page_reset();
#endif
    lv_source_opened();
    if (!live_selector.opted_in) {
        original_selector_build(view);
        return;
    }
    uint32_t slot = bank(view);
    int32_t result = reserve_rows();
    live_selector.view = view;
    live_selector.epoch = live_state.epoch;
    live_selector.enabled = result == 0;
    if (result < 0)
        live_selector.error = result;
    if (!live_selector.scaler_ready) {
        dk_fw_input_scaler_ctor(live_selector.scaler);
        live_selector.scaler_ready = 1;
    }
    original_selector_build(view);
    live_selector_cursor(view, slot);
}
uint32_t live_selector_count(uint8_t *view)
{
#if LV_SRC_BANK_EXPERIMENT
    if (on_page(view))
        return page_count();
#endif
    return active(view) && bank(view) < 128u ? 132u : 128u;
}
uint32_t live_selector_initial(uint8_t *view)
{
    uint32_t before = bank(view), mapping[2];
    lv_selector_map(before, *(const uint16_t *)(view + 0xa0), active(view), 1, live_selector.slots,
                    mapping);
    *(uint16_t *)(view + 0xa2) = (uint16_t)mapping[0];
    if ((before < 128u) != (mapping[0] < 128u))
        original_selector_build(view);
    return mapping[1];
}
uint32_t live_selector_resolve(uint32_t value, uint32_t rank)
{
    value &= 0xffffu;
    int enabled = active(live_selector.view);
    if (enabled && value < 128u && rank < 4u) {
        int32_t result = reserve_rows();
        if (result < 0) {
            live_selector.error = result;
            return *(const uint16_t *)(live_selector.view + 0xa0);
        }
    }
    return lv_selector_slot(value & 0xffffu, rank, enabled, live_selector.slots);
}
uint32_t live_selector_normal(uint8_t *view, uint32_t rank)
{
    return active(view) && bank(view) < 128u ? rank - 4u : rank;
}
uint32_t live_selector_format_custom(uint32_t *out, uint8_t ***context, const void *row)
{
    uint8_t *view = **context;
#if LV_SRC_BANK_EXPERIMENT
    if (!live_selector.opted_in && view &&
        (on_page(view) ||
         (lv_src_session() && *(uint32_t *)view == selector_view_vtable_lit && !bank(view)))) {
        char label[LV_SRC_LABEL];
        uint8_t allocator = 0;
        uint32_t index = dk_fw_samples_row_index(row);
        if (on_page(view))
            page_label(index, label);
        else if (index || !page_off_label(view, label))
            return 0;
        dk_fw_string_std_string_ctor(out, label, &allocator);
        return 1;
    }
#endif
    if (!active(view) || bank(view) >= 128u)
        return 0;
    uint32_t rank = dk_fw_samples_row_index(row);
    if (rank >= 4u)
        return 0;
    uint32_t buffer = 3u - rank;
    char name[32];
    uint8_t allocator = 0;
    name[0] = 'B';
    name[1] = 'U';
    name[2] = 'F';
    name[3] = name[5] = ' ';
    const char *state = reserve_rows() < 0        ? "OCCUPIED"
                        : live_state.live[buffer] ? "READY"
                                                  : "EMPTY";
    name[4] = (char)('1' + buffer);
    uint32_t n = 0;
    do {
        name[6 + n] = state[n];
    } while (state[n++]);
    dk_fw_string_std_string_ctor(out, name, &allocator);
    return 1;
}
static int navigate(uint8_t *view, int32_t delta)
{
    if (!active(view) || bank(view) >= 128u || !*(uint32_t *)(view + 0xc4))
        return 0;
    int32_t rank = (int32_t)selected_rank(view) + delta;
    if (rank < 0)
        rank = 0;
    if (rank > 131)
        rank = 131;
    uint32_t slot = live_selector_resolve(0, (uint32_t)rank);
    ((void (*)(uint8_t *, uint32_t))(*(uint32_t *)(view + 0xc4)))(view + 0xb8, slot);
    *(uint16_t *)(view + 0xa2) = (uint16_t)(rank < 4 ? 0 : slot);
    move_rank(view, (uint32_t)rank);
    return 1;
}
int32_t live_selector_key(uint8_t *view, const uint32_t *event)
{
#if LV_SRC_BANK_EXPERIMENT
    if (!live_selector.opted_in && page_key(view, event))
        return 1;
#endif
    uint32_t key = event[3], flags = event[4];
    if (active(view) && bank(view) < 128u && !dk_fw_input_key_down(17)) {
        if (key == 11 || key == 14) {
            if (!(flags & 9u))
                return 1;
            if (navigate(view, key == 11 ? -1 : 1))
                return 1;
        }
        if ((key == 13 || key == 15) && (flags & 1u) && *(uint32_t *)(view + 0xc4)) {
            if (selected_rank(view) < 4u) {
                if (key == 15) {
                    ((void (*)(uint8_t *, uint32_t))(*(uint32_t *)(view + 0xc4)))(view + 0xb8, 128);
                    live_selector_cursor(view, 128);
                    live_selector_build(view);
                }
                return 1;
            }
        }
    }
    if (!live_selector.opted_in)
        return lv_source_key(view, event);
    return original_selector_key(view, event);
}
int32_t live_selector_rotate(uint8_t *secondary, const uint32_t *event)
{
    uint8_t *view = secondary - 4;
#if LV_SRC_BANK_EXPERIMENT
    if (on_page(view) && *(uint32_t *)view == selector_view_vtable_lit) {
        if (dk_fw_input_encoder_active(event, 3) & 255u) {
            int32_t delta = dk_fw_input_encoder_choice(
                live_selector.scaler, event, (const void *)(uintptr_t)selector_choice_lit);
            if (delta / 256)
                page_move(view, delta / 256);
            return 1;
        }
        page_leave(view);
    }
#endif
    if (*(uint32_t *)view != selector_view_vtable_lit || !active(view) || bank(view) >= 128u ||
        !(dk_fw_input_encoder_active(event, 3) & 255u))
        return original_selector_rotate(secondary, event);
    int32_t delta = dk_fw_input_encoder_choice(live_selector.scaler, event,
                                               (const void *)(uintptr_t)selector_choice_lit);
    if (delta < 0)
        delta += 255;
    delta >>= 8;
    if (delta)
        navigate(view, delta);
    return 1;
}
