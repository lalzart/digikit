/* Exercise the real frame producer against all kits of an in-RAM project.
 * Nothing should consult transport, storage or the project UI on a frame. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define SB_PROJECT_RESIDENCY 1
#include "../src/cf/arena.h"
#include "../src/cf/pin.h"
#include "../src/cf/port.h"
#include "../src/cf/project-owner.h"
#include "../src/cf/sb-machine.h"
#include "../src/cf/main-capture.h"

enum { KIT = 0x10000, STEP = 0x5574, PATTERN = 0x1db8c, T16 = 0x70 + 15 * 0x30 };
static _Alignas(uint32_t) uint8_t project[0x1c + PATTERN * SB_PROJECT_PATTERNS];
static uint16_t sounds[SB_PROJECT_PATTERNS][16][0x450 / 2];
static uint32_t native_kit = KIT, masked, observations, interrupt, closed;
static uintptr_t native_pattern;
static uint16_t mirror[17 + 71 * 16];
static uint32_t snaps, pending_pin, writer_blocked, sound_lookups;
struct lv_state live_state;
volatile uint8_t sb_project_slot_byte = 2;

static void untouched(void)
{
    uint16_t frame[0x401] = {0};
    uint32_t packet[6] = {0};
    assert(!sb_frame(0x802u, frame, packet));
    for (unsigned i = 0; i < 0x401; ++i)
        assert(!frame[i]);
}

static uint8_t *sound_at(uint32_t k, unsigned t)
{
    unsigned p = (k - KIT) / STEP;
    assert(p < SB_PROJECT_PATTERNS && k == KIT + p * STEP && t < 16);
    ++sound_lookups;
    if (interrupt && k != KIT && t == 15) {
        interrupt = 0;
        untouched(); /* The first row is complete but must still be hidden. */
    }
    return (uint8_t *)sounds[p][t];
}

void sb_project_observe(struct sb_project_view *out)
{
    assert(!masked);
    ++observations;
    out->cursor = ((sb_project_slot_byte + 1u) << 8) | ((native_kit - KIT) / STEP + 1u);
    memcpy(&out->stamp, project + 8, sizeof out->stamp);
    memcpy(out->name, project + 12, sizeof out->name);
}

#undef LV_ACTIVE_PATTERN
#undef LV_ACTIVE_KIT
#undef LV_SAMPLE_TICK
#undef LV_MIRROR
#define LV_ACTIVE_PATTERN (&native_pattern)
#define LV_ACTIVE_KIT (&native_kit)
#define LV_SAMPLE_TICK (&masked)
#define LV_MIRROR mirror
#define sb_sound sound_at
#define sb_pin_invalidate() assert(0)
#define sb_pin_frame(packet) pending_pin
#define lv_fw_set_glide_word(t, s, code)                                                           \
    do {                                                                                           \
        assert(masked && t < 16 && !(s) && (code) == 28);                                          \
        ++snaps;                                                                                   \
    } while (0)
#define lv_fw_playing() (assert(0), 0u)
#define lv_fw_tempo() (assert(0), 0u)
#define lv_clock_serial() (assert(0), 0u)
static struct lv_clock_sample probe_clock;
static int clock_allowed;
#define lv_clock_sample(c) (assert(clock_allowed), *(c) = probe_clock)
#define lv_step_due(op, c) (assert(0), 0)
#define lv_validate_take(a) (assert(0), -1)
#define lv_capture_trig_length(c, f) (assert(0), 0)
#define ex_grab(a, bytes) (assert(0), -1)
#include "../src/cf/main-capture.c"

int sb_persist_editable(uint32_t kit)
{
    assert(!masked);
    return !writer_blocked && sb_routes_editable(kit);
}

uint32_t dkrt_irq_mask(void)
{
    assert(!masked);
    if (closed)
        sb_routes_clear();
    return masked = 1;
}

void dkrt_irq_restore(uint32_t mask)
{
    assert(masked && mask);
    masked = 0;
}

static uint16_t ids[SB_PROJECT_PATTERNS][16];
static unsigned setters, switch_on_lookup;

