/* Drive the C reference and the production receiver over synthetic DMA.
 * The native SHARC emitter is checked separately against the linked image. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/cf/readback.c"
#include "../src/cf/readback-pin.h"

static uint32_t state[41], req[16], slots[10];
static uint32_t a[DK_REPLY_SIZE / 4], bpage[DK_REPLY_SIZE / 4], wire[DK_REPLY_SIZE / 4];
static uint8_t window[24576];
static uint32_t _sb_pins[8 * LV_SNAPSHOTS], _sb_cue_ack, _ex_wait[10], _ex_live[32], _sb_state[10], voices[4];
#define _lv_reply_a a[0]
#define _lv_reply_b bpage[0]
#define DSP_STATE ((uintptr_t)state)
#define LP0_REQUEST ((uintptr_t)req)
#define SLOTS ((uintptr_t)slots)
#define WINDOW ((uintptr_t)window)
#define RB_VOICE(i) voices[i]
#include "../src/dsp/readback-reference.c"

struct lv_state live_state;
void sb_restore_reply(uint32_t serial, uint32_t identity) { (void)serial; (void)identity; }
void sb_pin_reply(uint32_t epoch, uint32_t identity) { (void)epoch; (void)identity; }
static uint32_t heard;
void sb_cue_done(uint32_t ack) { heard = ack; }
static uint32_t wakes, calls, scheduled, seen[5];
static struct lv_take take = {
    .slot=1, .epoch=3, .block_start=1024, .extent=8192, .frames=1536, .stereo=1,
};
uint32_t dkrt_irq_mask(void) { return 0; }
void dkrt_irq_restore(uint32_t sr) { assert(!sr); }
void lv_export_wake(void) { ++wakes; }
void lv_preview_wake(void) { assert(0); }
void sb_receive(const volatile uint32_t *p)
{
    for (int i = 0; i < 5; ++i) seen[i] = p[i];
    ++calls;
}
/* Feed unmodified pages from the production sender to the reference DSP. */
enum { TEST_PIN = LV_SNAPSHOTS - 1 };
int32_t lv_fw_sample_page(uint32_t key, const void *page, uint32_t mode)
{
    assert(key == RB_MAGIC && mode == 1);
    memcpy(req, page, sizeof(req));
    readback_latch();
    return 0;
}

static uint32_t *frame(void)
{
    uint32_t *bank = (++scheduled & 1) ? a : bpage;
    readback_emit((uintptr_t)bank);
    const uint8_t *raw = (const uint8_t *)bank;
    uint8_t bytes[4];
    for (unsigned i = 0; i < DK_REPLY_SIZE / 4; i++) {
        for (unsigned j = 0; j < 4; j++) bytes[j] = raw[(4*i+j)^1u];
        wire[i] = word(bytes);
    }
    return wire + DK_REPLY_RECORDER / 4;
}
static void deliver(void)
{
    lv_reply_snapshot(wire);
    memset(wire, 0xad, sizeof(wire)); /* DMA can overwrite after snapshot. */
    /* Real ColdFire RAM holds the u32 snapshot in big-endian byte order. */
    if (completed_tail) {
        for (unsigned j = 0; j < sizeof(reply_tail)/4; ++j) {
            uint32_t x = reply_tail[j];
            uint8_t *d = (uint8_t *)&reply_tail[j];
            for (unsigned i = 0; i < 4; i++) d[i] = (uint8_t)(x >> (24u-8u*i));
        }
    }
    lv_reply_consume();
}
static void no_dma(void)
{
    lv_reply_snapshot(0);
    lv_reply_consume();
}
static void filled(unsigned at, unsigned n, const uint8_t *dst, unsigned l, unsigned r)
{
    for (unsigned i = 0; i < n; ++i) {
        unsigned pos = at + i;
        unsigned offset = ((pos & 2) ? r : l) + 2*(pos / 4) + ((pos & 1) ^ 1);
        assert(dst[i] == window[offset]);
    }
}
static void start(void)
{
    assert(!lv_readback_claim(RB_EXPORT));
    assert(!lv_readback_open(&take, lv_readback_token()));
}
static void finish(void)
{
    assert(!lv_readback_close());
    for (int n=0; n<2 && live_readback.phase==RB_CLOSING; ++n) { frame(); deliver(); }
    assert(live_readback.phase==RB_CLOSED);
    lv_readback_release(RB_EXPORT);
    assert(!live_readback.owner);
}

