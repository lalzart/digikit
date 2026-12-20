/* Exercise production MAIN capture, pinning and retirement on a shared
 * arena. No actual DSP, transport or storage runs. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static uintptr_t vector[2];
#define LV_ARENA_VECTOR vector
#include "../src/cf/arena.c"
#include "../src/cf/core.c"
#include "../src/cf/pin.c"
int32_t lv_validate_take(const struct lv_take *a)
{
    return a && a->state == LV_READY && a->epoch == live_state.epoch ? 0 : DK_LIVE_E_STALE;
}
static uint32_t tick = 1, native_kit;
#undef LV_ACTIVE_PATTERN
static uintptr_t pattern_base;
#define LV_ACTIVE_PATTERN (&pattern_base)
#undef LV_ACTIVE_KIT
#undef LV_SAMPLE_TICK
#define LV_ACTIVE_KIT (&native_kit)
#undef LV_MIRROR
static uint16_t mirror[17 + 16 * 71];
#define LV_MIRROR mirror
void lv_fw_set_glide_word(uint32_t track, uint32_t value, uint32_t index)
{
    (void)track;
    (void)value;
    (void)index;
    assert(0);
}
#define LV_SAMPLE_TICK (&tick)
/* The native route casts a 32-bit kit pointer. This test always sets kit=0. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wint-to-pointer-cast"
#include "../src/cf/main-capture.c"
#pragma GCC diagnostic pop

enum transition { NONE, SCANNING, COMMITTED };
static enum transition interrupt_at;
static uint32_t masked;
static unsigned failures;
uint32_t dkrt_irq_mask(void)
{
    assert(!masked);
    masked = 1;
    return 0;
}
static void clear_project(void)
{
    /* Relevant private operations of pool_quiesce before a stock reload. */
    sb_close();
    lv_invalidate();
    live_state.phase = LV_DRAINING;
}

void dkrt_irq_restore(uint32_t old)
{
    assert(masked && !old);
    masked = 0;
    if ((interrupt_at == SCANNING && ex_reserving) ||
        (interrupt_at == COMMITTED && !ex_reserving && ex_floor < EX_BYTES)) {
        interrupt_at = NONE;
        clear_project();
    }
}

static const uint32_t *native_key;
static void (*native_admitted)(void);
int32_t live_resource_resolve(const uint32_t *key, uint32_t *out)
{
    assert(native_key && key == native_key && !masked && ex_loading);
    *out = key[0];
    return 1;
}
int32_t live_resource_key(uint32_t id, uint32_t *out)
{
    assert(native_key && id == native_key[0] && !masked && ex_loading);
    memcpy(out, native_key, 4 * sizeof *out);
    return 0;
}
int32_t original_sample_loader(const uint32_t *key, uint32_t slot)
{
    assert(native_admitted && !masked && ex_loading && slot == 1);
    assert(!memcmp(key, native_key, 4 * sizeof *key));
    native_admitted();
    return 0;
}
static uint32_t retirement[6], released;
#if SB_PROJECT_RESIDENCY
static struct {
    int hold;
    void (*done)(uint8_t *, int32_t);
    uint8_t *ctx;
    int32_t result;
} deferred;
#endif
#if SB_PROJECT_RESIDENCY
int sb_persist_editable(uint32_t kit)
{
    (void)kit;
    assert(0 && "allocation tests cannot edit a project");
    return 0;
}
#endif

int sb_persist_releasable(uint32_t index, uint32_t token, int automatic)
{
    (void)automatic;
    assert(!masked && vector[0]);
    return !index && token;
}
void sb_persist_released(uint32_t index, uint32_t token)
{
    assert(!index && token > released);
    released = token;
}
int32_t lv_fw_sample_page(uint32_t command, const void *page, uint32_t mode)
{
    assert(!masked && vector[0] && command == 0x534b4433u && mode == 1);
    memcpy(retirement, page, sizeof(retirement));
    return 0;
}
int32_t dkrt_job_post(uintptr_t step, uintptr_t done, uint8_t *ctx)
{
    assert(!masked && vector[0]);
    int32_t result = ((int32_t (*)(uint8_t *))step)(ctx);
#if SB_PROJECT_RESIDENCY
    if (deferred.hold) {
        assert(!deferred.done);
        deferred.done = (void (*)(uint8_t *, int32_t))done;
        deferred.ctx = ctx;
        deferred.result = result;
        return 1;
    }
#endif
    ((void (*)(uint8_t *, int32_t))done)(ctx, result);
    return 1;
}
uint32_t lv_clock_serial(void)
{
    return 0;
}
void lv_clock_sample(struct lv_clock_sample *out)
{
    (void)out;
    assert(0);
}
static uint32_t tempo = 14400;
uint32_t lv_fw_tempo(void)
{
    return tempo;
}
static uint32_t playing;
uint32_t lv_fw_playing(void)
{
    return playing;
}

