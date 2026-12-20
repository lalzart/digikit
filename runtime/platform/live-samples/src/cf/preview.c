/* The only full CPU copy after publication is an explicit temporary audition
 * source. DSP readback closes before stock preview starts. The original native
 * reader owns that temporary source until its actual resource CLOSE. */
#include "preview.h"
#include "readback.h"
#include "port.h"
#include "runtime-bridge.h"
#include <dk/platform/hash32.h>
#include <dk/platform/io.h>
#include "dk_fw_rtos.h"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("no-jump-tables", "no-tree-switch-conversion",                                \
                     "no-tree-loop-distribute-patterns")
#endif
enum preview_stage { PV_IDLE, PV_ALLOCATE, PV_READ, PV_CLOSE, PV_READY, PV_PLAYING, PV_FINISHED };
struct lv_preview_request {
    volatile uint32_t stage, cancel, running, quiesced;
    volatile int32_t result;
    uint32_t epoch, generation, generation_token, readback_token, job, row;
    uint32_t key[4], position, pending, readback_open, leased;
    uint8_t *source;
    volatile uint32_t opened;
};
struct lv_preview_request live_preview;
static uint32_t previews_issued;

int lv_preview_id(uint32_t id)
{
    return id >= 0x7ffc0000u && id < 0x7ffd0000u;
}
void lv_preview_status(uint32_t *busy, int32_t *result)
{
    *busy = live_preview.job != 0 || live_preview.source != 0 || live_preview.stage == PV_PLAYING;
    *result = live_preview.result;
}

