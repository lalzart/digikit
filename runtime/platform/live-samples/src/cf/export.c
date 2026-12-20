/* Explicit +Drive export. One immutable generation is latched and retained
 * through real DSP CLOSE and SDK I/O completion. Navigation has no ownership. */
#include "readback.h"
#include "runtime-bridge.h"
#include <dk/platform/files.h>
#include <dk/platform/hash32.h>
#include <dk/platform/io.h>
#include "dk_fw_rtos.h"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("no-jump-tables", "no-tree-switch-conversion",                                \
                     "no-tree-loop-distribute-patterns")
#endif
enum lv_export_stage {
    EX_IDLE,
    EX_CREATE,
    EX_READ,
    EX_WRITE,
    EX_CLOSE_DSP,
    EX_COMMIT,
    EX_FINISHED
};
struct lv_export_request {
    volatile uint32_t stage, cancel, running, quiesced;
    volatile int32_t result;
    uint32_t generation_token, epoch, generation, readback_token, job, offset, pending,
        pcm_position, readback_open, origin_row;
    int32_t handle;
    char name[64], path[80];
    dk_hash32 hash;
    uint32_t stream_hash, close_hash;
};
struct lv_export_request live_export;
static uint8_t output[4096] __attribute__((aligned(16)));

void lv_export_status(uint32_t *busy, int32_t *result, uint32_t *bytes)
{
    *busy = live_export.job != 0;
    *result = live_export.result;
    *bytes = live_export.offset;
}

const char *lv_export_name(void)
{
    return live_export.name;
}