static void boot(void)
{
    assert(!masked && !ex_reserving && !ex_loading);
    memset(&live_state, 0, sizeof(live_state));
    memset(&sb, 0, sizeof(sb));
    memset(&sb_kit, 0, sizeof(sb_kit));
    memset(&cue, 0, sizeof(cue));
    sb_closed = 0;
    ex_floor = EX_BYTES;
#if SB_PROJECT_RESIDENCY
    memset(ex_order, 0, sizeof ex_order);
#endif
    lv_init();
}
static int32_t arm(enum transition where)
{
    const struct lv_settings settings = {0};
    assert(lv_prepare(0, &settings, 14400, 0) > 0);
    interrupt_at = where;
    return sb_arm(&live_state.operation);
}
static void check(int ok, const char *message)
{
    if (!ok) {
        ++failures;
        fprintf(stderr, "FAIL %s\n", message);
    }
}

static void race(enum transition when)
{
    boot();
    int32_t rc = arm(when);
    assert(interrupt_at == NONE && live_state.epoch == 2 && !masked && !ex_reserving);
    check(rc < 0 && !sb_active() && live_state.phase == LV_DRAINING &&
              live_state.last == DK_LIVE_PROJECT_CHANGED,
          when == SCANNING ? "project changed during search" : "project changed after allocation");
    if (when == SCANNING)
        check(ex_floor == EX_BYTES, "interrupted scan must leave RAM untouched");
    else
        check(!sb_available() && ex_floor < EX_BYTES, "late shutdown must retain the block");
}

/* The private allocation follows the selected channel count. A channel selector travels only
 * in command word 5 and must never be interpreted as a buffer index. */
static void channels(void)
{
    uint16_t frame[1025] = {0};
    uint32_t packet[6] = {0};
    for (uint32_t target = 0; target < LV_BUFFERS; ++target) {
        for (uint32_t c = 0; c < 4; ++c) {
            boot();
            struct lv_settings settings = {.channel = c, .length = 7};
            assert(lv_prepare(target, &settings, 14400, 0) > 0);
            settings.channel ^= 3; /* edits affect only the next command */
            assert(sb_arm(&live_state.operation) > 0);
            uint32_t token = sb.token;
            assert(token && sb_frame(0x802u, frame, packet) == (SB_RUN | token));
            uint32_t pcm = 768000u * (c ? 2u : 4u);
            uint32_t extent = (pcm + 96u + 8191u) & ~8191u;
            check(packet[5] == ((c << 8) | target) && packet[4] == 768000 &&
                      packet[3] - packet[2] == extent / 2u,
                  "channel, target and 128-step reservation stay independent");
            uint32_t reply[5] = {token, live_state.epoch, 3, packet[4], target ^ 1u};
            sb_receive(reply);
            check(!sb.ack_token, "wrong target cannot acknowledge channel selection");
            reply[4] = target;
            sb_receive(reply);
            sb_tick(0, 0);
            const struct lv_take *take = &live_state.takes[live_state.operation.generation];
            check(!sb_active() && live_state.live[target] && live_state.publications == 1 &&
                      take->stereo == (c == 0) && take->frames == 768000 && take->state == LV_READY &&
                      take->bytes == pcm + 80u && take->extent == extent,
                  "a completed take owns exactly the aligned mono or stereo allocation");
        }
    }
    boot();
    struct lv_settings key = {.channel = 3, .source = 16, .start = DK_LIVE_START_KEY, .length = 4};
    assert(lv_prepare(2, &key, 14400, 0) > 0 && live_state.phase == LV_ARMED);
    assert(sb_arm(&live_state.operation) > 0);
    for (int j = 0; j < 80; ++j) assert(!sb_frame(0x802u, frame, packet));
    live_state.operation.capture.key_pressed = 1;
    assert(sb_frame(0x802u, frame, packet) == (SB_RUN | sb.token));
    assert(packet[5] == (0x8000u | (16u << 10) | (3u << 8) | 2u));
    assert(live_state.phase == LV_RECORDING && packet[4] == 96000);
    boot();
    struct lv_settings ext = {.channel = 3, .source = 17, .start = DK_LIVE_START_NOW, .length = 4};
    assert(lv_prepare(3, &ext, 14400, 0) > 0);
    assert(sb_arm(&live_state.operation) > 0);
    assert(sb_frame(0x802u, frame, packet) == (SB_RUN | sb.token));
    assert(packet[5] == ((17u << 10) | (3u << 8) | 3u));
    boot();
    const struct lv_settings bad = {.channel = 4};
    check(lv_prepare(0, &bad, 14400, 0) == DK_LIVE_E_ARGUMENT && !sb_active(),
          "invalid channel rejected before reservation");
}