uint32_t lv_fw_project_singleton(void)
{
    assert(!masked);
    return 1;
}
uint32_t lv_fw_sample_parameter(uint32_t project_id, uint32_t code, uint32_t t)
{
    assert(!masked && project_id == 1 && t < 16 && code == sb_sample_code(sound_at(native_kit, t)[0xd6]));
    if (switch_on_lookup)
        ++live_state.epoch;
    return t + 1;
}
uint32_t lv_fw_parameter_set(uint32_t object, uint32_t code, uint32_t value, int32_t step,
                             uint32_t notify, uint32_t lock, uint32_t redraw)
{
    assert(!masked && object && object <= 16 && step == -1 && !value && notify && !lock && redraw);
    uint8_t *sound = sound_at(native_kit, object - 1);
    assert(code == sb_sample_code(sound[0xd6]));
    ++setters;
    *(uint16_t *)(sound + 0x80) = 0;
    return 0;
}

static void select_pattern(unsigned p)
{
    native_kit = KIT + p * STEP;
    native_pattern = (uintptr_t)(project + 0x1c + p * PATTERN);
}

static int publish_from_current(void)
{
    struct sb_project_view owner;
    sb_project_observe(&owner);
    return sb_routes_publish(live_state.epoch, KIT, (uintptr_t)(project + 0x1c), ids, &owner);
}

static uint16_t source16(void)
{
    uint16_t frame[0x401] = {0};
    uint32_t packet[6] = {0};
    sb_frame(0x802, frame, packet);
    return frame[T16];
}

static void recall(void)
{
    /* T9 had a sample at Save Project As. Freeze committed its link later. */
    ids[0][8] = 2;
    ids[0][9] = 3;
    ids[0][10] = 4;
    ids[0][11] = 5;
    ids[127][15] = 1;
    for (unsigned t = 7; t < 12; ++t)
        sounds[0][t][0x40] = t + 1;
    sound_at(KIT, 11)[0xd6] = 6;
    sounds[127][15][0x40] = 81;
    sb_routes_snapshot(23, KIT);
    sb_routes_recall(23, KIT);
    assert(!setters);
    sounds[0][9][0x40] = 22; /* New choice while restoring. */
    sound_at(KIT, 10)[0xd6] = 3; /* Machine changed. */
    assert(publish_from_current());
    sb_routes_recall(22, KIT);
    assert(!setters);
    sb_routes_recall(23, KIT);
    assert(setters == 1 && snaps == 1 && !sounds[0][8][0x40] && sb_src_binding(8) == 22);
    assert(sounds[0][7][0x40] == 8 && sounds[0][9][0x40] == 22);
    assert(sounds[0][10][0x40] == 11 && sounds[0][11][0x40] == 12);
    uint16_t frame[0x401] = {0};
    uint32_t packet[6] = {0};
    unsigned t9 = 0x70 + 8 * 0x30;
    frame[t9] = 9; /* Even a lock equal to the old default must win. */
    sb_frame(0x802, frame, packet);
    assert(frame[t9] == 9);
    frame[t9] = 0;
    sb_frame(0x802, frame, packet);
    assert(frame[t9] == 0x416);
    sounds[0][8][0x40] = 9;
    select_pattern(127);
    mirror[17 + 15 * 71 + 28] = 42;
    sb_routes_recall(23, native_kit);
    assert(setters == 2 && snaps == 1 && !sounds[127][15][0x40]);
    select_pattern(0);
    sb_routes_recall(23, KIT);
    assert(setters == 2 && sounds[0][8][0x40] == 9);
    assert(sb_unbind_default(KIT, 8, 9, sb_binding_revision(KIT, 8, 9)));
    sb_routes_reset();
    sb_routes_snapshot(23, KIT);
    assert(publish_from_current());
    switch_on_lookup = 1;
    sb_routes_recall(23, KIT);
    assert(live_state.epoch == 24 && setters == 2 && sounds[0][8][0x40] == 9);
}