void lv_preview_wake(void)
{
    if (live_preview.job)
        dkrt_io_wake((int32_t)live_preview.job);
}
static void clean(void)
{
    /* An opened stock handle is a real reader lease, not a UI flag. */
    if (live_preview.source && !live_preview.opened) {
        lv_fw_free(live_preview.source);
        live_preview.source = 0;
    }
}
static void release_readback(struct lv_preview_request *x)
{
    struct lv_take *take = &live_state.takes[x->generation];
    if (x->leased && take->epoch == x->epoch && take->token == x->generation_token &&
        take->preview_leases)
        --take->preview_leases;
    x->leased = 0;
    lv_readback_release(RB_PREVIEW);
}
static int32_t preview_step(uint8_t *context)
{
    struct lv_preview_request *x = (struct lv_preview_request *)context;
    struct lv_take *take = &live_state.takes[x->generation];
    x->running = 1;
    if (x->epoch != live_state.epoch)
        x->cancel = 1;
    if (x->cancel && x->stage < PV_CLOSE) {
        x->result = DK_IO_E_CANCELLED;
        x->stage = PV_CLOSE;
        if (x->readback_open)
            lv_readback_close();
    }
    int32_t result = DK_IO_MORE;
    if (x->stage == PV_ALLOCATE) {
        x->source = lv_fw_malloc(take->bytes);
        if (!x->source) {
            x->result = DK_LIVE_E_RAM;
            x->stage = PV_CLOSE;
        } else {
            for (uint32_t i = 0; i < 64; ++i)
                x->source[i] = 0;
            x->source[1] = (uint8_t)take->stereo;
            *(uint32_t *)(x->source + 4) = take->frames * (take->stereo ? 4u : 2u);
            *(uint32_t *)(x->source + 8) = 48000;
            x->source[20] = 127;
            for (uint32_t i = take->bytes - 16u; i < take->bytes; ++i)
                x->source[i] = 0;
            int32_t rc = lv_readback_open(take, x->readback_token);
            if (rc < 0) {
                x->result = rc;
                x->stage = PV_CLOSE;
            } else {
                x->readback_open = 1;
                x->pending = take->bytes - 80u;
                if (x->pending > 4096u)
                    x->pending = 4096u;
                rc = lv_readback_read(0, x->source + 64, x->pending);
                if (rc < 0) {
                    x->result = rc;
                    x->stage = PV_CLOSE;
                    lv_readback_close();
                } else
                    x->stage = PV_READ;
            }
        }
    } else if (x->stage == PV_READ) {
        if (live_readback.phase == RB_FAILED) {
            x->result = DK_LIVE_E_READBACK;
            x->stage = PV_CLOSE;
            lv_readback_close();
        } else if (live_readback.phase == RB_READY) {
            x->position += x->pending;
            uint32_t left = take->bytes - 80u - x->position;
            if (!left) {
                x->stage = PV_CLOSE;
                lv_readback_close();
            } else {
                x->pending = left > 4096u ? 4096u : left;
                int32_t rc =
                    lv_readback_read(x->position, x->source + 64u + x->position, x->pending);
                if (rc < 0) {
                    x->result = rc;
                    x->stage = PV_CLOSE;
                    lv_readback_close();
                }
            }
        } else
            result = DK_IO_WAIT;
    } else if (x->stage == PV_CLOSE) {
        if (x->readback_open && live_readback.phase != RB_CLOSED) {
            if (live_readback.phase == RB_FAILED)
                lv_readback_close();
            result = DK_IO_WAIT;
        } else {
            release_readback(x);
            if (!x->result && !x->cancel) {
                dk_hash32 hash;
                dkrt_hash32_init((uint8_t *)&hash);
                dkrt_hash32_update((uint8_t *)&hash, x->source, take->bytes);
                if (dkrt_hash32_finish((uint8_t *)&hash) != take->key[1])
                    x->result = DK_LIVE_E_READBACK;
            }
            if (x->result || x->cancel)
                clean();
            x->quiesced = 1;
            x->stage = x->result || x->cancel ? PV_FINISHED : PV_READY;
            result = x->result ? x->result : x->cancel ? DK_IO_E_CANCELLED : 0;
        }
    }
    __asm__ volatile("" ::: "memory");
    x->running = 0;
    return result;
}
static void preview_done(uint8_t *context, int32_t status)
{
    struct lv_preview_request *x = (struct lv_preview_request *)context;
    x->job = 0;
    x->result = status;
    if (status || x->cancel || x->epoch != live_state.epoch) {
        clean();
        x->stage = PV_FINISHED;
    } else if (x->source) {
        uint32_t accepted = lv_fw_preview_start(lv_fw_brain(), x->key) & 255u;
        if (!accepted) {
            clean();
            x->result = DK_LIVE_E_LOAD;
            x->stage = PV_FINISHED;
        } else
            x->stage = PV_PLAYING;
    }
}
int32_t lv_preview_begin(uint32_t row)
{
    struct lv_preview_request *x = &live_preview;
    if (x->job || x->source || x->stage == PV_PLAYING)
        return DK_LIVE_E_PREVIEW_ACTIVE;
    if (live_state.phase == LV_FINISHING || live_state.phase == LV_DRAINING ||
        live_state.phase == LV_COMMITTING)
        return DK_LIVE_E_DRAINING;
    uint32_t generation = 0;
    if (row < LV_BUFFERS)
        generation = live_state.live[row];
    else if (row < LV_BUFFERS + LV_SNAPSHOTS)
        generation = live_state.snapshots[row - LV_BUFFERS].generation;
    if (!generation)
        return DK_LIVE_E_EMPTY;
    struct lv_take *take = &live_state.takes[generation - 1u];
    if (lv_validate_take(take))
        return DK_LIVE_E_STALE;
    if (previews_issued == 0xfffeu)
        return DK_LIVE_E_IDENTITIES;
    int32_t rc = lv_readback_claim(RB_PREVIEW);
    if (rc < 0)
        return rc;
    x->epoch = take->epoch;
    x->generation = generation - 1u;
    x->generation_token = take->token;
    x->readback_token = lv_readback_token();
    x->row = row;
    x->key[0] = 0x7ffc0001u + previews_issued++;
    x->key[1] = take->key[1];
    x->key[2] = take->bytes;
    x->key[3] = take->token;
    x->cancel = x->running = x->quiesced = x->position = x->pending = x->readback_open = x->opened =
        0;
    x->result = 0;
    x->stage = PV_ALLOCATE;
    ++take->preview_leases;
    x->leased = 1;
    int32_t job = dkrt_io_post((uintptr_t)preview_step, (uintptr_t)preview_done, (uint8_t *)x);
    if (job <= 0) {
        release_readback(x);
        x->quiesced = 1;
        x->result = job;
        x->stage = PV_FINISHED;
        return job;
    }
    x->job = (uint32_t)job;
    return job;
}
void lv_preview_stop(void)
{
    live_preview.cancel = 1;
    if (live_preview.stage == PV_PLAYING) {
        lv_fw_preview_stop();
        live_preview.stage = PV_FINISHED;
    }
    if (live_preview.job)
        lv_preview_wake();
    else
        clean();
}
void lv_preview_quiesce(void)
{
    lv_preview_stop();
    while ((live_preview.job && !live_preview.quiesced) || live_preview.opened)
        dk_fw_rtos_sleep_us(1000);
    clean();
}
int32_t lv_preview_open(const uint32_t *key, uint32_t *handle, uintptr_t caller)
{
    struct lv_preview_request *x = &live_preview;
    if (!x->source || x->opened || x->cancel || x->epoch != live_state.epoch ||
        caller != LV_SITE_PREVIEW_OPEN_RETURN)
        return -1;
    for (uint32_t i = 0; i < 4; ++i)
        if (key[i] != x->key[i])
            return -1;
    handle[0] = key[0];
    handle[1] = handle[2] = 0;
    x->opened = 1;
    return 0;
}
int32_t lv_preview_size(uint32_t id)
{
    return live_preview.source && id == live_preview.key[0] ? (int32_t)live_preview.key[2] : -1;
}
int32_t lv_preview_read(uint8_t *destination, uint32_t count, uint32_t *handle, uintptr_t caller)
{
    struct lv_preview_request *x = &live_preview;
    if (!x->source || !x->opened || handle[0] != x->key[0] || handle[1] > x->key[2] ||
        (caller != LV_SITE_PREVIEW_READ_INITIAL_RETURN &&
         caller != LV_SITE_PREVIEW_READ_STREAM_RETURN))
        return -1;
    if (count > x->key[2] - handle[1])
        count = x->key[2] - handle[1];
    for (uint32_t i = 0; i < count; ++i)
        destination[i] = x->source[handle[1] + i];
    handle[1] += count;
    return (int32_t)count;
}
int32_t lv_preview_close(uint32_t *handle)
{
    if (!live_preview.opened || handle[0] != live_preview.key[0])
        return -1;
    handle[0] = 0xffffffffu;
    live_preview.opened = 0;
    clean();
    return 0;
}
