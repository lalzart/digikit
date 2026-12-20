#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/cf/pin.h"
struct lv_state live_state;
static int masked;
static int closed, denied, in_use;
static unsigned released;
int sb_persist_releasable(uint32_t i, uint32_t token, int automatic)
{
    assert(!masked && i < LV_SNAPSHOTS && token && (automatic == 0 || automatic == 1));
    return !denied;
}
void sb_persist_released(uint32_t i, uint32_t token)
{
    assert(masked && i == 0 && token == 10);
    ++released;
}
int sb_pin_busy(uint32_t i) { assert(masked && i < LV_SNAPSHOTS); return in_use; }
uint32_t dkrt_irq_mask(void) { assert(!masked); masked = 1; return 0; }
void dkrt_irq_restore(uint32_t s) { assert(!s && masked); masked = 0; }
int sb_active(void) { return 0; }
int sb_available(void) { return !closed; }
int32_t lv_validate_take(const struct lv_take *a)
{
    return !masked || a->state != LV_READY || a->epoch != live_state.epoch;
}

static void publish(uint32_t i, uint32_t b)
{
    struct lv_take a = { .state = LV_READY, .origin = b, .token = 10 + i,
        .frames = 6000, .bytes = 24080, .epoch = 4, .block_start = 1024 + 24576*i,
        .extent = 24576, .stereo = 1 };
    live_state.takes[i] = a;
    live_state.live[b] = i+1;
}
int main(void)
{
    struct lv_state *s = &live_state;
    uint32_t packet[6];
    s->epoch = 4;
    s->next_operation = 1;
    assert(sb_pin_start(4) == DK_LIVE_E_ARGUMENT);
    assert(sb_pin_start(1) == DK_LIVE_E_EMPTY);
    publish(0,0);
    s->phase = LV_RECORDING;
    assert(sb_pin_start(0) == DK_LIVE_E_RECORDING);
    s->phase = LV_IDLE;
    s->takes[0].slot = 1;
    assert(sb_pin_start(0) == DK_LIVE_E_STALE);
    s->takes[0].slot = 0;
    s->takes[0].block_start++;
    assert(sb_pin_start(0) == DK_LIVE_E_STALE);
    for (uint32_t i = 0; i < LV_SNAPSHOTS; i++) {
        uint32_t b = (i+3)%4, id = (i << 24) | (b << 16) | (10+i);
        publish(i,b);
        assert(sb_pin_start(b) > 0);
        assert(s->phase == LV_COMMITTING && s->snapshots_issued == i+1);
        sb_pin_reply(4,id);
        assert(sb_pin_frame(packet) == 0x5344000a+i);
        assert(packet[1] == 4 && packet[2] == 32 + 24576*i && packet[3] == packet[2]+12288);
        assert(packet[4] == 6000 && packet[5] == ((i << 8) | b));
        sb_pin_reply(5,id);
        sb_pin_reply(4,id ^ 1u);
        sb_pin_reply(4,id ^ (1u << 16));
        sb_pin_reply(4,id ^ (1u << 24));
        assert(sb_pin_tick() && s->phase == LV_COMMITTING && !s->snapshots[i].generation);
        assert(sb_pin_start(b) == DK_LIVE_E_RECORDING);
        sb_pin_reply(4,id);
        assert(sb_pin_tick() && !sb_pin_tick());
        assert(!sb_pin_frame(packet));
        assert(s->phase == LV_IDLE && s->last == DK_LIVE_DONE && s->operation.complete);
        assert(s->snapshots[i].generation == i+1 && s->snapshots[i].origin == b);
        assert(sb_pin_start(b)>0 && s->snapshots_issued == i+1 && s->operation.snapshot.index == i);
        assert(!sb_pin_frame(packet));
    }
    publish(16,2);
    assert(sb_pin_start(2) == DK_LIVE_E_SNAPSHOTS);
    for (uint32_t i=0;i<LV_SNAPSHOTS;++i) assert(s->snapshots[i].generation == i+1);
    denied = 1;
    assert(sb_pin_release(0, 10, 1) == DK_LIVE_E_RESERVED);
    denied = 0;
    assert(sb_pin_release(0, 11, 0) == DK_LIVE_E_STALE);
    in_use = 1;
    assert(sb_pin_release(0, 10, 0) == DK_LIVE_E_RESERVED);
    in_use = 0;
    s->takes[0].preview_leases = 1;
    assert(sb_pin_release(0, 10, 0) == DK_LIVE_E_RESERVED);
    s->takes[0].preview_leases = 0;
    s->takes[0].exported = 1;
    assert(!sb_pin_release(0, 10, 0));
    assert(sb_pin_releasing() && sb_pin_held(0) && !s->snapshots[0].generation);
    assert(sb_pin_empty(0) == DK_LIVE_E_DRAINING);
    assert(sb_pin_release(1, 11, 0) == DK_LIVE_E_DRAINING);
    uint32_t ack = 0x4003000au;
    sb_pin_reply(4, ack);
    assert(sb_pin_frame(packet) == 0x5347000au && packet[5] == 3);
    sb_pin_reply(4, ack ^ 0x40000000u);
    sb_pin_reply(5, ack);
    sb_pin_reply(4, ack + 1u);
    assert(sb_pin_tick() && sb_pin_releasing() && !released && s->takes[0].exported);
    sb_pin_reply(4, ack);
    assert(sb_pin_tick() && !sb_pin_releasing() && released == 1 && !s->takes[0].exported);
    assert(!sb_pin_held(0) && sb_pin_empty(0) == DK_LIVE_E_EMPTY);
    assert(sb_pin_start(2) > 0 && sb_pin_frame(packet) == 0x5344001au);
    assert(packet[5] == 2);
    sb_pin_reply(4, ack);
    assert(sb_pin_tick() && !s->snapshots[0].generation);
    sb_pin_reply(4, 0x2001au);
    assert(sb_pin_tick() && s->snapshots[0].generation == 17 && s->snapshots_issued == 16);
    assert(!sb_pin_release(1, 11, 1));
    for (unsigned k = 0; k < 512; ++k) assert(sb_pin_frame(packet) == 0x5347000bu);
    assert(sb_pin_tick() && !sb_pin_releasing() && released == 1 && sb_pin_held(1));
    assert(sb_pin_empty(1) == DK_LIVE_E_LOAD);
    sb_pin_reply(4, 0x4100000bu);
    publish(31,2);
    assert(sb_pin_start(2) == DK_LIVE_E_SNAPSHOTS);
    assert(sb_pin_next() == LV_SNAPSHOTS);
    assert(!sb_pin_claim(1, 0));
    assert(!sb_pin_claim(LV_SNAPSHOTS, 0));
    /* An old ACK cannot make a quarantined hole eligible for restore. */
    sb_pin_invalidate();
    memset(s->snapshots, 0, sizeof(s->snapshots));
    s->snapshots_issued = 0;
    assert(sb_pin_start(2)>0);
    for (int i=0;i<512;++i) assert(sb_pin_frame(packet));
    assert(!sb_pin_frame(packet) && sb_pin_tick());
    assert(s->last == DK_LIVE_E_LOAD && !s->operation.complete && sb_pin_held(31));
    assert(!s->snapshots[0].generation && !sb_pin_held(7) && !sb_pin_held(32));
    sb_pin_reply(4, (2u<<16) | 41u);
    assert(!sb_pin_tick() && !s->snapshots[0].generation);
    publish(9,2);
    assert(sb_pin_start(2)>0 && sb_pin_frame(packet));
    s->takes[9].token++;
    sb_pin_reply(4,(1u<<24) | (2u<<16) | 19u);
    assert(sb_pin_tick() && sb_pin_held(9) && !s->snapshots[1].generation);
    publish(10,2);
    assert(sb_pin_start(2)>0 && sb_pin_frame(packet));
    closed=1;
    sb_pin_invalidate();
    sb_pin_reply(4,(2u<<24) | (2u<<16) | 20u);
    assert(!sb_pin_tick() && !sb_pin_frame(packet) && !s->snapshots[2].generation);
    assert(sb_pin_start(2) == DK_LIVE_E_CONTEXT && !masked);
    puts("PASS 16 unique pins, duplicates, malformed, busy, limit, stale echoes, timeout, late, changed, close");
}
