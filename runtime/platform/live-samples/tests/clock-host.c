/* Drive the production observer with the same fields the OS 1.17 ISR supplies. */
#include <assert.h>
#include <stdint.h>
#include "../src/cf/port.h"

static uintptr_t active_pattern;
static uint16_t native_step;
static uint32_t tick, playing;
#undef LV_ACTIVE_PATTERN
#undef LV_SEQUENCER_STEP
#undef LV_SAMPLE_TICK
#define LV_ACTIVE_PATTERN (&active_pattern)
#define LV_SEQUENCER_STEP (&native_step)
#define LV_SAMPLE_TICK (&tick)
#include "../src/cf/clock.c"

uint32_t lv_fw_playing(void) { return playing; }
uint32_t dkrt_irq_mask(void) { return 0; }
void dkrt_irq_restore(uint32_t mask) { assert(!mask); }

static struct lv_clock_sample observe(uint16_t raw)
{
    struct lv_clock_sample edge;
    native_step = raw;
    ++tick;
    live_clock_observe();
    lv_clock_sample(&edge);
    return edge;
}

int main(void)
{
    static uint16_t pattern[0x1db74 / 2 + 4], other[0x1db74 / 2 + 4];
    uint16_t *length = &pattern[0x1db74 / 2];
    uint8_t *master = (uint8_t *)length;
    assert(!lv_pattern_steps());
    active_pattern = (uintptr_t)pattern;
    master[6] = 2;
    for (uint16_t n = 1; n <= DK_LIVE_MAX_STEPS; ++n) {
        playing = 0;
        *length = n;
        assert(lv_pattern_steps() == n && !observe(0).valid);
        playing = 1;
        struct lv_clock_sample initial = observe(0);
        assert(initial.valid && initial.length == n && initial.step == n);
        assert(lv_clock_available() == (n == 16));
        uint32_t bars = lv_clock_serial();
        for (uint16_t i = 1; i <= n + 1; ++i) {
            uint16_t raw = n == 1 ? i : i % n;
            struct lv_clock_sample edge = observe(raw);
            assert(edge.valid && edge.epoch == initial.epoch && edge.serial == initial.serial + i);
            assert(edge.step == (n == 1 || !raw ? n : raw));
            assert(!edge.age && observe(raw).serial == edge.serial);
        }
        assert(lv_clock_serial() == bars + (n == 16));
    }
    *length = 1;
    struct lv_clock_sample edge = observe(65535);
    assert(edge.valid && edge.step == 1);
    assert(observe(0).serial == edge.serial + 1);

    *length = 64;
    edge = observe(3);
    *length = 31;
    assert(observe(3).epoch != edge.epoch);
    edge = observe(4);
    assert(observe(19).epoch != edge.epoch);
    edge = observe(20);
    assert(!observe(31).valid && live_clock.epoch != edge.epoch);

    edge = observe(3);
    master[5] = 1;
    assert(!lv_pattern_steps() && !observe(3).valid && live_clock.epoch != edge.epoch);
    master[5] = 0;
    master[6] = 1;
    assert(!lv_pattern_steps() && !observe(3).valid);
    master[6] = 2;
    edge = observe(3);
    playing = 0;
    assert(lv_pattern_steps() == 31 && !observe(3).valid && live_clock.epoch != edge.epoch);
    playing = 1;
    edge = observe(3);
    other[0x1db74 / 2] = *length;
    ((uint8_t *)&other[0x1db74 / 2])[6] = 2;
    active_pattern = (uintptr_t)other;
    assert(observe(3).epoch != edge.epoch);
    active_pattern = (uintptr_t)pattern;
    *length = DK_LIVE_MAX_STEPS + 1;
    assert(!lv_pattern_steps() && !observe(3).valid);
    *length = 0;
    assert(!lv_pattern_steps() && !observe(0).valid);
}
