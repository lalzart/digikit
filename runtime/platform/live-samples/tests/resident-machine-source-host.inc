/* Connect the production SRC picker to the project frame producer. Native
 * parameter setters and token lookup are modeled, playback is checked on
 * the wire, and no DSP or OLED is needed. */
#include "../src/cf/selector-bank.h"
#include "dk_fw_machine.h"

enum { HOST_ACTIVE = 71, HOST_PROJECT_ID = 42 };
static unsigned choice_calls, choice_failure, change_during_set;

static int32_t host_set_kit(uint32_t active, int32_t track, int32_t type, int32_t a, int32_t b)
{
    assert(!masked && active == HOST_ACTIVE && a == 1 && b == 1);
    ++choice_calls;
    if (choice_failure)
        return 0;
    if (change_during_set)
        sb_bind(native_kit, track, 1);
    sound_at(native_kit, track)[0xd6] = type;
    return 123;
}

#define dk_fw_project_singleton() HOST_PROJECT_ID
#define dk_fw_project_active_kit(p) ((p) == HOST_PROJECT_ID ? HOST_ACTIVE : 0)
#define dk_fw_machine_set_kit host_set_kit
#include "../src/cf/machine-choice.c"
#undef dk_fw_machine_set_kit
#undef dk_fw_project_active_kit
#undef dk_fw_project_singleton

static uint32_t saved_token(uint32_t row)
{
    assert(row < SB_RESIDENT_TAKES);
    return 1000u + row;
}

static unsigned machine_frame(unsigned t, unsigned machine, unsigned slot)
{
    uint16_t frame[0x401] = {0};
    uint32_t packet[6] = {0};
    frame[0x4a + t] = (uint16_t)machine;
    frame[0x70 + 0x30 * t] = (uint16_t)slot;
    sb_frame(0x802, frame, packet);
    assert(frame[0x4a + t] == machine);
    return frame[0x70 + 0x30 * t];
}

static void check_source(struct lv_src_context *c, unsigned id, const char *tile)
{
    unsigned t = c->track, m = c->machine;
    struct lv_src_picker picker;
    struct lv_src_choice selected;
    assert(lv_src_open(&picker, c));
    if (!picker.in_buffers)
        assert(lv_src_bank(&picker, -1));
    /* F16 follows all four live buffers, including on WERP and STRETCH. */
    unsigned first = LV_BUFFERS;
    assert(lv_src_count(&picker) == first + 1 + SB_RESIDENT_TAKES);
    assert(picker.bindings[first] == LV_SRC_PUBLIC);
    unsigned rank = id <= LV_BUFFERS ? id - 1 : first + id - LV_SRC_PUBLIC;
    assert(lv_src_rows(&picker, (int)rank - picker.row));
    assert(lv_src_confirm(&picker, c, &selected));
    assert(!selected.slot && selected.binding == id);
    assert(selected.token == (id <= LV_BUFFERS      ? 0
                              : id == LV_SRC_PUBLIC ? 91
                                                    : saved_token(id - LV_SRC_PUBLIC - 1)));

    /* Model stock restoring the native default to OFF, then use the
     * same checked binding as stock.c. Never publish a private slot. */
    sounds[0][t][0x40] = 0;
    sb_bind(native_kit, t, id - 1);
    c->revision = sb_binding_revision(native_kit, t, 0);
    c->current = selected;
    assert(c->revision && sb_src_binding(t) == id);
    assert(sb_track_binding(t) == (id <= LV_SRC_PUBLIC ? id : 0));
    char name[5], label[LV_SRC_LABEL];
    assert(lv_src_tile_name(sb_src_binding(t), name) && !strcmp(name, tile));
    assert(lv_src_open(&picker, c) && picker.in_buffers && picker.row == rank);
    assert(lv_src_label(&picker, rank, 1, label) && strchr(label, '*'));
    if (id == 1)
        assert(!strcmp(label, "BUF 1 READY *"));
    if (id == 4)
        assert(!strcmp(label, "BUF 4 EMPTY *"));
    lv_src_cancel(&picker);
    assert(lv_src_play_binding(c, 0, 0) == id && !lv_src_play_binding(c, 0, 1));
    assert(machine_frame(t, m, 0) == 0x400u + id);
    for (unsigned slot = 1; slot < 1024; ++slot) {
        assert(!lv_src_play_binding(c, slot, 0));
        assert(machine_frame(t, m, slot) == slot);
    }
    /* Sound locks and a temporarily nonzero kit default must also win.
     * Returning to the ordinary trigger must reveal the original source. */
    assert(!machine_frame(t, 0, 0));
    sounds[0][t][0x40] = 777;
    assert(!sb_src_binding(t) && !machine_frame(t, m, 0));
    sounds[0][t][0x40] = 0;
    sound_at(native_kit, t)[0xd6] = 0;
    assert(!sb_src_binding(t) && !machine_frame(t, m, 0));
    sound_at(native_kit, t)[0xd6] = (uint8_t)m;
    assert(sb_src_binding(t) == id && machine_frame(t, m, 0) == 0x400u + id);

    /* Unlike a sound lock, a confirmed choice changes the route's renderer.
     * No file, trim or reference count changes. An open picker goes stale. */
    unsigned calls = choice_calls, revision = c->revision;
    unsigned trim = sb_kit.trim[t >> 2], snaps_before = snaps;
    uint16_t pins[LV_SNAPSHOTS], saved[SB_RESIDENT_TAKES];
    memcpy(pins, routes.pin_refs, sizeof pins);
    memcpy(saved, routes.resident_refs, sizeof saved);
    choice_failure = 1;
    assert(sb_choose_machine(HOST_ACTIVE, t, 0, 1, 1) == 0);
    choice_failure = 0;
    assert(revision == sb_binding_revision(native_kit, t, 0));
    assert(sb_choose_machine(HOST_ACTIVE, t, 0, 1, 1) == 123);
    assert(!sb_unbind_default(native_kit, t, 0, revision));
    assert(sb_src_binding(t) == id && machine_frame(t, 0, 0) == 0x400u + id);
    assert(!machine_frame(t, m, 0) && machine_frame(t, 0, 912) == 912);
    assert(sb_choose_machine(HOST_ACTIVE, t, m, 1, 1) == 123);
    assert(sb_src_binding(t) == id && machine_frame(t, m, 0) == 0x400u + id);
    assert(choice_calls == calls + 3 && sb_kit.machine[t] == m);
    assert(trim == sb_kit.trim[t >> 2] && snaps_before == snaps);
    assert(!memcmp(pins, routes.pin_refs, sizeof pins));
    assert(!memcmp(saved, routes.resident_refs, sizeof saved));
    c->revision = sb_binding_revision(native_kit, t, 0);
}

