/* The BUF page is a property of this picker. Native banks, row counts and
 * parameter values are left untouched, including all OFF rows and bank H. */
#include "selector-bank.h"
#include "sb-machine.h"

/* Match the take range admitted by pin.c, including its reserved upper value. */
static int valid_token(uint32_t token)
{
    return token && token < 0xffffu;
}

static int valid(struct lv_src_choice choice)
{
    if (choice.slot >= 1024 || (choice.slot && choice.binding))
        return 0;
    if (choice.binding <= LV_SRC_BUFFERS)
        return !choice.token;
    return choice.binding <= LV_SRC_ROWS && valid_token(choice.token);
}

static int available(const struct lv_src_context *c, struct lv_src_choice choice)
{
    if (!valid(choice))
        return 0;
#if SB_PROJECT_RESIDENCY
    if (choice.binding > LV_SRC_PUBLIC)
        return c->resident_token &&
               c->resident_token(choice.binding - LV_SRC_PUBLIC - 1u) == choice.token;
#endif
    if (choice.binding > LV_SRC_BUFFERS)
        return c->frozen[choice.binding - LV_SRC_BUFFERS - 1] == choice.token;
    return 1;
}

static int active(const struct lv_src_context *c)
{
    return c && c->epoch && c->kit && c->track < 16 && sb_sample_code(c->machine) &&
           available(c, c->current);
}

uint32_t lv_src_count(const struct lv_src_picker *p)
{
    return p && p->opened.epoch ? p->count : 0;
}

void lv_src_cancel(struct lv_src_picker *p)
{
    if (p)
        p->opened.epoch = 0;
}

int lv_src_open(struct lv_src_picker *p, const struct lv_src_context *context)
{
    if (!p || !active(context) || !context->eligible) {
        lv_src_cancel(p);
        return 0;
    }
    /* Field copies keep this freestanding on the target compiler. */
    p->opened.epoch = context->epoch;
    p->opened.kit = context->kit;
    p->opened.track = context->track;
    p->opened.revision = context->revision;
    p->opened.current = context->current;
    p->opened.eligible = context->eligible;
    p->opened.machine = context->machine;
    p->native_cursor = context->current.slot;
    p->in_buffers = context->current.binding != 0;
    p->row = 0;
    /* Freeze the row map while browsing. Filling a gap in the list must
     * never silently redirect a confirmation to another take. */
    p->count = 0;
    for (uint32_t i = 0; i < LV_SRC_BUFFERS; ++i)
        p->bindings[p->count++] = (uint8_t)(i + 1);
    for (uint32_t i = 0; i < LV_SRC_FROZEN; ++i) {
        uint32_t token = context->frozen[i];
        p->opened.frozen[i] = token;
        if (valid_token(token))
            p->bindings[p->count++] = (uint8_t)(LV_SRC_BUFFERS + i + 1);
    }
#if SB_PROJECT_RESIDENCY
    p->opened.resident_token = context->resident_token;
    for (uint32_t i = 0; i < SB_RESIDENT_TAKES; ++i) {
        uint32_t token = context->resident_token ? context->resident_token(i) : 0;
        p->resident[i] = valid_token(token) ? (uint16_t)token : 0;
        if (context->current.binding == LV_SRC_PUBLIC + i + 1u &&
            context->current.token != p->resident[i]) {
            lv_src_cancel(p);
            return 0;
        }
        if (p->resident[i])
            p->bindings[p->count++] = (uint8_t)(LV_SRC_PUBLIC + i + 1u);
    }
#endif
    if (p->in_buffers) {
        while (p->row < p->count && p->bindings[p->row] != context->current.binding)
            ++p->row;
        if (p->row == p->count) {
            lv_src_cancel(p);
            return 0;
        }
    }
    return 1;
}

int lv_src_cursor(struct lv_src_picker *p, uint32_t slot)
{
    if (!p || !p->opened.epoch || p->in_buffers)
        return 0;
    if (slot >= 1024) {
        lv_src_cancel(p);
        return 0;
    }
    p->native_cursor = (uint16_t)slot;
    return 1;
}

int lv_src_bank(struct lv_src_picker *p, int32_t direction)
{
    if (!p || !p->opened.epoch || !direction)
        return 0;
    if (p->in_buffers) {
        if (direction > 0)
            p->in_buffers = 0;
        return 1;
    }
    if (direction > 0 || p->native_cursor >= 128 || !lv_src_count(p))
        return 0;
    p->in_buffers = 1;
    return 1;
}