static void clean(void)
{
    uint16_t frame[1025] = {0};
    uint32_t packet[6] = {0};
    boot();
    for (unsigned i = 0; i < 4; ++i)
        sb_kit.trim[i] = 0x00112233u + i;
    sb_kit.refresh = 3;
    for (unsigned i = 0; i < 3; ++i) {
        assert(sb_frame(0x802u, frame, packet) == 0x53460000u);
        assert(!memcmp(packet + 1, sb_kit.trim, 16) && packet[5] == 0);
    }
    assert(!sb_frame(0x802u, frame, packet));
    assert(sb_cue_begin(0) == DK_LIVE_E_EMPTY);
    playing = 1;
    assert(sb_cue_begin(0) == DK_LIVE_E_CUE_PLAYING);
    playing = 0;
    live_state.takes[0] = (struct lv_take){.epoch = live_state.epoch,
                                           .state = LV_READY,
                                           .stereo = 1,
                                           .frames = 143,
                                           .bytes = 143 * 4 + 80,
                                           .block_start = 1024, .extent = 8192,
                                           .token = 71};
    live_state.live[2] = 1;
    live_state.snapshots[1].generation = 1;
    assert(!sb_cue_begin(2));
    assert(sb_cue_begin(5) == DK_LIVE_E_PREVIEW_ACTIVE);
    assert(sb_frame(0x802u, frame, packet) == (0x53450000u | 71));
    assert(packet[1] == live_state.epoch && packet[2] == 2 && packet[3] == 143 && packet[4] == 1);
    sb_cue_done(10);
    assert(cue.id == 1);
    sb_cue_done(1);
    assert(!cue.id && cue.result == DK_LIVE_DONE);
    assert(!sb_cue_begin(5));
    assert(sb_frame(0x802u, frame, packet) == (0x53450000u | 71));
    assert(packet[2] == 5 && packet[4] == 2);
    sb_cue_done(0x80000002u);
    assert(!cue.id && cue.result == DK_LIVE_E_STALE);
    assert(!sb_cue_begin(2));
    sb_cue_stop();
    assert(!sb_frame(0x802u, frame, packet));
    live_state.takes[0].bytes = 1;
    assert(sb_cue_begin(2) == DK_LIVE_E_STALE);
    live_state.takes[0].bytes = 143 * 4 + 80;
    assert(!sb_cue_begin(2));
    sb_close();
    assert(!cue.id && !sb_frame(0x802u, frame, packet));
}

static void capture_length(uint32_t target, uint32_t length)
{
    uint16_t frame[1025] = {0};
    uint32_t packet[6];
    const struct lv_settings settings = {.length = length};
    assert(lv_prepare(target, &settings, tempo, 0) > 0);
    assert(sb_arm(&live_state.operation) > 0);
    assert(sb_frame(0x802u, frame, packet) == (SB_RUN | sb.token) && packet[5] == target);
    uint32_t ack[5] = {sb.token, live_state.epoch, 3, packet[4], target};
    sb_receive(ack);
    sb_tick(0, 0);
    assert(!sb_active() && live_state.live[target] && live_state.last == DK_LIVE_DONE);
}

static void capture_into(uint32_t target)
{
    capture_length(target, 0);
}

static void capture(void)
{
    capture_into(0);
}

static void freeze(uint32_t index)
{
    uint32_t packet[6], gen = live_state.live[0];
    uint32_t token = live_state.takes[gen - 1].token;
    assert(sb_pin_start(0) > 0);
    assert(sb_pin_frame(packet) == (0x53440000u | token) && packet[5] == index << 8);
    sb_pin_reply(live_state.epoch, (index << 24) | token);
    assert(sb_pin_tick() && live_state.snapshots[index].generation == gen);
}