void lv_export_wake(void)
{
    if (live_export.job)
        dkrt_io_wake((int32_t)live_export.job);
}
static int32_t export_step(uint8_t *context)
{
    struct lv_export_request *x = (struct lv_export_request *)context;
    struct lv_take *take = &live_state.takes[x->generation];
    x->running = 1;
    if (x->epoch != live_state.epoch)
        x->cancel = 1;
    if (x->cancel && x->stage < EX_CLOSE_DSP) {
        x->result = DK_IO_E_CANCELLED;
        x->stage = EX_CLOSE_DSP;
        if (x->readback_open)
            lv_readback_close();
    }
    int32_t result = DK_IO_MORE;
    if (x->stage == EX_CREATE) {
        x->handle = dkrt_file_create(DK_FILES_SAMPLES, (const uint8_t *)x->path, take->bytes - 16u,
                                     take->slot ? (const uint8_t *)&take->key[1] : 0, 0);
        if (x->handle == DK_FILE_E_BUSY)
            goto leave;
        if (x->handle < 0) {
            x->result = x->handle;
            x->stage = EX_CLOSE_DSP;
        } else {
            for (uint32_t i = 0; i < 64; ++i)
                output[i] = 0;
            output[1] = (uint8_t)take->stereo;
            *(uint32_t *)(output + 4) = take->frames * (take->stereo ? 4u : 2u);
            *(uint32_t *)(output + 8) = 48000;
            output[20] = 127;
            /* The immutable reader was latched before the job was posted.
             * A private take has no precomputed stock sample key. */
            int32_t rc = take->slot ? lv_readback_open(take, x->readback_token) : 0;
            if (!take->slot)
                dkrt_hash32_init((uint8_t *)&x->hash);
            if (!rc) {
                x->pending = take->bytes - 16u;
                if (x->pending > 512)
                    x->pending = 512;
                rc = lv_readback_read(0, output + 64, x->pending - 64u);
            }
            if (rc < 0) {
                x->result = rc;
                x->stage = EX_CLOSE_DSP;
            } else {
                x->readback_open = 1;
                x->pcm_position = x->pending - 64u;
                x->stage = EX_READ;
            }
        }
    } else if (x->stage == EX_READ) {
        if (live_readback.phase == RB_FAILED) {
            x->result = DK_LIVE_E_READBACK;
            x->stage = EX_CLOSE_DSP;
            lv_readback_close();
        } else if (live_readback.phase == RB_READY)
            x->stage = EX_WRITE;
        else
            result = DK_IO_WAIT;
    } else if (x->stage == EX_WRITE) {
        int32_t rc = dkrt_file_write(x->handle, x->offset, output, x->pending);
        if (rc == DK_FILE_E_BUSY)
            goto leave;
        if (rc < 0) {
            x->result = rc;
            x->stage = EX_CLOSE_DSP;
            lv_readback_close();
        } else {
            if (!take->slot)
                dkrt_hash32_update((uint8_t *)&x->hash, output, x->pending);
            x->offset += x->pending;
            uint32_t left = take->bytes - 16u - x->offset;
            if (!left) {
                x->stage = EX_CLOSE_DSP;
                lv_readback_close();
            } else {
                x->pending = left > 4096 ? 4096u : left;
                rc = lv_readback_read(x->pcm_position, output, x->pending);
                if (rc < 0) {
                    x->result = rc;
                    x->stage = EX_CLOSE_DSP;
                    lv_readback_close();
                } else {
                    x->pcm_position += x->pending;
                    x->stage = EX_READ;
                }
            }
        }
    } else if (x->stage == EX_CLOSE_DSP) {
        if (x->readback_open && live_readback.phase != RB_CLOSED) {
            /* A missing CLOSE acknowledgement is never treated as permission
               to free backing. Keep the lease and the error observable. */
            if (live_readback.phase == RB_FAILED)
                lv_readback_close();
            result = DK_IO_WAIT;
        } else if (x->result || x->cancel) {
            lv_readback_release(RB_EXPORT);
            if (x->handle > 0)
                dkrt_file_abort(x->handle);
            x->handle = 0;
            x->quiesced = 1;
            x->stage = EX_FINISHED;
            result = x->result ? x->result : DK_IO_E_CANCELLED;
        } else {
            lv_readback_release(RB_EXPORT);
            x->stage = EX_COMMIT;
        }
    } else if (x->stage == EX_COMMIT) {
        /* DSP source is already closed. file_close is an atomic SDK commit;
           a cancel after this point cannot undo a durable successful file. */
        if (!take->slot) {
            static const uint8_t trailer[16] = {0};
            dkrt_hash32_update((uint8_t *)&x->hash, trailer, sizeof trailer);
            x->stream_hash = dkrt_hash32_finish((uint8_t *)&x->hash);
        }
        int32_t rc = dkrt_file_close(x->handle, (uint8_t *)&x->close_hash);
        if (!rc && !take->slot && x->stream_hash != x->close_hash)
            rc = DK_FILE_E_HASH;
        x->handle = 0;
        x->result = rc;
        if (!rc && take->token == x->generation_token && take->epoch == x->epoch)
            take->exported = 1;
        x->quiesced = 1;
        x->stage = EX_FINISHED;
        result = rc;
    } else
        result = x->result;
leave:
    __asm__ volatile("" ::: "memory");
    x->running = 0;
    return result;
}

static void export_done(uint8_t *context, int32_t status)
{
    struct lv_export_request *x = (struct lv_export_request *)context;
    struct lv_take *take = &live_state.takes[x->generation];
    x->job = 0;
    if (take->token == x->generation_token && take->epoch == x->epoch && take->export_leases)
        --take->export_leases;
    x->result = status;
    x->quiesced = 1;
    x->stage = EX_FINISHED;
}

int32_t lv_export_begin(uint32_t row, const char *name)
{
    uint32_t generation = 0;
    if (row < LV_BUFFERS)
        generation = live_state.live[row];
    else if (row < LV_BUFFERS + LV_SNAPSHOTS)
        generation = live_state.snapshots[row - LV_BUFFERS].generation;
    if (!generation)
        return DK_LIVE_E_EMPTY;
    struct lv_take *take = &live_state.takes[generation - 1u];
    return lv_export_take(generation - 1u, take->token, take->epoch, row, name);
}

