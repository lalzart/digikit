/* UI-thread adapter. The native list owns layout, focus and strings. Its
 * sample setter must never receive a BUF row, even temporarily. */
#ifndef LIVE_SELECTOR_PAGE_H
#define LIVE_SELECTOR_PAGE_H
#include "source-confirm.h"

struct lv_src_page {
    uint8_t *view;
    struct lv_src_site site;
    struct lv_src_picker picker;
    uint8_t yes;
#if SB_PROJECT_RESIDENCY
    uint8_t first;
#endif
};
static struct lv_src_page page;

static int on_page(const uint8_t *view)
{
    return view && view == page.view;
}

static void page_reset(void)
{
    page.view = 0;
    page.yes = 0;
    lv_src_cancel(&page.picker);
}

static void page_leave(uint8_t *view)
{
    page_reset();
    original_selector_build(view);
    move_rank(view, bank(view) & 127u);
}

/* At most one stock bank of rows is materialized at a time. Two
 * overlapping windows cover BUF, F1..16 and all 128 saved sources.
 * Only the displayed rank changes when crossing a window boundary. */
static void page_position(uint8_t *view, int rebuild)
{
    uint32_t first = 0;
#if SB_PROJECT_RESIDENCY
    if (!rebuild && page.picker.row >= page.first)
        first = page.first;
    if (page.picker.row >= first + 128u)
        first = lv_src_count(&page.picker) - 128u;
    rebuild |= first != page.first;
    page.first = (uint8_t)first;
#endif
    if (rebuild)
        original_selector_build(view);
    move_rank(view, page.picker.row - first);
}

static int page_enter(uint8_t *view)
{
    struct lv_src_context s;
    if (!lv_source_snapshot(view, &page.site, &s) || !lv_src_open(&page.picker, &s))
        return 0;
    if (!page.picker.in_buffers && !lv_src_bank(&page.picker, -1)) {
        page_reset();
        return 0;
    }
    lv_source_opened();
    page.view = view;
    page.yes = 0;
    if (!live_selector.scaler_ready) {
        dk_fw_input_scaler_ctor(live_selector.scaler);
        live_selector.scaler_ready = 1;
    }
    page_position(view, 1);
    return 1;
}

static void page_move(uint8_t *view, int32_t delta)
{
    page.yes = 0;
    if (lv_src_rows(&page.picker, delta))
        page_position(view, 0);
}

static void page_accept(uint8_t *view, const uint32_t *event)
{
    struct lv_src_site current;
    struct lv_src_context s;
    struct lv_src_choice replacement;
    int ok = page.yes && lv_source_snapshot(view, &current, &s) &&
             current.parent == page.site.parent && current.saved == page.site.saved &&
             lv_src_confirm(&page.picker, &s, &replacement);
    struct lv_src_site site = page.site;
    page_leave(view);
    if (ok)
        live_selector.error = lv_source_place(view, event, &site, &s, replacement);
}

/* A forwarded key always sees the original stock list. NO, track changes,
 * modifiers and held-step editing stay under native control. */
static int page_key(uint8_t *view, const uint32_t *event)
{
    enum { YES = 10, UP = 11, LEFT = 13, DOWN = 14, RIGHT = 15 };
    enum { PRESS = 1, REPEAT = 8, RELEASE = 16 };
    uint32_t key = event[3], flags = event[4];
    if (!on_page(view))
        return key == LEFT && flags == PRESS && bank(view) < 128u && !dk_fw_input_key_down(17) &&
               page_enter(view);
    if (key == YES) {
        if (flags == RELEASE && !dk_fw_input_key_down(17))
            page_accept(view, event);
        else
            page.yes = flags == PRESS && !dk_fw_input_key_down(17);
        return 1;
    }
    page.yes = 0;
    if (key == LEFT || key == RIGHT) {
        if (key == RIGHT && flags == PRESS)
            page_leave(view);
        return 1;
    }
    if (key == UP || key == DOWN) {
        if (flags & (PRESS | REPEAT))
            page_move(view, key == UP ? -1 : 1);
        return 1;
    }
    page_leave(view);
    return 0;
}