/* Leave room for exactly one replacement above 16 distinct frozen tracks
 * and 4 different live buffers. A subsequent request must fail cleanly
 * until the voice fence releases that exact block. */
static void full_kit(void)
{
    enum { extent = 3 * 8192, blocks = 21 };
    uint32_t stock[13] = {[4] = 1024, [5] = EX_BYTES - blocks * extent};
    boot();
    vector[0] = (uintptr_t)stock;
    vector[1] = vector[0] + sizeof(stock);
    struct lv_state *s = &live_state;
    for (unsigned t = 0; t < 16; ++t) {
        capture();
        freeze(t);
        sb_kit.source[t] = LV_BUFFERS + t + 1;
    }
    for (unsigned b = 0; b < 4; ++b)
        capture_into(b);
    assert(EX_Q[12] == 20 && s->snapshots_issued == 16);
    assert(sb_pin_start(0) == DK_LIVE_E_SNAPSHOTS);
    uint32_t old = s->live[3], old_start = s->takes[old - 1].block_start;
    capture_into(3);
    assert(s->live[3] != old && EX_Q[12] == blocks && ex_floor == stock[5]);
    uint32_t keep = s->live[0];
    assert(arm(NONE) == DK_LIVE_E_RAM);
    assert(s->phase == LV_IDLE && s->live[0] == keep && !sb_active());
    retire_tick();
    assert(retire_index == old);
    ++EX_Q[4];
    for (unsigned j = 0; j < 5; ++j)
        EX_Q[32 + j] = retirement[j];
    EX_Q[37] = retirement[0];
    retire_tick();
    assert(EX_Q[12] == 20 && s->takes[old - 1].state == LV_UNUSED);
    capture();
    assert(s->takes[s->live[0] - 1].block_start == old_start && EX_Q[13] == blocks * extent);
    for (unsigned t = 0; t < 16; ++t) {
        const struct lv_take *a = &s->takes[t];
        assert(s->snapshots[t].generation == t + 1 && a->state == LV_READY);
        assert(!a->slot && a->token == t + 1 && sb_pin_busy(t));
    }
    vector[0] = vector[1] = 0;
    puts("16 frozen tracks, 4 live BUFs, one replacement, safe refusal and retry");
}

/* Stock fills all but three one-step stereo recordings. A frozen F2 stays
 * assigned while F1 and BUF1 trade the remaining two blocks. */
static void churn(void)
{
    enum { extent = 3 * 8192, cycles = 128 };
    uint32_t stock[13] = {[4] = 1024, [5] = EX_BYTES - 3 * extent};
    boot();
    vector[0] = (uintptr_t)stock;
    vector[1] = vector[0] + sizeof(stock);
    struct lv_state *s = &live_state;
    capture();
    freeze(0);
    assert(sb_pin_release(0, s->takes[s->live[0] - 1].token, 1) == DK_LIVE_E_RESERVED);
    capture();
    freeze(1);
    sb_kit.source[8] = LV_BUFFERS + 2;
    uint32_t held = s->snapshots[1].generation;
    struct lv_take keep;
    memcpy(&keep, &s->takes[held - 1], sizeof(keep));
    capture();
    for (unsigned i = 0; i < cycles; ++i) {
        uint32_t gen = s->snapshots[0].generation;
        assert(gen && gen <= LV_GENERATIONS);
        struct lv_take *old = &s->takes[gen - 1];
        uint32_t token = old->token, block = old->block_start, packet[6];
        old->exported = 1;
        assert(s->snapshots_issued == 2 && EX_Q[13] == 3 * extent);
        assert(sb_pin_release(0, released, 1) < 0);
        sb_kit.source[15] = LV_BUFFERS + 1;
        assert(sb_pin_release(0, token, 1) < 0);
        sb_kit.source[15] = 0;
        assert(!sb_cue_begin(LV_BUFFERS));
        assert(sb_pin_release(0, token, 1) < 0);
        sb_cue_stop();
        old->export_leases = 1;
        assert(sb_pin_release(0, token, 1) < 0);
        old->export_leases = 0;
        assert(sb_pin_release(0, token, 1) == DK_LIVE_OK);
        assert(sb_pin_frame(packet) == (0x53470000u | token));
        assert(packet[2] == block - 1024u + 32u && packet[5] == 0);
        sb_pin_reply(s->epoch, token); /* A repeated freeze ACK cannot release F1. */
        assert(sb_pin_tick() && s->phase == LV_COMMITTING && released != token);
        retire_tick();
        assert(!retire_index);
        sb_pin_reply(s->epoch, 0x40000000u | token);
        assert(sb_pin_tick() && released == token && !s->snapshots[0].generation);
        assert(old->state == LV_READY && EX_Q[13] == 3 * extent);

        retire_tick();
        assert(retire_index == gen && retirement[2] == token);
        ++EX_Q[4];
        for (unsigned j = 0; j < 5; ++j)
            EX_Q[32 + j] = retirement[j];
        EX_Q[37] = retirement[0];
        --EX_Q[34]; /* A stale retirement must leave PCM reserved. */
        retire_tick();
        assert(retire_index == gen && EX_Q[13] == 3 * extent);
        /* An acknowledged F1 can be reused before its old PCM is quiet. */
        if (i % 2)
            freeze(0);
        ++EX_Q[34];
        retire_tick();
        assert(old->state == LV_UNUSED && EX_Q[13] == 2 * extent && EX_Q[10] == i + 1);
        if (!(i % 2))
            freeze(0);
        assert(s->snapshots[0].generation == s->live[0]);
        capture();
        struct lv_take *next = &s->takes[s->live[0] - 1];
        assert(!next->slot && next->block_start == block && next->token > token);
        assert(s->snapshots[1].generation == held &&
               !memcmp(&keep, &s->takes[held - 1], sizeof(keep)));
    }
    assert(EX_Q[14] == 3 * extent && ex_floor == stock[5]);
    printf("%u F1 replacements with F2 held, %u bytes peak\n", cycles, EX_Q[14]);
    vector[0] = vector[1] = 0;
}

