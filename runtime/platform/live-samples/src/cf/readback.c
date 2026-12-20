#include "main-capture.h"
#include "pin.h"
/* CPU side of the existing audited Sketchbook DSP protocol. CPU/DSP exchange
 * only; committed PCM never comes from a host peek or retained CPU copy. */
#include "readback.h"
#include "readback-pin.h"
#include "restore-stream.h"
#include "port.h"
#include "../readback_protocol.h"
#include "../dsp/contract/dk_dt2_reply.inc"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("no-jump-tables", "no-tree-switch-conversion",                                \
                     "no-tree-loop-distribute-patterns")
#endif

struct lv_readback_request live_readback;
/* This snapshot spans only the recorder's slice of the completed reply. */
_Static_assert(DK_REPLY_RECORDER + RB_HEADER + RB_PAYLOAD == DK_REPLY_SIZE,
               "incorrect readback frame size");
_Static_assert(DK_REPLY_RECORDER % 4 == 0 && DK_REPLY_SIZE % 4 == 0,
               "unaligned readback extension");
_Static_assert(RB_CONTROL_BYTES == 21 * sizeof(uint32_t) &&
                   RB_CONTROL_BYTES + RB_HEADER == DK_REPLY_SIZE - DK_REPLY_RECORDER,
               "CLOSE replay must fill the unused control tail exactly");
static uint32_t reply_tail[(DK_REPLY_SIZE - DK_REPLY_RECORDER) / sizeof(uint32_t)];
static const uint8_t *completed_tail;
static uint32_t request_page[1024] __attribute__((aligned(16)));
static uint32_t next_serial, tokens_issued;
extern uint32_t dkrt_irq_mask(void);
extern void dkrt_irq_restore(uint32_t);

int32_t lv_readback_claim(uint32_t owner)
{
    uint32_t sr = dkrt_irq_mask();
    int32_t result = live_readback.owner ? DK_LIVE_E_READBACK_ACTIVE : 0;
    if (!result && tokens_issued == 0xffffu)
        result = DK_LIVE_E_IDENTITIES;
    if (!result) {
        live_readback.take = 0;
        live_readback.owner = owner;
        /* The frozen DSP protocol admits 0x7ffb0001..0x7ffbffff only.
           Both clients share this namespace, separately from resource IDs. */
        live_readback.token = 0x7ffb0000u + ++tokens_issued;
    }
    dkrt_irq_restore(sr);
    return result;
}
uint32_t lv_readback_token(void)
{
    return live_readback.token;
}
void lv_readback_release(uint32_t owner)
{
    uint32_t sr = dkrt_irq_mask();
    if (live_readback.owner == owner &&
        (live_readback.phase == RB_IDLE || live_readback.phase == RB_CLOSED))
        live_readback.owner = RB_NO_OWNER;
    dkrt_irq_restore(sr);
}
static void wake(void)
{
    if (live_readback.owner == RB_EXPORT)
        lv_export_wake();
    else if (live_readback.owner == RB_PREVIEW)
        lv_preview_wake();
}