static uint32_t page_count(void)
{
    /* The native builder adds two rows before its first count test. Pad
     * a single available frozen take with an unselectable blank. */
    uint32_t count = lv_src_count(&page.picker);
#if SB_PROJECT_RESIDENCY
    if (count > 128u)
        return 128u;
#endif
    return count >= 2 ? count : 2;
}

static void mark_current(uint32_t id, char *out)
{
    if (id != page.picker.opened.current.binding)
        return;
    uint32_t n = 0;
    while (n < LV_SRC_LABEL - 3u && out[n])
        ++n;
    out[n++] = ' ';
    out[n++] = '*';
    out[n] = 0;
}

static void page_label(uint32_t rank, char *out)
{
    out[0] = 0;
#if SB_PROJECT_RESIDENCY
    if (rank >= 128u)
        return;
    rank += page.first;
#endif
    if (rank >= lv_src_count(&page.picker) || page.picker.opened.epoch != live_state.epoch)
        return;
    /* A pin may be released and reused while the picker is open. Preserve
     * the row map and suppress its old take's marker until the next open. */
    uint32_t id = page.picker.bindings[rank];
#if SB_PROJECT_RESIDENCY
    if (id > LV_SRC_PUBLIC) {
        uint32_t index = id - LV_SRC_PUBLIC - 1u;
        uint32_t token = page.picker.resident[index];
        if (!sb_persist_resident_label(index, token, out, LV_SRC_LABEL - 2u))
            lv_src_saved_name(out, index + 1u, " CHANGED");
        else
            mark_current(id, out);
        return;
    }
#endif
    if (id > LV_SRC_BUFFERS) {
        uint32_t pin = id - LV_SRC_BUFFERS - 1u;
        uint32_t token = page.picker.opened.frozen[pin];
        if (lv_source_frozen_token(pin) != token) {
            lv_src_frozen_name(out, pin + 1u, " CHANGED");
            return;
        }
        /* The short file name already includes the originating pattern,
         * BUF and complete ID. Reserve two columns for the source marker. */
        if (sb_persist_label(pin, token, out, LV_SRC_LABEL - 2u)) {
            mark_current(id, out);
            return;
        }
    }
    uint32_t ready = 0;
    for (uint32_t i = 0; i < LV_SRC_BUFFERS; ++i)
        if (live_state.live[i])
            ready |= 1u << i;
    lv_src_label(&page.picker, rank, ready, out);
}

/* A00 is the actual OFF command, even on a bound track. Only annotate it
 * when that track opened at zero. Never label a provisional move to OFF
 * from a regular sample or a held-step edit as a private binding. */
static int page_off_label(uint8_t *view, char *out)
{
    struct lv_src_site site;
    struct lv_src_context s;
    if (!lv_source_snapshot(view, &site, &s) || site.saved || s.current.slot)
        return 0;
    uint32_t id = lv_src_play_binding(&s, 0, 0);
    if (!id)
        return 0;
    const char *label = id <= LV_SRC_BUFFERS ? "000 OFF < BUF 1 *" : "000 OFF < ";
    for (uint32_t i = 0; i < LV_SRC_LABEL; ++i) {
        out[i] = label[i];
        if (!label[i])
            break;
    }
    if (id <= LV_SRC_BUFFERS)
        out[14] = (char)('0' + id);
#if SB_PROJECT_RESIDENCY
    else if (id > LV_SRC_PUBLIC)
        lv_src_saved_name(out + 10, id - LV_SRC_PUBLIC, " *");
#endif
    else
        lv_src_frozen_name(out + 10, id - LV_SRC_BUFFERS, " *");
    return 1;
}
#endif