/* Exercise both kinds of native lookahead, including jumps across banks. */
static void all_patterns(int emit)
{
    for (unsigned p = 0; p < 128; ++p)
        for (unsigned t = 0; t < 16; ++t)
            ids[p][t] = 1 + (16 * p + t) % SB_RESIDENT_TAKES;
    select_pattern(127);
    assert(publish_from_current());
    uint32_t observed = observations;
    assert(source16() == 0x414 + ids[127][15] && sb_route_probe[0] == 128);
    unsigned last = 127;
    for (unsigned i = 0; i < 128; ++i) {
        unsigned p = (i * 37 + 36) % 128;
        if (i & 1u)
            native_kit = KIT + p * STEP;
        else
            native_pattern = (uintptr_t)(project + 0x1c + p * PATTERN);
        /* At most the outgoing and incoming sounds plus the T16 probe.
         * A coherent kit needs only its own sounds, at any capacity. */
        sound_lookups = 0;
        assert(!sb_routes_editable(native_kit) && source16() == 0x414 + ids[last][15]);
        assert(sound_lookups <= 2 * 16 + 1);
        select_pattern(p);
        assert(sb_routes_editable(native_kit));
        uint16_t frame[0x401] = {0};
        uint32_t packet[6] = {0};
        sound_lookups = 0;
        sb_frame(0x802, frame, packet);
        assert(sound_lookups <= 16 + 1);
        for (unsigned t = 0; t < 16; ++t) {
            assert(frame[0x70 + t * 0x30] == 0x414 + ids[p][t]);
            assert(sb_kit.source[t] == 20u + ids[p][t]);
        }
        if (emit) {
            /* Emit the entire 0x802-byte frame in ColdFire word order.
             * The rig reads the native signed SAMP halfwords from it. */
            printf("%02x", p);
            for (unsigned j = 0; j < 0x401; ++j)
                printf("%04x", (unsigned)frame[j]);
            putchar('\n');
        }
        assert(sb_route_probe[0] == p + 1 && !sb_route_probe[5] && !sb_route_probe[6]);
        last = p;
    }
    assert(last == 127 && observed == observations && sb_route_probe[7] == 0);
    assert(sb_route_probe[3] == 2 && sb_route_probe[4] == 2);
    select_pattern(0);
    native_pattern += PATTERN;
    untouched(); /* H16 cannot be inherited by an A01/A02 split. */
    select_pattern(0);
    assert(source16());
    native_kit += 128u * STEP;
    untouched(); /* Same low bits as A01, outside the table. */
    select_pattern(0);
    assert(source16());
    native_pattern += 128u * PATTERN;
    untouched();
}

/* Force a failed publication, then remove two aliases of the
 * highest resident one at a time. A hidden default still owns its route. */
static void aliases(void)
{
    const unsigned last = SB_RESIDENT_TAKES - 1u;
    ids[0][0] = ids[127][15] = last + 1u;
    ids[127][14] = last + 2u;
    assert(!publish_from_current() && sb_routes_resident_busy(last));
    ids[127][14] = 0;
    assert(publish_from_current() && sb_routes_resident_busy(last));
    assert(!sb_routes_resident_busy(0) && sb_routes_resident_busy(last + 1u));
    sb_bind(native_kit, 0, 0);
    assert(sb_track_binding(0) == 1 && sb_routes_resident_busy(last));
    select_pattern(127);
    assert(source16() == 0x414 + SB_RESIDENT_TAKES && !sb_track_binding(15));
    sounds[127][15][0x40] = 3;
    assert(!source16() && sb_routes_resident_busy(last));
    uint32_t revision = sb_binding_revision(native_kit, 15, 3);
    assert(revision && sb_unbind_default(native_kit, 15, 3, revision));
    assert(!sb_routes_resident_busy(last));
    assert(!sb_unbind_default(native_kit, 15, 3, revision) && !sb_routes_resident_busy(last));
    ++live_state.epoch;
    assert(sb_routes_resident_busy(last));
    sb_routes_clear();
    sb_routes_reset();
    assert(sb_routes_resident_busy(last));
    /* A single saved file may own every track. Cross each byte boundary
     * before the final edit so a truncated count cannot authorize reuse. */
    sounds[127][15][0x40] = 0;
    for (unsigned p = 0; p < SB_PROJECT_PATTERNS; ++p)
        for (unsigned t = 0; t < 16; ++t)
            ids[p][t] = last + 1u;
    assert(publish_from_current());
    for (unsigned p = 0; p < SB_PROJECT_PATTERNS; ++p) {
        select_pattern(p);
        for (unsigned t = 0; t < 16; ++t) {
            assert(sb_routes_resident_busy(last));
            sb_bind(native_kit, t, 0);
        }
    }
    assert(!sb_routes_resident_busy(last));
}