static uint32_t word(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static int32_t send_request(uint32_t close)
{
    struct lv_readback_request *r = &live_readback;
    if (next_serial == 0xfffffffeu)
        return DK_LIVE_E_IDENTITIES;
    r->serial = ++next_serial;
    for (uint32_t i = 0; i < 1024; ++i)
        request_page[i] = 0;
    request_page[0] = RB_MAGIC;
    request_page[1] = close ? 2u : 1u;
    request_page[2] = r->epoch;
    request_page[3] = r->token;
    request_page[4] = r->serial;
    if (!close) {
        const struct lv_take *take = r->take;
        request_page[5] = take->slot;
        request_page[6] = take->block_start;
        request_page[7] = take->extent;
        request_page[8] = take->frames * 2u;
        request_page[9] = 48000;
        request_page[10] = take->stereo;
        request_page[11] = r->position;
        request_page[12] = r->count;
        if (r->pin_token) {
            int32_t rc = lv_readback_pin_page(request_page, r);
            if (rc < 0)
                return rc;
        } else if (!take->slot)
            return DK_LIVE_E_FORMAT;
    }
    request_page[13] = ~r->serial;
    request_page[15] = RB_MARKER;
    r->received = r->age = 0;
    __asm__ volatile("" ::: "memory");
    r->phase = close ? RB_CLOSING : RB_PENDING;
    lv_fw_sample_page(RB_MAGIC, request_page, 1);
    return 0;
}

static int32_t begin(const struct lv_take *take, uint32_t token)
{
    struct lv_readback_request *r = &live_readback;
    if (!r->owner || token != r->token || (r->phase != RB_IDLE && r->phase != RB_CLOSED))
        return DK_LIVE_E_DRAINING;
    r->take = take;
    r->epoch = take->epoch;
    r->token = token;
    r->pin = r->pin_token = 0;
    r->phase = RB_IDLE;
    return 0;
}

int32_t lv_readback_open(const struct lv_take *take, uint32_t token)
{
    return take && take->slot ? begin(take, token) : DK_LIVE_E_FORMAT;
}

int32_t lv_readback_open_pin(const struct lv_take *take, uint32_t token, uint32_t pin,
                             uint32_t take_token)
{
    if (!take)
        return DK_LIVE_E_ARGUMENT;
    int32_t rc = begin(take, token);
    if (rc < 0)
        return rc;
    struct lv_readback_request *r = &live_readback;
    rc = lv_readback_pin_check(r, pin, take_token);
    if (rc < 0) {
        r->take = 0;
        return rc;
    }
    r->pin = pin;
    r->pin_token = take_token;
    return 0;
}

int32_t lv_readback_read(uint32_t position, uint8_t *destination, uint32_t count)
{
    struct lv_readback_request *r = &live_readback;
    if (!r->owner || !r->take || (r->phase != RB_IDLE && r->phase != RB_READY))
        return DK_LIVE_E_DRAINING;
    uint32_t total = r->take->frames * (r->take->stereo ? 4u : 2u);
    if (!destination || !count || count > 4096 || position > total || count > total - position)
        return DK_LIVE_E_ARGUMENT;
    r->position = position;
    r->destination = destination;
    r->count = count;
    return send_request(0);
}
int32_t lv_readback_close(void)
{
    return send_request(1);
}

static void consume(const uint8_t *p)
{
    struct lv_readback_request *r = &live_readback;
    if (r->phase != RB_PENDING && r->phase != RB_CLOSING)
        return;
    if (++r->age >= 512) {
        r->phase = RB_FAILED;
        wake();
        return;
    }
    if (!p || word(p) != RB_MAGIC || word(p + 4) != r->serial || word(p + 8) != r->epoch ||
        word(p + 12) != r->token || word(p + 16) != (r->phase == RB_CLOSING ? 0u : r->position))
        return;
    uint32_t count = word(p + 24);
    if (count > RB_PAYLOAD || (r->phase == RB_CLOSING && count)) {
        r->phase = RB_FAILED;
        wake();
        return;
    }
    uint32_t hash = 2166136261u;
    for (uint32_t i = 0; i < 32; ++i)
        hash = (hash ^ p[i]) * 16777619u;
    for (uint32_t i = 0; i < count; ++i)
        hash = (hash ^ p[RB_HEADER + i]) * 16777619u;
    if (hash != word(p + 32)) {
        r->phase = RB_FAILED;
        wake();
        return;
    }
    if (r->phase == RB_CLOSING) {
        if (count || word(p + 20) || word(p + 28) != 2u)
            r->phase = RB_FAILED;
        else
            r->phase = RB_CLOSED;
        wake();
        return;
    }
    uint32_t offset = word(p + 20);
    if (offset < r->received)
        return;
    if (word(p + 28) || !count || offset != r->received || offset > r->count ||
        count > r->count - offset) {
        r->phase = RB_FAILED;
        wake();
        return;
    }
    for (uint32_t i = 0; i < count; ++i)
        r->destination[offset + i] = p[RB_HEADER + i];
    r->received += count;
    if (r->received == r->count) {
        r->phase = RB_READY;
        wake();
    }
}

/* Core passes the staging base only for a completed, extended normal frame.
 * Copy before the stock driver rearms the DMA engine, parse after it returns. */
void lv_reply_snapshot(const volatile uint32_t *wire)
{
    completed_tail = 0;
    if (!wire)
        return;
    const volatile uint32_t *src = wire + DK_REPLY_RECORDER / sizeof(uint32_t);
    uint32_t phase = live_readback.phase;
    uint32_t words = sizeof(reply_tail) / sizeof(*reply_tail);
    /* Word 1 of a data frame is an unrestricted serial. Only the final
     * commit at word 0 identifies controls, even if a prior DMA was stale. */
    if (src[0] == RB_CONTROL) {
        for (unsigned j = 0; j < 4; ++j)
            live_state.probe[5 + j] = src[2 + j];
        live_state.probe[30] = src[6];
        live_state.probe[31] = src[7];
        for (unsigned j = 0; j < 8; ++j)
            live_state.probe[32 + j] = src[8 + j];
        sb_pin_reply(src[6], src[7]);
        if (src[7] & 0x80000000u)
            sb_restore_reply(src[6], src[7]);
        else if (live_state.phase == LV_COMMITTING)
            sb_restore_reply(0, 0);
        sb_cue_done(src[1]);
        sb_receive(src + 16);
        ++live_state.probe[4];
        if (phase != RB_CLOSING)
            return;
        src += RB_CONTROL_BYTES / sizeof(uint32_t);
        words = RB_HEADER / sizeof(uint32_t);
    } else if (phase != RB_PENDING && phase != RB_CLOSING) {
        return;
    }
    if (src[0] != RB_MAGIC)
        return;
    for (uint32_t i = 0; i < words; ++i)
        reply_tail[i] = src[i];
    completed_tail = (const uint8_t *)reply_tail;
}

void lv_reply_consume(void)
{
    consume(completed_tail);
}