#include "arena-pressure-host.inc"
#if SB_PROJECT_RESIDENCY
#include "arena-drain-host.inc"
#include "arena-unlink-host.inc"
#include "resident-transition-host.inc"
#endif

#if SB_PROJECT_CAPACITY
#include "capacity-host.inc"
#include "arena-spans-host.inc"
#endif
#ifdef SB_PROJECT_128_TAKES
#include "arena-lifetime-host.inc"
#endif

int main(int argc, char **argv)
{
#ifdef SB_PROJECT_128_TAKES
    if (argc == 2 && !strcmp(argv[1], "lifetime"))
        return lifetime_case();
#endif
#if SB_PROJECT_CAPACITY
    if (argc == 2 && !strcmp(argv[1], "spans"))
        return spans_case();
    if (argc == 2 && !strcmp(argv[1], "capacity"))
        return capacity_case();
#endif
#if SB_PROJECT_RESIDENCY
    if (argc == 2 && !strcmp(argv[1], "unlink"))
        return unlink_case();
    if (argc == 2 && !strcmp(argv[1], "transition"))
        return transition_case();
    if (argc == 2 && !strcmp(argv[1], "drain"))
        return drain_case();
#endif
    if (argc == 2)
        return pressure_case(argv[1]);
    clean();
    channels();
    race(SCANNING);
    race(COMMITTED);

    boot();
    clear_project();
    lv_release_session();
    check(sb_available() && arm(NONE) > 0, "empty project close permits later capture");
    uint16_t frame[1025] = {0};
    uint32_t packet[6] = {0};
    uint32_t token = sb.token;
    assert(token && sb_frame(0x802u, frame, packet) == (SB_RUN | token));
    uint32_t old_epoch = live_state.epoch;
    uint32_t reply[5] = {token, old_epoch, 3, 6000, 0};
    uint32_t retained = ex_floor;
    clear_project();
    check(!sb_available() && sb_active() && ex_floor == retained &&
              sb_frame(0x802u, frame, packet) == (SB_DROP | token),
          "project clear stops an issued capture");
    reply[1] = live_state.epoch;
    sb_receive(reply);
    sb_tick(0, 0);
    check(sb_active() && !live_state.live[0] && ex_floor == retained, "ignore wrong epoch");
    reply[1] = old_epoch;
    sb_receive(reply);
    sb_tick(0, 0);
    check(!sb_active() && !live_state.live[0] && !live_state.publications,
          "late completion cannot publish across projects");
    lv_release_session();
    check(!sb_available() && ex_floor == retained, "retain boundary until a DSP reset is proved");
    full_kit();
    churn();
    printf("Capture lifecycle, %u failures\n", failures);
    return failures != 0;
}