static void machine_source(unsigned machine, unsigned t, unsigned code)
{
    assert(sb_sample_code(machine) == code);
    select_pattern(0);
    sound_at(KIT, t)[0xd6] = sound_at(KIT + 127 * STEP, t)[0xd6] = (uint8_t)machine;
    sounds[0][t][0x40] = 7;
    ids[127][t] = 1;
    for (unsigned i = 0; i < SB_RESIDENT_TAKES; ++i)
        live_state.resident[i] = (uint16_t)(i + 1);
    live_state.live[0] = 1;
    assert(publish_from_current());
    struct lv_src_context c = {.kit = native_kit,
                               .epoch = live_state.epoch,
                               .track = t,
                               .machine = (uint8_t)machine,
                               .current = {.slot = 7},
                               .resident_token = saved_token};
    c.frozen[15] = 91;
    struct lv_src_picker picker;
    assert(!lv_src_open(&picker, &c)); /* Held-step edit stays native. */
    c.eligible = 1;
    check_source(&c, 1, "BUF1");
    check_source(&c, 4, "BUF4");
    check_source(&c, LV_SRC_PUBLIC, "F16");
    assert(sb_pin_busy(15));
    check_source(&c, LV_SRC_PUBLIC + 1, "S1");
    assert(!sb_pin_busy(15));
    check_source(&c, LV_SRC_ROWS, "S128");

    /* A machine change during browsing cancels the pending YES. */
    struct lv_src_choice replacement;
    assert(lv_src_open(&picker, &c) && lv_src_rows(&picker, -1));
    c.machine = 0;
    assert(!lv_src_confirm(&picker, &c, &replacement));
    select_pattern(127);
    assert(machine_frame(t, machine, 0) == 0x415 && sb_src_binding(t) == LV_SRC_PUBLIC + 1);
    select_pattern(0);
    assert(machine_frame(t, machine, 0) == 0x400 + LV_SRC_ROWS);
    assert(sb_unbind_default(native_kit, t, 0, c.revision));
    assert(!sb_src_binding(t) && !machine_frame(t, machine, 0));

    /* A slot that already plays a regular sample, an unsupported machine,
     * or a competing edit inside the native setter must never be captured. */
    sb_bind(native_kit, t, 0);
    sounds[0][t][0x40] = 7;
    assert(sb_choose_machine(HOST_ACTIVE, t, 0, 1, 1) == 123);
    sounds[0][t][0x40] = 0;
    assert(!sb_src_binding(t) && !machine_frame(t, 0, 0));
    sb_bind(native_kit, t, 0);
    assert(sb_choose_machine(HOST_ACTIVE, t, 5, 1, 1) == 123);
    assert(!sb_src_binding(t) && !machine_frame(t, 5, 0));
    assert(sb_choose_machine(HOST_ACTIVE, t, machine, 1, 1) == 123);
    assert(!sb_src_binding(t) && !machine_frame(t, machine, 0));
    sb_bind(native_kit, t, 0);
    change_during_set = 1;
    assert(sb_choose_machine(HOST_ACTIVE, t, 0, 1, 1) == 123);
    assert(!sb_src_binding(t) && !machine_frame(t, 0, 0));
    assert(routes.row[0].source[t] == 2 && routes.row[0].machine[t] == machine);
}
