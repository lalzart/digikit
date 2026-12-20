/* Exercise the same key and list adapter as the opt-in native build. The
 * simulated selector retains its own provisional default and opening slot. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define LV_SRC_BANK_EXPERIMENT 1
#include "../src/cf/source-confirm.h"

enum { YES = 10, UP = 11, NO = 12, LEFT = 13, DOWN = 14, RIGHT = 15 };
enum { PRESS = 1, REPEAT = 8, RELEASE = 16 };

struct lv_state live_state;
static struct {
    int32_t error;
    uint32_t scaler_ready;
    uint8_t scaler[256];
} live_selector;
static uint8_t view[1];
static struct lv_src_context track;
static struct lv_src_site context;
static uint32_t func, count, highlight, placed;
static struct lv_src_choice committed;

static void original_selector_build(uint8_t *v);
static void move_rank(uint8_t *v, uint32_t rank);
static uint32_t bank(const uint8_t *v)
{
    assert(v == view);
    return track.current.slot;
}
static int dk_fw_input_key_down(uint32_t key)
{
    assert(key == 17);
    return func;
}
static void dk_fw_input_scaler_ctor(uint8_t *scaler)
{
    assert(scaler == live_selector.scaler);
}
void lv_source_opened(void)
{
}
int sb_persist_label(uint32_t pin, uint32_t token, char *out, uint32_t size)
{
    assert(pin < LV_SRC_FROZEN && track.frozen[pin] == token);
    if (pin != 15 || token != 921)
        return 0;
    const char name[] = "H16-B4-1234ABCD";
    assert(size >= sizeof name);
    memcpy(out, name, sizeof name);
    return 1;
}
#if SB_PROJECT_RESIDENCY
static uint32_t saved_tokens[SB_RESIDENT_TAKES], ordinary, linked, swapped, label_reads;
static uint32_t masked, held;
uint32_t dkrt_irq_mask(void)
{
    assert(!masked);
    return masked = 1;
}
void dkrt_irq_restore(uint32_t mask)
{
    assert(masked && mask == 1);
    masked = 0;
}
int sb_pin_busy(uint32_t pin)
{
    assert(masked && pin < LV_SRC_FROZEN);
    return !!(held & (1u << pin));
}
uint32_t sb_persist_resident_token(uint32_t index)
{
    assert(index < SB_RESIDENT_TAKES);
    return saved_tokens[index];
}
int sb_persist_resident_label(uint32_t index, uint32_t token, char *out, uint32_t size)
{
    ++label_reads;
    if (!token || token != sb_persist_resident_token(index))
        return 0;
    assert(size == 16);
    assert(snprintf(out, size, "%c%02u-B%u-%08X", 'A' + (int)(index / 16), index % 16 + 1,
                    index % 4 + 1, 0x12340000u + index) == 15);
    return 1;
}
uint32_t sb_src_binding(uint32_t t)
{
    assert(t == track.track);
    return track.current.binding;
}
int32_t sb_assign_resident(uint32_t index, uint32_t token, uint32_t t)
{
    assert(t == track.track && index < SB_RESIDENT_TAKES && saved_tokens[index] == token);
    assert(!committed.slot && committed.binding == LV_SRC_PUBLIC + index + 1);
    ++linked;
    return DK_LIVE_OK;
}
int32_t lv_assign(uint32_t row, uint32_t t)
{
    assert(t == track.track && row < LV_SRC_PUBLIC && row + 1 == committed.binding);
    ++ordinary;
    return DK_LIVE_OK;
}
#include "../src/cf/selector-assign.h"
#endif
uint32_t lv_source_frozen_token(uint32_t pin)
{
    assert(pin < LV_SRC_FROZEN);
#if SB_PROJECT_RESIDENCY
    uint32_t generation = live_state.snapshots[pin].generation;
    if (generation && !lv_src_show_pin(pin, generation))
        return 0;
#endif
    return track.frozen[pin];
}
#include "../src/cf/selector-page.h"

static void original_selector_build(uint8_t *v)
{
    count = on_page(v) ? page_count() : 128;
}
static void move_rank(uint8_t *v, uint32_t rank)
{
    assert(v == view && rank < count);
    highlight = rank;
}
int lv_source_snapshot(uint8_t *v, struct lv_src_site *site, struct lv_src_context *state)
{
    assert(v == view);
    *site = context;
    *state = track;
#if SB_PROJECT_RESIDENCY
    for (unsigned i = 0; i < LV_SRC_FROZEN; ++i)
        state->frozen[i] = lv_source_frozen_token(i);
#endif
    return track.eligible;
}
int32_t lv_source_place(uint8_t *v, const uint32_t *event, const struct lv_src_site *site,
                        const struct lv_src_context *s, struct lv_src_choice replacement)
{
    assert(v == view && !on_page(v) && event[3] == YES && event[4] == RELEASE);
    assert(site->saved == context.saved && site->parent == context.parent);
    assert(s->track == track.track && s->current.slot == track.current.slot);
    assert(count == 128 && highlight == track.current.slot);
    ++placed;
    committed = replacement;
#if SB_PROJECT_RESIDENCY
    if (swapped && replacement.binding > LV_SRC_PUBLIC)
        ++saved_tokens[replacement.binding - LV_SRC_PUBLIC - 1u];
    return lv_src_assign(s, replacement);
#else
    return 0;
#endif
}
static int key(uint32_t id, uint32_t flags)
{
    const uint32_t event[] = {0, 0, 0, id, flags};
    return page_key(view, event);
}
static void setup(void)
{
    page_reset();
    track = (struct lv_src_context){
        .epoch = 8, .kit = 3, .track = 9, .current = {.slot = 127}, .eligible = 1};
    context = (struct lv_src_site){.parent = 66, .saved = 1};
    live_state.epoch = track.epoch;
#if SB_PROJECT_RESIDENCY
    track.resident_token = sb_persist_resident_token;
    memset(saved_tokens, 0, sizeof saved_tokens);
    memset(live_state.project_row, 0, sizeof live_state.project_row);
    memset(live_state.snapshots, 0, sizeof live_state.snapshots);
    held = 0;
    assert(!masked);
    ordinary = linked = swapped = label_reads = 0;
#endif
    count = 128;
    placed = 0;
}

static void browse(void)
{
    setup();
    for (uint32_t i = 128; i < 1024; ++i) {
        track.current.slot = (uint16_t)i;
        assert(!key(LEFT, PRESS) && !on_page(view));
    }
    track.current.slot = 127;
    track.eligible = 0;
    assert(!key(LEFT, PRESS));
    track.eligible = 1;
    func = 1;
    assert(!key(LEFT, PRESS));
    func = 0;
    assert(key(LEFT, PRESS) && key(LEFT, RELEASE) && count == 4 && !highlight);
    char label[LV_SRC_LABEL];
    page_label(2, label);
    assert(!strcmp(label, "BUF 3 EMPTY"));
    live_state.live[2] = 1;
    page_label(2, label);
    assert(!strcmp(label, "BUF 3 READY"));
    assert(key(DOWN, PRESS) && key(DOWN, REPEAT) && key(DOWN, RELEASE) && highlight == 2);
    assert(key(RIGHT, PRESS) && count == 128 && highlight == 127);
    assert(!key(RIGHT, RELEASE) && !on_page(view));
    assert(key(LEFT, PRESS) && !key(NO, PRESS) && !key(NO, RELEASE));
    assert(count == 128 && highlight == 127 && !placed && track.current.slot == 127);
}

static void accept(void)
{
    setup();
    assert(key(LEFT, PRESS) && key(DOWN, PRESS));
    assert(key(YES, PRESS) && !placed && key(YES, RELEASE));
    assert(placed == 1 && committed.binding == 2 && !committed.slot && !committed.token);
    assert(!key(YES, RELEASE) && placed == 1);
    track.current = (struct lv_src_choice){.binding = 2};
    track.frozen[7] = 361;
    assert(key(LEFT, PRESS) && highlight == 1 && count == 5);
    page_move(view, INT32_MAX);
    assert(highlight == 4 && key(YES, PRESS) && key(YES, RELEASE));
    assert(placed == 2 && committed.binding == 12 && committed.token == 361);
    track.machine = 1;
    track.current = committed;
    assert(key(LEFT, PRESS) && highlight == 4 && count == 5);
    char label[LV_SRC_LABEL];
    page_label(4, label);
    assert(!strcmp(label, "F8 FROZEN *"));
    page_label(5, label);
    assert(!label[0] && key(DOWN, PRESS) && highlight == 4);
    assert(!key(NO, PRESS) && placed == 2);
}

static void feedback(void)
{
    setup();
    char label[LV_SRC_LABEL];
    context.saved = 0;
    track.current = (struct lv_src_choice){0};
    assert(!page_off_label(view, label));
    track.current.binding = 4;
    track.eligible = 0;
    assert(!page_off_label(view, label));
    track.eligible = 1;
    context.saved = 3;
    assert(!page_off_label(view, label));
    context.saved = 0;
    assert(page_off_label(view, label) && !strcmp(label, "000 OFF < BUF 4 *"));
    assert(key(LEFT, PRESS) && highlight == 3);
    assert(key(UP, PRESS) && highlight == 2);
    page_label(3, label);
    assert(!strcmp(label, "BUF 4 EMPTY *"));
    live_state.live[3] = 1;
    page_label(3, label);
    assert(!strcmp(label, "BUF 4 READY *"));
    page_label(2, label);
    assert(!strchr(label, '*'));
    assert(key(RIGHT, PRESS) && highlight == 0 && !placed);

    track.frozen[7] = 183;
    track.current = (struct lv_src_choice){0, 12, 183};
    assert(page_off_label(view, label) && !strcmp(label, "000 OFF < F8 *"));
    assert(key(LEFT, PRESS) && highlight == 4 && key(YES, PRESS));
    track.frozen[0] = 201;
    page_label(4, label);
    assert(!strcmp(label, "F8 FROZEN *"));
    track.frozen[7] = 0;
    page_label(4, label);
    assert(!strcmp(label, "F8 CHANGED"));
    track.frozen[7] = 202;
    page_label(4, label);
    assert(!strcmp(label, "F8 CHANGED"));
    assert(key(YES, RELEASE) && !placed && !on_page(view));
    assert(!page_off_label(view, label));
}

static void upper_rows(void)
{
    setup();
    char label[LV_SRC_LABEL];
    context.saved = 0;
    track.frozen[9] = 622;
    track.frozen[15] = 921;
    track.current = (struct lv_src_choice){0, 20, 921};
    assert(page_off_label(view, label) && !strcmp(label, "000 OFF < F16 *"));
    assert(key(LEFT, PRESS) && count == 6 && highlight == 5);
    page_label(5, label);
    assert(!strcmp(label, "H16-B4-1234ABCD *"));
    assert(key(UP, PRESS) && highlight == 4);
    page_label(4, label);
    assert(!strcmp(label, "F10 FROZEN"));
    page_label(5, label);
    assert(!strcmp(label, "H16-B4-1234ABCD *"));
    assert(key(YES, PRESS) && key(YES, RELEASE));
    assert(placed == 1 && committed.binding == 14 && committed.token == 622);
    track.current = committed;
    assert(key(LEFT, PRESS) && key(DOWN, PRESS) && highlight == 5);
    page_label(5, label);
    assert(!strcmp(label, "H16-B4-1234ABCD"));
    assert(key(YES, PRESS));
    track.frozen[15] = 922;
    page_label(5, label);
    assert(!strcmp(label, "F16 CHANGED"));
    assert(key(YES, RELEASE) && placed == 1);
    assert(key(LEFT, PRESS) && key(DOWN, PRESS) && key(YES, PRESS));
    track.frozen[15] = 0;
    page_label(5, label);
    assert(!strcmp(label, "F16 CHANGED"));
    assert(key(YES, RELEASE) && placed == 1);
}

static void changed_during_gesture(void)
{
    for (uint32_t i = 0; i < 9; ++i) {
        setup();
        track.frozen[0] = 509;
        assert(key(LEFT, PRESS));
        page_move(view, 4);
        if (i)
            assert(key(YES, PRESS));
        if (i == 1)
            ++context.parent;
        if (i == 2)
            ++context.saved;
        if (i == 3)
            ++track.epoch;
        if (i == 4)
            ++track.frozen[0];
        if (i == 5)
            track.eligible = 0;
        if (i == 6)
            assert(key(UP, PRESS));
        if (i == 7)
            ++track.revision;
        if (i == 8)
            track.track = 4;
        assert(key(YES, RELEASE) && !placed && !on_page(view) && count == 128);
    }
}
#ifdef SB_PROJECT_128_TAKES
#include "selector-resident-host.inc"
#endif
int main(void)
{
    browse();
    accept();
    feedback();
    upper_rows();
    changed_during_gesture();
#ifdef SB_PROJECT_128_TAKES
    saved_window();
    saved_identity();
    saved_werp();
    saved_handoff();
#endif
    return 0;
}
