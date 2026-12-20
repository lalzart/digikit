#include <assert.h>
#include <string.h>
#include <stdio.h>
#include "../src/cf/selector-bank.h"

static struct lv_src_context track16 = {
    .epoch = 2, .kit = 5, .track = 15, .current = {0}, .eligible = 1};

static void native_rows(void)
{
    for (uint32_t slot = 0; slot < 1024; ++slot) {
        struct lv_src_context t = track16;
        struct lv_src_picker p;
        struct lv_src_choice next;
        t.current.slot = (uint16_t)slot;
        assert(lv_src_open(&p, &t));
        assert(!p.in_buffers && p.native_cursor == slot);
        assert(!lv_src_rows(&p, 1));
        assert(!lv_src_bank(&p, 1));
        if (slot < 128) {
            assert(lv_src_bank(&p, -1));
            assert(p.in_buffers && p.row == 0);
            assert(lv_src_bank(&p, -1) && p.in_buffers);
            assert(lv_src_rows(&p, 2) && p.row == 2);
            assert(!lv_src_cursor(&p, 0));
            assert(lv_src_bank(&p, 1) && !p.in_buffers);
            assert(p.native_cursor == slot);
            assert(lv_src_bank(&p, -1) && p.row == 2);
            assert(lv_src_bank(&p, 1));
        } else {
            assert(!lv_src_bank(&p, -1));
        }
        assert(lv_src_confirm(&p, &t, &next));
        assert(next.slot == slot && !next.binding);
        assert(!lv_src_confirm(&p, &t, &next));
    }
}

static void virtual_rows(void)
{
    struct lv_src_picker p;
    struct lv_src_choice next;
    char label[LV_SRC_LABEL];
    assert(lv_src_open(&p, &track16));
    assert(!lv_src_label(&p, 0, 0, label));
    assert(lv_src_bank(&p, -1));
    assert(!lv_src_label(&p, 4, 0, label));
    assert(!lv_src_label(&p, UINT32_MAX, 0, label));
    assert(lv_src_rows(&p, INT32_MAX) && p.row == 3);
    assert(lv_src_rows(&p, INT32_MIN) && p.row == 0);
    for (uint32_t i = 0; i < 4; ++i) {
        char empty[] = "BUF 1 EMPTY", ready[] = "BUF 1 READY";
        empty[4] = ready[4] = (char)('1' + i);
        for (uint32_t mask = 0; mask < 16; ++mask) {
            assert(lv_src_label(&p, i, mask, label));
            assert(!strcmp(label, (mask & (1u << i)) ? ready : empty));
        }
        assert(lv_src_rows(&p, (int32_t)i - p.row));
        assert(lv_src_confirm(&p, &track16, &next));
        assert(next.slot == 0 && next.binding == i + 1);
        struct lv_src_context bound = track16;
        bound.current = next;
        assert(lv_src_open(&p, &bound));
        assert(p.in_buffers && p.row == i);
        assert(lv_src_bank(&p, 1) && p.native_cursor == 0);
        lv_src_cancel(&p);
        assert(!lv_src_confirm(&p, &bound, &next));
        assert(lv_src_play_binding(&bound, 0, 0) == i + 1);
        assert(lv_src_open(&p, &track16) && lv_src_bank(&p, -1));
    }
}

static void defaults_and_locks(void)
{
    for (uint32_t buf = 1; buf <= 4; ++buf) {
        struct lv_src_context t = track16;
        t.current.binding = (uint8_t)buf;
        for (uint32_t slot = 0; slot < 1024; ++slot) {
            struct lv_src_picker p;
            struct lv_src_choice next;
            assert(lv_src_open(&p, &t));
            /* Explicit locks, including OFF, are transient. */
            assert(lv_src_play_binding(&t, slot, 1) == 0);
            assert(lv_src_play_binding(&t, slot, 0) == (slot ? 0 : buf));
            assert(lv_src_play_binding(&t, 0, 0) == buf);
            /* An explicit native default is a replacement, including OFF. */
            assert(lv_src_bank(&p, 1));
            assert(lv_src_cursor(&p, slot));
            assert(t.current.binding == buf);
            assert(lv_src_confirm(&p, &t, &next));
            assert(!next.binding && next.slot == slot);
            struct lv_src_context detached = t;
            detached.current = next;
            assert(!lv_src_play_binding(&detached, 0, 0));
            assert(lv_src_open(&p, &detached));
            assert(!p.in_buffers && p.native_cursor == slot);
            assert(lv_src_cursor(&p, 0));
            assert(lv_src_confirm(&p, &detached, &next));
            assert(!next.slot && !next.binding);
        }
    }
}