static void reload(void)
{
    select_pattern(127);
    assert(publish_from_current());
    sb_bind(native_kit, 15, LV_BUFFERS);
    sb_bind(native_kit, 15, LV_BUFFERS);
    assert(sb_pin_busy(0) && source16() == 0x405);
    select_pattern(0);
    sb_bind(native_kit, 15, LV_BUFFERS);
    sb_bind(native_kit, 15, 0);
    assert(sb_pin_busy(0) && source16() == 0x401);
    assert(sb_routes_bound(KIT + 127 * STEP, 15) == 5);
    select_pattern(127);
    sb_bind(native_kit, 15, LV_BUFFERS + 1);
    assert(!sb_pin_busy(0) && sb_pin_busy(1) && source16() == 0x406);
    uint32_t revision = sb_binding_revision(native_kit, 15, 0);
    sb_routes_clear();
    sb_routes_clear();
    untouched();
    assert(sb_pin_busy(1) && !sb_routes_bound(native_kit, 15) && !publish_from_current());
    ++live_state.epoch;
    sb_routes_reset();
    sb_routes_reset();
    assert(!sb_pin_busy(1) && !sb_track_binding(15));
    untouched();
    ids[127][15] = 7;
    assert(publish_from_current() && source16() == 0x41b);
    assert(revision && !sb_unbind_default(native_kit, 15, 0, revision));
    select_pattern(0);
    assert(!source16() && !sb_track_binding(15));
}

#ifdef SB_TEST_MACHINE_SOURCE
#include "resident-machine-source-host.inc"
#endif

static void panel_feedback(void)
{
    dk_live_meter meter = {0};
    struct lv_operation *op = &live_state.operation;
    sb.epoch = op->epoch = live_state.epoch = meter.pattern.context.epoch = 7;
    sb.token = 23;
    op->id = 35;
    op->kind = LV_CAPTURE;
    op->target = 1;
    op->capture.clock_epoch = 6;
    op->capture.settings.start = DK_LIVE_START_STEP;
    op->cue.arm_serial = UINT32_MAX - 1;
    op->cue.distance = 5;
    live_state.phase = LV_ARMED;
    clock_allowed = 1;
    probe_clock = (struct lv_clock_sample){.valid = 1, .epoch = 6, .serial = 1, .step = 16, .length = 16};
    sb_capture_meter(&meter);
    assert(meter.operation == 35 && meter.remaining_steps == 2 && !meter.total);
    probe_clock.serial = 3;
    sb_capture_meter(&meter);
    assert(!meter.remaining_steps);
    op->capture.settings.start = DK_LIVE_START_BAR;
    sb_capture_meter(&meter);
    assert(meter.remaining_steps == 1);
    ++probe_clock.epoch;
    sb_capture_meter(&meter);
    assert(!meter.remaining_steps);
    --probe_clock.epoch;
    probe_clock.valid = 0;
    sb_capture_meter(&meter);
    assert(!meter.remaining_steps);
    clock_allowed = 0;
    live_state.phase = LV_RECORDING;
    sb.ack_token = sb.token;
    sb.ack_epoch = sb.epoch;
    sb.ack_target = op->target;
    sb.frames = 96000;
    sb.ack_frames = 48000;
    sb_capture_meter(&meter);
    assert(meter.recorded == 48000 && meter.total == 96000 && !meter.remaining_steps);
    --sb.ack_token;
    sb_capture_meter(&meter);
    assert(!meter.total && !meter.recorded);
    ++meter.pattern.context.epoch;
    sb_capture_meter(&meter);
    assert(!meter.operation);
    sound_at(KIT, 2)[0xd6] = 5;
    sound_at(KIT, 8)[0xd6] = 6;
    sound_at(KIT, 15)[0xd6] = 4;
    assert(sb_destinations() == 0xfefbu);
    sb_closed = 1;
    assert(!sb_destinations());
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "meter")) {
        panel_feedback();
        return 0;
    }
    uint32_t *header = (uint32_t *)(project + 8);
    header[0] = 35;
    live_state.epoch = 23;
    for (unsigned i = 0; i < SB_RESIDENT_TAKES; ++i)
        live_state.resident[i] = i + 1u;
    native_pattern = (uintptr_t)(project + 0x1c);
    /* Exercise all four words of a real full-width project name. */
    memcpy(header + 1, "ABCDEFGHIJKLMNOP", 16);
    if (argc == 2 && !strcmp(argv[1], "missing")) {
        ids[0][1] = ids[1][1] = 2;
        ids[0][15] = 3;
        live_state.resident[1] = 0;
        sounds[0][1][0x40] = 9;
        sb_routes_snapshot(23, KIT);
        assert(publish_from_current());
        sb_routes_recall(23, KIT);
        assert(!setters && sounds[0][1][0x40] == 9);
        assert(!routes.resident_refs[1] && routes.resident_refs[2] == 1);
        live_state.resident[1] = 7;
        assert(!sb_src_binding(1) && source16() == 0x417);
        select_pattern(1);
        assert(!sb_src_binding(1));
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "recall")) {
        recall();
        return 0;
    }
