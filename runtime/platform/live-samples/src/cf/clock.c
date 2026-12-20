/* Read-only observer at the stock OS 1.17 sequencer ISR tail. */
#include "live.h"
#include "port.h"

struct lv_clock_state {
    volatile uint32_t serial, epoch, valid;
    volatile uintptr_t pattern;
    volatile uint32_t raw_step, wrapped, tick, edge_serial, edge_tick;
    volatile uint32_t length;
};
struct lv_clock_state live_clock;

static uint32_t pattern_steps(uintptr_t pattern)
{
    if (!pattern)
        return 0;
    const volatile uint8_t *master = (const volatile uint8_t *)(pattern + 0x1db74u);
    uint32_t length = *(const volatile uint16_t *)master;
    return !master[5] && master[6] == 2 && length <= DK_LIVE_MAX_STEPS ? length : 0;
}

uint32_t lv_pattern_steps(void)
{
    return pattern_steps(*LV_ACTIVE_PATTERN);
}

int32_t lv_clock_available(void)
{
    /* BAR receipts retain their original 16-step timing contract. */
    return live_clock.valid && live_clock.length == 16;
}
uint32_t lv_clock_serial(void)
{
    return live_clock.serial;
}
uint32_t lv_clock_epoch(void)
{
    return live_clock.epoch;
}

extern uint32_t dkrt_irq_mask(void);
extern void dkrt_irq_restore(uint32_t);

void lv_clock_sample(struct lv_clock_sample *out)
{
    uint32_t mask = dkrt_irq_mask();
    out->valid = live_clock.valid;
    out->epoch = live_clock.epoch;
    out->serial = live_clock.edge_serial;
    out->length = live_clock.length;
    /* Native zero denotes the last panel step. A one-step pattern always plays step 1. */
    out->step = out->length == 1 || !live_clock.raw_step ? out->length : live_clock.raw_step;
    out->age = *LV_SAMPLE_TICK - live_clock.edge_tick;
    dkrt_irq_restore(mask);
}

void live_clock_observe(void)
{
    struct lv_clock_state *clock = &live_clock;
    uintptr_t pattern = *LV_ACTIVE_PATTERN;
    uint32_t length = lv_fw_playing() == 1 ? pattern_steps(pattern) : 0;
    uint32_t raw = *LV_SEQUENCER_STEP;
    if (!length || (length > 1 && raw >= length)) {
        if (clock->valid)
            ++clock->epoch;
        clock->valid = 0;
        return;
    }
    /* The native 16-bit counter wraps at the pattern length, except length 1,
       where stock lets it increment freely. */
    uint32_t next = (uint16_t)(clock->raw_step + 1u);
    if (length > 1 && next == length)
        next = 0;
    if (!clock->valid || pattern != clock->pattern || length != clock->length ||
        (raw != clock->raw_step && raw != next)) {
        ++clock->epoch;
        clock->pattern = pattern;
        clock->length = length;
        clock->raw_step = raw;
        clock->wrapped = 0;
        clock->edge_tick = *LV_SAMPLE_TICK;
        clock->valid = 1;
        return;
    }
    if (raw == clock->raw_step)
        return;
    clock->raw_step = raw;
    ++clock->edge_serial;
    clock->edge_tick = *LV_SAMPLE_TICK;
    if (length != 16)
        return;
    if (!raw)
        clock->wrapped = 1;
    if (raw == 1 && clock->wrapped) {
        clock->wrapped = 0;
        if (clock->serial == 0xfffffffeu) {
            clock->valid = 0;
            return;
        }
        clock->tick = *LV_SAMPLE_TICK;
        __asm__ volatile("" ::: "memory");
        ++clock->serial;
    }
}