static void rejected_inputs(void)
{
    struct lv_src_picker p;
    struct lv_src_choice next = {.slot = 1023};
    struct lv_src_context t = track16;
    struct lv_src_context changed[] = {t, t, t, t, t, t};
    ++changed[0].epoch;
    ++changed[1].kit;
    --changed[2].track;
    changed[3].current.slot = 1023;
    changed[4].current.binding = 4;
    changed[5].eligible = 0;
    for (uint32_t i = 0; i < sizeof(changed) / sizeof(changed[0]); ++i) {
        assert(lv_src_open(&p, &t) && lv_src_bank(&p, -1));
        assert(!lv_src_confirm(&p, &changed[i], &next));
        assert(!lv_src_confirm(&p, &t, &next));
        assert(next.slot == 1023 && !next.binding);
    }
    assert(lv_src_open(&p, &t));
    assert(!lv_src_cursor(&p, 0x401));
    assert(!lv_src_confirm(&p, &t, &next));
    const struct lv_src_choice invalid[] = {{1024, 0, 0},        {0x404, 0, 0}, {0, 5, 0},
                                            {127, 4, 0},         {0, 1, 23},    {0, 21, 12},
                                            {0, 5, 0x80000000u}, {1, 0, 4}};
    for (uint32_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        t.current = invalid[i];
        assert(!lv_src_open(&p, &t));
        assert(!lv_src_play_binding(&t, 0, 0));
    }
    assert(!lv_src_open(&p, &changed[5]));
}

static void frozen_rows(void)
{
    struct lv_src_context t = track16;
    t.frozen[1] = 91;
    t.frozen[7] = 183;
    struct lv_src_picker p;
    struct lv_src_choice next;
    char label[LV_SRC_LABEL];
    assert(lv_src_open(&p, &t) && lv_src_count(&p) == 6);
    assert(lv_src_bank(&p, -1));
    assert(lv_src_label(&p, 4, 0, label) && !strcmp(label, "F2 FROZEN"));
    assert(lv_src_label(&p, 5, 15, label) && !strcmp(label, "F8 FROZEN"));
    assert(!lv_src_label(&p, 6, 15, label));
    assert(lv_src_rows(&p, INT32_MAX) && p.row == 5);
    /* Filling an earlier gap cannot redirect the pending choice. */
    t.frozen[0] = 311;
    assert(lv_src_confirm(&p, &t, &next));
    assert(!next.slot && next.binding == 12 && next.token == 183);
    assert(!lv_src_count(&p));
    t.current = next;
    assert(lv_src_open(&p, &t) && p.row == 6 && p.in_buffers);
    assert(lv_src_label(&p, p.row, 0, label) && !strcmp(label, "F8 FROZEN *"));
    assert(lv_src_play_binding(&t, 0, 0) == 12);
    assert(!lv_src_play_binding(&t, 0, 1));
    assert(!lv_src_play_binding(&t, 1023, 0));
    assert(lv_src_rows(&p, INT32_MIN) && p.row == 0);
    assert(lv_src_confirm(&p, &t, &next));
    assert(next.binding == 1 && !next.token && !next.slot);
    assert(lv_src_open(&p, &t) && lv_src_bank(&p, 1));
    assert(lv_src_cursor(&p, 1023) && lv_src_confirm(&p, &t, &next));
    assert(next.slot == 1023 && !next.binding && !next.token);
    assert(lv_src_open(&p, &t) && lv_src_bank(&p, 1));
    assert(lv_src_confirm(&p, &t, &next));
    assert(!next.slot && !next.binding && !next.token);
}