#ifdef SB_TEST_MACHINE_SOURCE
    if (argc == 2 && !strcmp(argv[1], "grid")) {
        machine_source(4, 1, 0xf1);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "repitch")) {
        machine_source(3, 2, 0xe8);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "werp")) {
        machine_source(1, 3, 0xd6);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "stretch")) {
        machine_source(2, 4, 0xdf);
        return 0;
    }
#endif
    if (argc == 2 && (!strcmp(argv[1], "all") || !strcmp(argv[1], "wire"))) {
        all_patterns(!strcmp(argv[1], "wire"));
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "aliases")) {
        aliases();
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "reload")) {
        reload();
        return 0;
    }
    assert(argc == 1 || (argc == 2 && !strcmp(argv[1], "pair")));
    for (unsigned t = 0; t < 16; ++t)
        ids[0][t] = t + 1;
    ids[1][0] = SB_RESIDENT_TAKES;
    ids[1][15] = SB_RESIDENT_TAKES + 1;
    *(uint8_t *)(native_pattern + 0x480 + 15 * 0x6a5) = 127;
    *(uint8_t *)(native_pattern + PATTERN + 0x480 + 15 * 0x6a5) = 101;
    struct sb_project_view owner;
    sb_project_observe(&owner);
    assert(!sb_routes_publish(22, native_kit, native_pattern, ids, &owner));
    assert(!sb_routes_publish(23, native_kit, native_pattern, ids, &owner));
    untouched();
    assert(!sb_routes_editable(native_kit));
    sb_bind(native_kit, 15, 0);
    assert(!snaps && !sb_track_binding(15));
    ids[1][15] = 17;
    /* Even with coherent pointers the live owner may no longer be the
     * project that authenticated these files before the I/O completed. */
    ++owner.stamp;
    assert(!sb_routes_publish(23, native_kit, native_pattern, ids, &owner));
    --owner.stamp;
    ++owner.name[3];
    assert(!sb_routes_publish(23, native_kit, native_pattern, ids, &owner));
    --owner.name[3];
    ++owner.cursor;
    assert(!sb_routes_publish(23, native_kit, native_pattern, ids, &owner));
    --owner.cursor;
    untouched();
    interrupt = 1;
    assert(sb_routes_publish(23, native_kit, native_pattern, ids, &owner));
    assert(!interrupt && !masked && !sb_route_probe[2]);
    assert(!sb_routes_publish(23, native_kit, native_pattern, ids, &owner));
    memset(ids, 0, sizeof ids); /* Scrubbing task scratch cannot alter either map. */
    uint32_t observed = observations;
    uint16_t frame[0x401] = {0};
    uint32_t packet[6] = {0};
    assert(!sb_frame(0x801, frame, packet) && !sb_route_probe[2]);
    for (unsigned i = 0; i < 500; ++i) {
        unsigned p = i & 1u;
        native_kit = KIT + p * STEP;
        native_pattern = (uintptr_t)(project + 0x1c + p * PATTERN);
        memset(frame, 0, sizeof frame);
        assert(sb_frame(0x802, frame, packet) == 0x53460000u);
        assert(packet[4] == ((p ? 9u : 161u) << 24));
        assert(frame[0x70] == (p ? 0x414 + SB_RESIDENT_TAKES : 0x415));
        for (unsigned t = 1; t < 15; ++t)
            assert(frame[0x70 + t * 0x30] == (p ? 0 : 0x415 + t));
        assert(frame[T16] == (p ? 0x425 : 0x424));
        assert(sb_route_probe[0] == p + 1 && sb_route_probe[1] == frame[T16]);
        assert(sb_route_probe[2] == i + 1 && sb_route_probe[3 + p] == i / 2 + 1);
    }
    assert(sb_routes_editable(native_kit) && !sb_track_binding(15));
    assert(sb_binding_revision(native_kit, 15, 0) && !sb_pin_busy(0));
    /* A sample lock, native default, sound lock or machine edit wins. */
    for (unsigned i = 0; i < 4; ++i) {
        memset(frame, 0, sizeof frame);
        frame[T16] = i == 0 ? 1023 : 0;
        sounds[1][15][0x40] = i == 1 ? 5 : 0;
        frame[0x4a + 15] = i == 2 ? 4 : 0;
        sound_at(native_kit, 15)[0xd6] = i == 3 ? 1 : 0;
        sb_frame(0x802, frame, packet);
        assert(frame[T16] == (i == 0 ? 1023 : 0) && !sb_route_probe[1]);
        assert(sb_route_probe[5] == frame[T16] && sb_route_probe[6] == sounds[1][15][0x40]);
    }
    sound_at(native_kit, 15)[0xd6] = 0;
    /* The native pattern and kit may change on different audio frames.
     * Keep the outgoing kit until both pointers agree. */
    for (unsigned i = 0; i < 2; ++i) {
        native_kit = i ? KIT + STEP : KIT;
        native_pattern = (uintptr_t)(project + 0x1c + (i ? 0 : PATTERN));
        assert(!sb_routes_editable(native_kit));
        sb_bind(native_kit, 15, 0);
        assert(!snaps && !sb_track_binding(15));
        memset(frame, 0, sizeof frame);
        sb_frame(0x802, frame, packet);
        assert(frame[T16] == 0x425 && sb_route_probe[0] == 2 && sb_route_probe[2] == 500);
        sounds[0][15][0x40] = sounds[1][15][0x40] = 6;
        memset(frame, 0, sizeof frame);
        sb_frame(0x802, frame, packet);
        assert(!frame[T16]);
        sounds[0][15][0x40] = sounds[1][15][0x40] = 0;
    }
    native_kit = KIT;
    ++native_pattern;
    untouched(); /* Unknown pattern never inherits the last row. */
    --native_pattern;
    ++sb_project_slot_byte;
    untouched();
    --sb_project_slot_byte;
    for (unsigned i = 0; i < 5; ++i) {
        ++header[i];
        untouched();
        --header[i];
    }
    ++live_state.epoch;
    untouched();
    --live_state.epoch;
    sb_closed = 1;
    untouched();
    sb_closed = 0;
    assert(sb_route_probe[7] == 9 && observations == observed);
    /* The native editor left "ABLE" beyond the new shorter name.
     * Ignore that suffix, while still rejecting a visible change. */
    memcpy(routes.owner.name, "IMAGINARY\0\0\0\0\0\0", 16);
    memcpy(header + 1, "IMAGINARY\0ABLE\0", 16);
    assert(sb_routes_editable(native_kit));
    ++project[12 + 8];
    assert(!sb_routes_editable(native_kit));
    memcpy(header + 1, "ABCDEFGHIJKLMNOP", 16);
    memcpy(routes.owner.name, header + 1, 16);
    /* Kit 1: replace two residents with BUF 1 and a new F1. Both
     * survive leaving and returning, and neither spills into kit 2. */
    assert(sb_routes_editable(native_kit));
    sb_bind(native_kit, 15, 0);
    sb_bind(native_kit, 8, LV_BUFFERS);
    assert(snaps == 2 && sb_track_binding(15) == 1 && sb_track_binding(8) == 5);
    assert(sb_pin_busy(0) && !sb_pin_busy(1));
    memset(frame, 0, sizeof frame);
    pending_pin = 0x53440013;
    assert(sb_frame(0x802, frame, packet) == 0x53460000 && !packet[5]);
    assert(frame[T16] == 0x401 && frame[0x70 + 8 * 0x30] == 0x405);
    assert(sb_kit.source[15] == 1 && sb_kit.source[8] == 5 && sb_kit.kit == KIT);
    memset(frame, 0, sizeof frame);
    assert(sb_frame(0x802, frame, packet) == pending_pin);
    pending_pin = 0;
    uint32_t revision = sb_binding_revision(KIT, 8, 0);
    assert(revision);
    sb_leave_kit(KIT, 23);
    native_kit += STEP;
    native_pattern += PATTERN;
    assert(sb_pin_busy(0) && !sb_track_binding(15) && !sb_track_binding(8));
    assert(!sb_unbind_default(KIT, 8, 0, revision));
    assert(sb_routes_bound(KIT, 8) == 5 && sb_routes_bound(KIT, 15) == 1);
    /* The writer and SRC can inspect saved sources. Session-only panel
     * references above must still never expose private DSP indices. */
    assert(sb_routes_bound(native_kit, 15) == 20 + 17 && sb_src_binding(15) == 20 + 17);
    assert(!sb_routes_bound(KIT + STEP * 2, 8));
    sounds[0][8][0x40] = 51;
    assert(!sb_routes_bound(KIT, 8));
    sounds[0][8][0x40] = 0;
    sound_at(KIT, 8)[0xd6] = 4;
    assert(!sb_routes_bound(KIT, 8));
    sound_at(KIT, 8)[0xd6] = 0;
    ++header[0];
    assert(!sb_routes_bound(KIT, 8));
    --header[0];
    /* An active capture must continue on trim update. The DSP sees the
     * exact capture identity, not a new recorder start or a dropped block. */
    sb.token = sb.ack_token = 18;
    sb.epoch = 23;
    sb.sent = 1;
    sb.ack_state = 2;
    memset(frame, 0, sizeof frame);
    assert(sb_frame(0x802, frame, packet) == (0x53460000u | 18));
    assert(packet[4] == (9u << 24) && packet[5] == 23);
    assert(frame[T16] == 0x425 && !frame[0x70 + 8 * 0x30]);
    sb.decision = SB_STOP;
    assert(sb_frame(0x802, frame, packet) == (SB_STOP | 18));
    sb.decision = SB_DROP;
    assert(sb_frame(0x802, frame, packet) == (SB_DROP | 18));
    sb.token = 0;
    /* Native YES removes only kit 2's restored private route. */
    sounds[1][15][0x40] = 22;
    uint32_t on_second = sb_binding_revision(native_kit, 15, 22);
    writer_blocked = 1;
    assert(on_second && !sb_unbind_default(native_kit, 15, 22, on_second));
    assert(sb_binding_revision(native_kit, 15, 22) == on_second);
    writer_blocked = 0;
    assert(sb_unbind_default(native_kit, 15, 22, on_second));
    sounds[1][15][0x40] = 0;
    memset(frame, 0, sizeof frame);
    sb_frame(0x802, frame, packet);
    assert(!frame[T16] && !packet[4]);
    native_kit -= STEP;
    native_pattern -= PATTERN;
    memset(frame, 0, sizeof frame);
    sb_frame(0x802, frame, packet);
    assert(frame[T16] == 0x401 && frame[0x70 + 8 * 0x30] == 0x405);
    assert(sb_track_binding(15) == 1 && sb_track_binding(8) == 5);
    assert(!sb_unbind_default(KIT, 8, 0, revision));
    /* A provisional sample selection never authorizes release. */
    sounds[0][8][0x40] = 13;
    assert(!sb_track_binding(8) && sb_pin_busy(0));
    memset(frame, 0, sizeof frame);
    frame[T16] = 7;
    sb_frame(0x802, frame, packet);
    assert(frame[T16] == 7 && !frame[0x70 + 8 * 0x30]);
    revision = sb_binding_revision(KIT, 8, 13);
    assert(revision && sb_unbind_default(KIT, 8, 13, revision));
    assert(!sb_pin_busy(0));
    sounds[0][8][0x40] = 0;
    memset(frame, 0, sizeof frame);
    sb_frame(0x802, frame, packet);
    assert(!frame[0x70 + 8 * 0x30]);
    /* The highest resident and highest volatile IDs stay disjoint. */
    native_kit += STEP;
    native_pattern += PATTERN;
    memset(frame, 0, sizeof frame);
    sb_frame(0x802, frame, packet);
    assert(!frame[T16]);
    sb_bind(native_kit, 15, LV_BUFFERS + LV_SNAPSHOTS - 1);
    memset(frame, 0, sizeof frame);
    sb_frame(0x802, frame, packet);
    assert(frame[T16] == 0x414 && sb_pin_busy(LV_SNAPSHOTS - 1));
    native_kit -= STEP;
    native_pattern -= PATTERN;
    sb_routes_clear();
    assert(!sb_routes_editable(KIT) && !sb_track_binding(15));
    assert(!sb_routes_bound(KIT, 15) && !sb_routes_bound(KIT + STEP, 15));
    untouched();
    assert(!sb_routes_publish(23, native_kit, native_pattern, ids, &owner));
    sb_routes_reset(); /* Race project close against publication. */
    closed = 1;
    ids[0][0] = 1;
    assert(!sb_routes_publish(23, native_kit, native_pattern, ids, &owner));
    untouched();
    return 0;
}