int32_t lv_export_take(uint32_t generation, uint32_t token, uint32_t epoch, uint32_t origin_row,
                       const char *name)
{
    struct lv_export_request *x = &live_export;
    if (x->job)
        return DK_LIVE_E_EXPORT_ACTIVE;
    if (live_state.phase == LV_FINISHING || live_state.phase == LV_DRAINING ||
        live_state.phase == LV_COMMITTING)
        return DK_LIVE_E_DRAINING;
    if (generation >= LV_GENERATIONS)
        return DK_LIVE_E_ARGUMENT;
    struct lv_take *take = &live_state.takes[generation];
    if (lv_validate_take(take) || take->epoch != epoch || take->token != token)
        return DK_LIVE_E_STALE;
    if (!take->slot && (origin_row < LV_BUFFERS || origin_row >= LV_BUFFERS + LV_SNAPSHOTS))
        return DK_LIVE_E_FREEZE_REQUIRED;
    if (!name || !name[0] || name[0] == '.')
        return DK_FILE_E_PATH;
    uint32_t n = 0;
    while (name[n] && n < 63) {
        uint8_t c = (uint8_t)name[n];
        if (c < 32 || c > 126 || c == '\\')
            return DK_FILE_E_PATH;
        ++n;
    }
    if (name[n])
        return DK_FILE_E_PATH;
    if (!take->slot) {
        static const char folder[] = "Sketchbook/";
        if (n < sizeof folder || name[sizeof folder - 1] == '.')
            return DK_FILE_E_PATH;
        for (uint32_t i = 0; i < n; ++i)
            if (i < sizeof folder - 1 ? name[i] != folder[i] : name[i] == '/')
                return DK_FILE_E_PATH;
    }
    int32_t claimed = lv_readback_claim(RB_EXPORT);
    if (claimed < 0)
        return claimed;
    for (uint32_t i = 0; i <= n; ++i)
        x->name[i] = name[i];
    for (uint32_t i = 0; i <= n; ++i)
        x->path[i] = name[i];
    x->epoch = take->epoch;
    x->generation = generation;
    x->generation_token = take->token;
    x->origin_row = origin_row;
    x->readback_token = lv_readback_token();
    x->cancel = x->running = x->quiesced = x->offset = x->pending = x->pcm_position =
        x->readback_open = 0;
    x->handle = 0;
    x->result = 0;
    x->stage = EX_CREATE;
    x->stream_hash = x->close_hash = 0;
    ++take->export_leases;
    if (!take->slot) {
        int32_t rc = lv_readback_open_pin(take, x->readback_token, origin_row - LV_BUFFERS, token);
        if (rc < 0) {
            --take->export_leases;
            lv_readback_release(RB_EXPORT);
            x->quiesced = 1;
            x->result = rc;
            x->stage = EX_FINISHED;
            return rc;
        }
    }
    int32_t job = dkrt_io_post((uintptr_t)export_step, (uintptr_t)export_done, (uint8_t *)x);
    if (job <= 0) {
        --take->export_leases;
        lv_readback_release(RB_EXPORT);
        x->quiesced = 1;
        x->result = job;
        x->stage = EX_FINISHED;
        return job;
    }
    x->job = (uint32_t)job;
    return job;
}

int32_t lv_export_cancel(void)
{
    if (!live_export.job)
        return 0;
    if (live_export.stage >= EX_COMMIT)
        return DK_LIVE_E_DRAINING;
    live_export.cancel = 1;
    lv_export_wake();
    return 0;
}
void lv_export_quiesce(void)
{
    if (!live_export.job)
        return;
    lv_export_cancel();
    while (!live_export.quiesced)
        dk_fw_rtos_sleep_us(1000);
}

/* Take a receipt only after the UI completion released the audio lease.
 * The native sample root appends 16 zero bytes to the caller's stream. */
int32_t lv_export_receipt(uint32_t epoch, uint32_t token, uint32_t *bytes, uint32_t *stream_hash,
                          uint32_t *file_hash)
{
    const struct lv_export_request *x = &live_export;
    if (x->job || x->stage != EX_FINISHED || !x->quiesced || x->epoch != epoch ||
        x->generation_token != token || !x->stream_hash || !x->close_hash)
        return DK_LIVE_E_STALE;
    *bytes = x->offset + 16u;
    *stream_hash = x->stream_hash;
    *file_hash = x->close_hash;
    return x->result;
}