static void stale_takes(void)
{
    struct lv_src_context t = track16;
    t.frozen[0] = 33;
    t.frozen[1] = 65;
    t.current = (struct lv_src_choice){0, 5, 33};
    struct lv_src_context changed[] = {t, t, t, t, t, t};
    changed[0].frozen[1] = 0; /* highlighted take removed */
    changed[1].frozen[1] = 99;
    changed[2].frozen[0] = 0; /* existing binding is stale */
    changed[3].machine = 3;
    ++changed[4].revision;
    ++changed[5].epoch;
    struct lv_src_picker p;
    struct lv_src_choice next = {.slot = 721};
    for (uint32_t i = 0; i < sizeof(changed) / sizeof(changed[0]); ++i) {
        assert(lv_src_open(&p, &t) && p.row == 4);
        assert(lv_src_rows(&p, 1) && p.row == 5);
        assert(!lv_src_confirm(&p, &changed[i], &next));
        assert(next.slot == 721 && !next.binding && !next.token);
        assert(!lv_src_confirm(&p, &t, &next));
    }
    assert(!lv_src_open(&p, &changed[2]));
    assert(!lv_src_play_binding(&changed[2], 0, 0));
    t.frozen[0] = 77;
    assert(!lv_src_play_binding(&t, 0, 0));
}

static void all_frozen_rows(void)
{
    struct lv_src_context t = track16;
    struct lv_src_picker p;
    struct lv_src_choice next;
    char expected[LV_SRC_LABEL], label[LV_SRC_LABEL];
    for (uint32_t i = 0; i < LV_SRC_FROZEN; ++i)
        t.frozen[i] = 1900u + i;
    /* Frozen rows follow the same four live buffers on every machine. */
    for (uint32_t machine = 0; machine <= 2; ++machine) {
        t.machine = (uint8_t)machine;
        uint32_t offset = LV_SRC_BUFFERS;
        for (uint32_t i = 0; i < 16; ++i) {
            t.current = (struct lv_src_choice){0};
            assert(lv_src_open(&p, &t) && lv_src_count(&p) == 16 + offset);
            assert(lv_src_bank(&p, -1) && lv_src_rows(&p, (int32_t)(i + offset)));
            snprintf(expected, sizeof expected, "F%u FROZEN", i + 1u);
            assert(lv_src_label(&p, p.row, 0, label) && !strcmp(label, expected));
            assert(lv_src_confirm(&p, &t, &next));
            assert(next.binding == 5 + i && next.token == t.frozen[i] && !next.slot);
            t.current = next;
            assert(lv_src_open(&p, &t) && p.row == i + offset);
            strcat(expected, " *");
            assert(lv_src_label(&p, p.row, 0, label) && !strcmp(label, expected));
            assert(lv_src_play_binding(&t, 0, 0) == 5 + i);
            assert(!lv_src_play_binding(&t, 0, 1));
            assert(!lv_src_play_binding(&t, 1023, 0));
            ++t.frozen[i];
            assert(!lv_src_confirm(&p, &t, &next));
        }
    }
}

static void grain_sources(uint8_t machine)
{
    struct lv_src_context t = track16;
    struct lv_src_picker p;
    struct lv_src_choice next;
    char label[LV_SRC_LABEL];
    t.machine = machine;
    t.frozen[0] = 0xffffu;
    t.frozen[1] = 0x10000u;
    assert(lv_src_open(&p, &t) && lv_src_count(&p) == LV_SRC_BUFFERS);
    assert(lv_src_bank(&p, -1) && lv_src_confirm(&p, &t, &next));
    assert(next.binding == 1 && !next.token);
    t.current = (struct lv_src_choice){0, 5, 0xffffu};
    assert(!lv_src_open(&p, &t) && !lv_src_play_binding(&t, 0, 0));
    t.current = (struct lv_src_choice){0};
    t.frozen[6] = 22;
    assert(lv_src_open(&p, &t) && lv_src_bank(&p, -1));
    assert(lv_src_count(&p) == 5 && lv_src_rows(&p, INT32_MAX) && p.row == 4);
    assert(lv_src_label(&p, 4, 15, label) && !strcmp(label, "F7 FROZEN"));
    assert(lv_src_confirm(&p, &t, &next) && next.binding == 11 && next.token == 22);
    t.current = next;
    assert(lv_src_open(&p, &t) && p.in_buffers && p.row == 4);
    t.current = (struct lv_src_choice){0, 1, 0};
    assert(lv_src_open(&p, &t) && p.in_buffers && p.row == 0);
    assert(lv_src_play_binding(&t, 0, 0) == 1);
    t.current = (struct lv_src_choice){0};
    for (uint32_t i = 0; i < LV_SRC_FROZEN; ++i)
        t.frozen[i] = i + 11;
    for (uint32_t type = 0; type < 7; ++type) {
        t.machine = (uint8_t)type;
        if (type > 4) {
            assert(!lv_src_open(&p, &t));
            continue;
        }
        assert(lv_src_open(&p, &t) && lv_src_bank(&p, -1) && lv_src_count(&p) == 20);
        assert(lv_src_rows(&p, 19) && p.row == 19);
        assert(lv_src_confirm(&p, &t, &next));
        assert(next.binding == 20 && next.token == 26 && !next.slot);
    }
}

