/* User-owned control layer. No firmware addresses or PCM ownership guesses. */
#include "live.h"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("no-jump-tables", "no-tree-switch-conversion",                                \
                     "no-tree-loop-distribute-patterns")
#endif

struct lv_state live_state;
uint8_t live_observer_stack[4096];

void lv_init(void)
{
    if (live_state.epoch)
        return;
    live_state.epoch = 1;
    live_state.next_operation = live_state.next_generation = 1;
}

int32_t lv_duration(uint32_t length, uint32_t tempo)
{
    if (length > 7 || tempo < 3600 || tempo > 36000)
        return DK_LIVE_E_ARGUMENT;
    /* Native tempo is BPM * 120; each native step is one sixteenth note. */
    uint64_t frames = ((uint64_t)(1u << length) * 86400000u + tempo - 1u) / tempo;
    if (frames > LV_MAX_FRAMES)
        return DK_LIVE_E_TOO_LONG;
    return (int32_t)frames;
}

uint16_t lv_capture_trig_length(const struct lv_capture_request *capture, uint32_t frames)
{
    /* OS 1.17 TRIG LEN: one step is index 14, with 16 indices per octave. */
    if (frames == capture->frames)
        return (14u + 16u * capture->settings.length) << 8;

    /* For an early finish, find the smallest stock gate whose rounded-up
       frame count covers the take at its recorded tempo. One sixteenth of
       a step takes 5,400,000 / native tempo frames. */
    uint32_t ticks = (uint64_t)(frames - 1u) * capture->tempo / 5400000u + 1u;
    uint32_t index = 0;
    while (ticks > 32u) {
        ticks = (ticks + 1u) / 2u;
        index += 16u;
    }
    if (ticks > 2u)
        index += ticks - 2u;
    return index << 8;
}

void lv_arm_step(struct lv_step_cue *cue, uint32_t step, const struct lv_clock_sample *clock)
{
    cue->step = step;
    cue->arm_serial = clock->serial;
    /* Arming on the target itself waits one complete pattern. */
    cue->distance = step > clock->step ? step - clock->step : clock->length - clock->step + step;
}

int32_t lv_step_due(const struct lv_operation *op, const struct lv_clock_sample *clock)
{
    if (!clock->valid || clock->epoch != op->capture.clock_epoch)
        return DK_LIVE_E_CLOCK;
    uint32_t elapsed = clock->serial - op->cue.arm_serial;
    if (elapsed < op->cue.distance)
        return 0;
    if (elapsed != op->cue.distance || clock->step != op->cue.step || clock->age > 96)
        return DK_LIVE_E_STEP_MISSED;
    return 1;
}

int32_t lv_prepare(uint32_t target, const struct lv_settings *settings, uint32_t tempo,
                   uint32_t playing)
{
    lv_init();
    struct lv_state *s = &live_state;
    if (target >= LV_BUFFERS || !settings || settings->source > 18 || settings->channel > 3 ||
        settings->length > 7 || settings->monitor > 1 || settings->start > DK_LIVE_START_KEY)
        return DK_LIVE_E_ARGUMENT;
    if (s->phase != LV_IDLE)
        return s->phase == LV_DRAINING ? DK_LIVE_E_DRAINING : DK_LIVE_E_RECORDING;
    if (settings->start == DK_LIVE_START_STEP && playing != 1)
        return DK_LIVE_E_STEP_STOPPED;
    int32_t frames = lv_duration(settings->length, tempo);
    if (frames < 0)
        return frames;
    uint32_t generation;
    for (generation = 0; generation < LV_GENERATIONS; ++generation)
        if (s->takes[generation].state == LV_UNUSED)
            break;
    if (generation == LV_GENERATIONS || s->next_generation >= 0xffffu ||
        s->next_operation >= 0x7ffffffeu || s->epoch >= 0x7ffffffeu)
        return DK_LIVE_E_IDENTITIES;
    struct lv_operation *op = &s->operation;
    /* The old context is reusable only after its actual worker completion. */
    volatile uint32_t *words = (volatile uint32_t *)op;
    for (uint32_t i = 0; i < sizeof(*op) / sizeof(uint32_t); ++i)
        words[i] = 0;
    op->id = s->next_operation++;
    op->kind = LV_CAPTURE;
    op->epoch = s->epoch;
    op->target = target;
    op->generation = generation;
    op->capture.tempo = tempo;
    op->capture.playing = playing;
    op->capture.frames = (uint32_t)frames;
    volatile uint32_t *latched = (volatile uint32_t *)&op->capture.settings;
    const uint32_t *preference = (const uint32_t *)settings;
    for (uint32_t i = 0; i < 5; ++i)
        latched[i] = preference[i];
    struct lv_take *take = &s->takes[generation];
    take->state = LV_STAGING;
    take->token = s->next_generation++;
    take->epoch = s->epoch;
    take->origin = target;
    s->phase = (settings->start == DK_LIVE_START_KEY ||
                (playing && settings->start != DK_LIVE_START_NOW)) ? LV_ARMED : LV_RECORDING;
    s->last = DK_LIVE_OK;
    return (int32_t)op->id;
}

void lv_invalidate(void)
{
    lv_init();
    struct lv_state *s = &live_state;
    if (s->epoch < 0x7ffffffeu)
        ++s->epoch;
    ++s->project_clears;
    s->operation.cancel = 1;
    if (s->phase != LV_IDLE)
        s->phase = LV_DRAINING;
    s->last = DK_LIVE_PROJECT_CHANGED;
    for (uint32_t i = 0; i < LV_BUFFERS; ++i)
        s->live[i] = 0;
    for (uint32_t i = 0; i < LV_SNAPSHOTS; ++i)
        s->snapshots[i].generation = 0;
    s->snapshots_issued = 0;
}

void lv_release_session(void)
{
    /* Only after stock whole-clear returned AND all admitted workers drained.
       Metadata clearing itself never authorizes freeing a physical block. */
    struct lv_state *s = &live_state;
    if (s->operation.job || s->operation.running)
        return;
    for (uint32_t i = 0; i < LV_GENERATIONS; ++i) {
        volatile uint32_t *p = (volatile uint32_t *)&s->takes[i];
        for (uint32_t j = 0; j < sizeof(s->takes[i]) / sizeof(uint32_t); ++j)
            p[j] = 0;
    }
    s->phase = LV_IDLE;
}