static void wait_reply(void)
{
    for (unsigned i = 0; i < 70 && live_readback.phase == RB_PENDING; ++i) {
        frame();
        deliver();
    }
}

static void frozen_reference(void)
{
    /* Early finish. Use an allocation larger than the final PCM needs
     * and a different base offset from the legacy sample-slot fixture. */
    enum { LEFT = 8192 + 32, RIGHT = LEFT + 8192 };
    struct lv_take *t = &live_state.takes[3];
    *t = (struct lv_take){.state = LV_READY, .token = 45, .epoch = 3, .origin = 2,
                          .frames = 1535, .bytes = 1535 * 4 + 80, .stereo = 1,
                          .block_start = 9216, .extent = 16384, .export_leases = 1};
    live_state.epoch = _sb_state[1] = t->epoch;
    live_state.live[2] = 4;
    live_state.snapshots_issued = TEST_PIN + 1;
    live_state.snapshots[TEST_PIN] = (struct lv_snapshot){4, 2};
    uint32_t *pin = _sb_pins + TEST_PIN * 8;
    pin[0] = (uint32_t)WINDOW + LEFT;
    pin[1] = (uint32_t)WINDOW + RIGHT;
    pin[2] = t->frames;
    pin[3] = 48000;
    pin[4] = 1;
    pin[5] = LEFT;
    pin[6] = RIGHT;
    pin[7] = t->token;
    memset(slots, 0, sizeof(slots));
    assert(!lv_readback_claim(RB_EXPORT));
    assert(lv_readback_open(t, lv_readback_token()) == DK_LIVE_E_FORMAT);
    assert(lv_readback_open_pin(t, lv_readback_token(), TEST_PIN, t->token + 1u) == DK_LIVE_E_STALE);
    assert(lv_readback_open_pin(t, lv_readback_token(), LV_SNAPSHOTS, t->token) == DK_LIVE_E_STALE);
    assert(!lv_readback_open_pin(t, lv_readback_token(), TEST_PIN, t->token));

    /* Read across the file header split and both partial and full chunks.
     * Re-recording the live buffer must not switch a running frozen read. */
    uint8_t dst[6140];
    assert(!lv_readback_read(0, dst, 448));
    wait_reply();
    assert(live_readback.phase == RB_READY);
    live_state.live[2] = 9;
    memset(_ex_live, 0xb5, sizeof(_ex_live));
    assert(!lv_readback_read(448, dst + 448, 4096));
    wait_reply();
    assert(live_readback.phase == RB_READY);
    assert(!lv_readback_read(4544, dst + 4544, sizeof(dst) - 4544));
    wait_reply();
    assert(live_readback.phase == RB_READY);
    filled(0, sizeof(dst), dst, LEFT, RIGHT);

    /* An old project, an unpublished pin and a dropped lease are rejected
     * before admission. Invalid wire descriptors must never replace the
     * previously latched DSP request. */
    ++live_state.epoch;
    assert(lv_readback_read(0, dst, 4) == DK_LIVE_E_STALE);
    --live_state.epoch;
    live_state.snapshots[TEST_PIN].generation = 0;
    assert(lv_readback_read(0, dst, 4) == DK_LIVE_E_STALE);
    live_state.snapshots[TEST_PIN].generation = 4;
    --t->export_leases;
    assert(lv_readback_read(0, dst, 4) == DK_LIVE_E_STALE);
    ++t->export_leases;
    ++t->token;
    assert(lv_readback_read(0, dst, 4) == DK_LIVE_E_STALE);
    --t->token;
    assert(live_readback.phase == RB_READY);
    uint32_t rev = state[0];
    const uint32_t corrupt[][2] = {
        {1, 1u}, {2, t->epoch + 1u}, {5, 1u}, {6, 0xfffffc00u}, {7, 0xffffe000u},
        {8, 4096u}, {10, 0u}, {11, 4545u}, {14, 0u}, {14, (LV_SNAPSHOTS << 16) | t->token}, {14, req[14] + 1u},
    };
    for (unsigned i = 0; i < sizeof(corrupt) / sizeof(corrupt[0]); ++i) {
        uint32_t k = corrupt[i][0], original = req[k];
        req[4] = ++next_serial;
        req[13] = ~req[4];
        req[k] = corrupt[i][1];
        readback_latch();
        assert(state[0] == rev);
        req[k] = original;
    }
    /* Break the DSP identity, plane geometry or project after a good
     * packet. The CPU must fail the chunk without another PCM byte. */
    uint32_t *bad[] = {pin, pin + 1, pin + 2, pin + 5, pin + 6, pin + 7, &_sb_state[1]};
    for (unsigned k = 0; k < sizeof(bad) / sizeof(bad[0]); ++k) {
        if (k) {
            assert(!lv_readback_claim(RB_EXPORT));
            assert(!lv_readback_open_pin(t, lv_readback_token(), TEST_PIN, t->token));
        }
        memset(dst, 0xac, sizeof(dst));
        assert(!lv_readback_read(1, dst, 251));
        for (unsigned j = 0; j < 2 && !live_readback.received; ++j) {
            frame();
            deliver();
        }
        assert(live_readback.received == RB_PAYLOAD);
        filled(1, RB_PAYLOAD, dst, LEFT, RIGHT);
        ++*bad[k];
        wait_reply();
        assert(live_readback.phase == RB_FAILED && live_readback.received == RB_PAYLOAD);
        for (unsigned j = RB_PAYLOAD; j < 251; ++j)
            assert(dst[j] == 0xac);
        --*bad[k];
        finish();
    }
    /* Cancel with a data frame still in flight. Until the matching CLOSE,
     * the lease and the page transport must remain exclusive. */
    assert(!lv_readback_claim(RB_EXPORT));
    assert(!lv_readback_open_pin(t, lv_readback_token(), TEST_PIN, t->token));
    assert(!lv_readback_read(0, dst, 4096));
    do { frame(); deliver(); } while (!live_readback.received);
    assert(live_readback.phase == RB_PENDING);
    assert(!lv_readback_close());
    lv_readback_release(RB_EXPORT);
    assert(live_readback.owner == RB_EXPORT);
    assert(lv_readback_claim(RB_PREVIEW) == DK_LIVE_E_READBACK_ACTIVE);
    for (int i = 0; i < 2 && live_readback.phase == RB_CLOSING; ++i) { frame(); deliver(); }
    assert(live_readback.phase == RB_CLOSED);
    lv_readback_release(RB_EXPORT);
    assert(!live_readback.owner);
}