#if SB_PROJECT_RESIDENCY
static uint32_t saved[SB_RESIDENT_TAKES], mutate;
static uint32_t saved_token(uint32_t i)
{
    assert(i < SB_RESIDENT_TAKES);
    uint32_t token = saved[i];
    if (mutate && i == SB_RESIDENT_TAKES - 1u)
        ++saved[i];
    return token;
}

static void all_saved_rows(void)
{
    struct lv_src_context t = track16;
    struct lv_src_picker p;
    struct lv_src_choice next;
    char expected[LV_SRC_LABEL], label[LV_SRC_LABEL];
    t.resident_token = saved_token;
    for (unsigned i = 0; i < SB_RESIDENT_TAKES; ++i)
        saved[i] = 0xfffeu - i;
    for (unsigned machine = 0; machine <= 2; ++machine) {
        t.machine = (uint8_t)machine;
        unsigned offset = LV_SRC_BUFFERS;
        for (unsigned i = 0; i < SB_RESIDENT_TAKES; ++i) {
            t.current = (struct lv_src_choice){0};
            assert(lv_src_open(&p, &t) && lv_src_count(&p) == SB_RESIDENT_TAKES + offset);
            assert(lv_src_bank(&p, -1) && lv_src_rows(&p, (int32_t)(i + offset)));
            snprintf(expected, sizeof expected, "S%u SAVED", i + 1u);
            assert(lv_src_label(&p, p.row, 0, label) && !strcmp(label, expected));
            assert(lv_src_confirm(&p, &t, &next));
            assert(!next.slot && next.binding == LV_SRC_PUBLIC + i + 1u && next.token == saved[i]);
            t.current = next;
            assert(lv_src_open(&p, &t) && p.row == i + offset && p.in_buffers);
            strcat(expected, " *");
            assert(lv_src_label(&p, p.row, 0, label) && !strcmp(label, expected));
            assert(lv_src_play_binding(&t, 0, 0) == next.binding);
            assert(!lv_src_play_binding(&t, 0, 1) && !lv_src_play_binding(&t, 1023, 0));
            saved[i] = 0;
            assert(!lv_src_confirm(&p, &t, &next) && !lv_src_play_binding(&t, 0, 0));
            saved[i] = next.token;
        }
    }
    /* The current row changes between the eligibility check and page construction. */
    mutate = 1;
    assert(!lv_src_open(&p, &t) && !lv_src_count(&p));
    mutate = 0;
    t.current = (struct lv_src_choice){0};
    memset(saved, 0, sizeof saved);
    saved[0] = 0xffff;
    saved[1] = 0x10000;
    saved[2] = UINT32_MAX;
    assert(lv_src_open(&p, &t) && lv_src_count(&p) == LV_SRC_BUFFERS && lv_src_bank(&p, -1));
}
#endif

static void tile_names(void)
{
    char label[5], expected[16];
    assert(!lv_src_tile_name(0, label));
    assert(!lv_src_tile_name(LV_SRC_ROWS + 1u, label));
    assert(!lv_src_tile_name(UINT32_MAX, label));
    for (uint32_t id = 1; id <= LV_SRC_ROWS; ++id) {
        if (id <= 4)
            snprintf(expected, sizeof expected, "BUF%u", id);
        else if (id <= 20)
            snprintf(expected, sizeof expected, "F%u", id - 4u);
        else
            snprintf(expected, sizeof expected, "S%u", id - 20u);
        assert(lv_src_tile_name(id, label) && !strcmp(label, expected));
    }
}

int main(void)
{
    tile_names();
    native_rows();
    virtual_rows();
    defaults_and_locks();
    rejected_inputs();
    frozen_rows();
    all_frozen_rows();
    stale_takes();
    grain_sources(1);
    grain_sources(2);
#if SB_PROJECT_RESIDENCY
    all_saved_rows();
#endif
    return 0;
}