int lv_src_rows(struct lv_src_picker *p, int32_t delta)
{
    if (!p || !p->opened.epoch || !p->in_buffers)
        return 0;
    /* Clamp before adding, including large encoder events. */
    int32_t last = (int32_t)lv_src_count(p) - 1;
    if (delta < -p->row)
        p->row = 0;
    else if (delta > last - p->row)
        p->row = (uint8_t)last;
    else
        p->row = (uint8_t)(p->row + delta);
    return 1;
}

void lv_src_frozen_name(char *out, uint32_t number, const char *suffix)
{
    *out++ = 'F';
    if (number >= 10) {
        *out++ = '1';
        number -= 10;
    }
    *out++ = (char)('0' + number);
    while ((*out++ = *suffix++)) {
    }
}

#if SB_PROJECT_RESIDENCY
void lv_src_saved_name(char *out, uint32_t number, const char *suffix)
{
    *out++ = 'S';
    if (number >= 100)
        *out++ = (char)('0' + number / 100);
    if (number >= 10)
        *out++ = (char)('0' + number / 10 % 10);
    *out++ = (char)('0' + number % 10);
    while ((*out++ = *suffix++)) {
    }
}
#endif

int lv_src_tile_name(uint32_t id, char out[5])
{
    if (!id || id > LV_SRC_ROWS)
        return 0;
    if (id <= LV_SRC_BUFFERS) {
        out[0] = 'B';
        out[1] = 'U';
        out[2] = 'F';
        out[3] = (char)('0' + id);
        out[4] = 0;
    }
#if SB_PROJECT_RESIDENCY
    else if (id > LV_SRC_PUBLIC)
        lv_src_saved_name(out, id - LV_SRC_PUBLIC, "");
#endif
    else
        lv_src_frozen_name(out, id - LV_SRC_BUFFERS, "");
    return 1;
}

int lv_src_label(const struct lv_src_picker *p, uint32_t row, uint32_t ready_mask,
                 char out[LV_SRC_LABEL])
{
    if (row >= lv_src_count(p) || !p->in_buffers || !out)
        return 0;
    uint32_t id = p->bindings[row];
    /* The native highlight moves before YES. Keep the marker on the
     * committed source even when the cursor is on a different row. */
    int linked = p->opened.current.binding == id;
#if SB_PROJECT_RESIDENCY
    if (id > LV_SRC_PUBLIC) {
        lv_src_saved_name(out, id - LV_SRC_PUBLIC, linked ? " SAVED *" : " SAVED");
        return 1;
    }
#endif
    if (id > LV_SRC_BUFFERS) {
        lv_src_frozen_name(out, id - LV_SRC_BUFFERS, linked ? " FROZEN *" : " FROZEN");
        return 1;
    }
    const char *label;
    if (ready_mask & (1u << (id - 1)))
        label = linked ? "BUF 1 READY *" : "BUF 1 READY";
    else
        label = linked ? "BUF 1 EMPTY *" : "BUF 1 EMPTY";
    for (uint32_t i = 0; i < LV_SRC_LABEL; ++i) {
        out[i] = label[i];
        if (!label[i])
            break;
    }
    out[4] = (char)('0' + id);
    return 1;
}

int lv_src_confirm(struct lv_src_picker *p, const struct lv_src_context *now,
                   struct lv_src_choice *replacement)
{
    if (!p || !p->opened.epoch)
        return 0;
    const struct lv_src_context *start = &p->opened;
    int matches = now && now->eligible && now->epoch == start->epoch && now->kit == start->kit &&
                  now->track == start->track && now->machine == start->machine &&
                  now->revision == start->revision && now->current.slot == start->current.slot &&
                  now->current.binding == start->current.binding &&
                  now->current.token == start->current.token && available(now, now->current);
    lv_src_cancel(p);
    if (!matches || !replacement)
        return 0;
    struct lv_src_choice choice = {.slot = p->native_cursor};
    if (p->in_buffers) {
        if (p->row >= p->count)
            return 0;
        choice.slot = 0;
        choice.binding = p->bindings[p->row];
        if (choice.binding > LV_SRC_BUFFERS) {
#if SB_PROJECT_RESIDENCY
            if (choice.binding > LV_SRC_ROWS)
                return 0;
            if (choice.binding > LV_SRC_PUBLIC)
                choice.token = p->resident[choice.binding - LV_SRC_PUBLIC - 1u];
            else
#endif
                choice.token = start->frozen[choice.binding - LV_SRC_BUFFERS - 1];
        }
    }
    if (!available(now, choice))
        return 0;
    *replacement = choice;
    return 1;
}

uint32_t lv_src_play_binding(const struct lv_src_context *c, uint32_t frame_slot, int sample_locked)
{
    return !sample_locked && !frame_slot && active(c) ? c->current.binding : 0;
}