int main(void)
{
    uint8_t dst[4096];
    slots[5]=32; slots[6]=4128; slots[7]=3072; slots[8]=48000;
    *(uint8_t *)&slots[9]=1;
    for (unsigned i=0; i<sizeof(window); ++i) window[i] = (uint8_t)(17*i+i/31u);
    for (unsigned j=0; j<8; ++j) _ex_wait[j]=j+1;
    for (unsigned j=0; j<5; ++j) _sb_state[j]=j+11;
    _sb_cue_ack = 0x80000039u;
    for (int n=0; n<16; ++n) { assert(frame()[0]==RB_CONTROL); deliver(); }
    assert(heard == _sb_cue_ack);
    assert(calls==16 && !memcmp(seen,_sb_state,sizeof(seen)) && !state[18]);
    start();
    next_serial=RB_CONTROL-1u; /* A serial can equal the old control marker. */
    assert(!lv_readback_read(33,dst,sizeof(dst)));
    assert(state[4]==RB_CONTROL);
    for (unsigned n=1; n<=55; ++n) {
        uint32_t *f = frame();
        if (n%8u==0) {
            assert(f[0]==RB_CONTROL && !f[21] && f[1]==_sb_cue_ack);
            assert(f[13]==_ex_wait[5] && f[18]==_sb_state[2]);
        } else assert(f[0]==RB_MAGIC && f[1]==RB_CONTROL);
        deliver();
        if(n==16) { _ex_wait[5]=88; _sb_state[2]=3; }
    }
    assert(calls==22 && live_state.probe[37]==88 && seen[2]==3);
    assert(live_readback.phase==RB_READY && wakes==1 && live_readback.age==55);
    filled(33, sizeof(dst), dst, 32, 4128);
    assert(!lv_readback_close());
    assert(frame()[0]==RB_CONTROL); deliver(); /* Slot 56 belongs to control. */
    assert(live_readback.phase==RB_CLOSING);
    uint32_t cached[9];
    uint32_t *f=frame();
    assert(f[0]==RB_MAGIC && f[7]==2);
    memcpy(cached,f,sizeof(cached));
    no_dma(); /* Deliberately miss the standalone CLOSE. */
    for (unsigned i=0; i<512; ++i) {
        f=frame();
        assert(f[0]==RB_CONTROL && !memcmp(cached,f+21,sizeof(cached)));
        if (!i) f[22]--; /* A previous serial must never release this owner. */
        deliver();
        assert(live_readback.phase==(i?RB_CLOSED:RB_CLOSING));
        assert(seen[2]==_sb_state[2] && live_state.probe[37]==_ex_wait[5]);
        _sb_state[2]++; _ex_wait[5]++;
    }
    assert(calls==535 && wakes==2);
    lv_readback_release(RB_EXPORT);
    start();
    for (unsigned n=0; n<128; ++n) {
        assert(!lv_readback_read(n,dst,1));
        unsigned before=calls;
        do { f=frame(); if (f[0]==RB_CONTROL) assert(!f[21]); deliver(); }
        while (live_readback.phase==RB_PENDING && live_readback.age<3);
        assert(live_readback.phase==RB_READY && live_readback.age<=2 && calls-before<=1);
        filled(n, 1, dst, 32, 4128);
    }
    assert(calls==553);
    finish();
    start();
    /* A bad data checksum and an invalid cached close both fail closed. */
    assert(!lv_readback_read(0,dst,4));
    do { f=frame(); if (f[0]==RB_MAGIC) f[8]^=1; deliver(); }
    while (live_readback.phase==RB_PENDING);
    assert(live_readback.phase==RB_FAILED);
    assert(!lv_readback_close());
    do { f=frame(); } while(f[0]==RB_CONTROL);
    f=frame(); assert(f[0]==RB_CONTROL && f[21]==RB_MAGIC);
    f[29]^=1; deliver();
    assert(live_readback.phase==RB_FAILED);
    lv_readback_release(RB_EXPORT);
    assert(live_readback.owner==RB_EXPORT);
    finish();
    start();
    state[31]=1; /* Existing suppressed-data fault must keep age advancing. */
    assert(!lv_readback_read(0,dst,4));
    unsigned before=calls;
    for (int n=0; n<512; ++n) { frame(); deliver(); }
    assert(live_readback.phase==RB_FAILED && calls-before==64);
    finish();
    state[31]=0;
    start();
    unsigned rev=state[0];
    take.slot=0;
    assert(lv_readback_read(0,dst,4)==DK_LIVE_E_FORMAT);
    assert(state[0]==rev && live_readback.phase==RB_IDLE);
    finish();
    frozen_reference();
    puts("Frozen pin reference: 6140 exact PCM bytes across live replacement, stale reads refused.");
    puts("4096 bytes in 55 ticks, 6 controls. Lost CLOSE recovered. 512 post-CLOSE controls.");
    puts("128 short reads. Bad checksums, stale serial, missing data, slot zero rejected.");
}
