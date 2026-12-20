#include "restore-stream.h"
#include "arena.h"
#include "frozen-reader.h"
#include "main-capture.h"
#include "pin.h"
#include "port.h"
#include "runtime-bridge.h"
#include "../restore_protocol.h"
#include <dk/platform/io.h>

extern uint32_t dkrt_irq_mask(void);
extern void dkrt_irq_restore(uint32_t);

enum stage { OPEN, READ, FINAL, COMMIT, ABORT, DONE };
static struct {
    struct sb_reader reader;
    const struct sb_save_file *file;
    uint32_t generation, epoch, token, pin, position, count, identity;
    volatile uint32_t waiting, acknowledged, age, cancel, running;
    volatile int32_t worker;
    enum stage stage;
    int32_t error;
} stream;
#if SB_PROJECT_RESIDENCY
static volatile uint32_t waiting_for_pool;

/* Native LOAD can continue importing stock slots after the project header
 * is stable. Wake at most once per UI tick, leaving the worker free. */
void sb_restore_resume(void)
{
    if (waiting_for_pool && stream.worker > 0) {
        waiting_for_pool = 0;
        dkrt_io_wake(stream.worker);
    }
}
#endif
static uint32_t serial;
static uint32_t page[1024] __attribute__((aligned(16)));
_Static_assert(SB_RESTORE_HEADER + SB_RESTORE_FRAMES <= 1024, "restore page too large");

static struct lv_take *destination(void)
{
    return &live_state.takes[stream.generation];
}

#if SB_PROJECT_RESIDENCY
int32_t sb_restore_resident(const struct sb_save_file *file, uint32_t pin)
#else
int32_t sb_restore_prepare(const struct sb_save_file *file)
#endif
{
    if (live_state.phase != LV_IDLE || !sb_available() || sb_active() || stream.waiting)
        return DK_LIVE_E_DRAINING;
    if (!file || !file->id || !(file->hash & 1) || file->origin >= LV_BUFFERS ||
        file->frames < 141 || file->frames > LV_MAX_FRAMES)
        return DK_LIVE_E_FORMAT;
#if SB_PROJECT_RESIDENCY
    /* Initial preload owns a fixed row per file. A missing earlier file
     * leaves a hole, never a reason to shift later DSP identities. */
    uint32_t i = pin;
    if (pin >= SB_RESIDENT_TAKES || i >= LV_GENERATIONS || live_state.snapshots_issued ||
        live_state.takes[i].state != LV_UNUSED || live_state.resident[pin] ||
        live_state.project_row[i])
#else
    uint32_t i = 0;
    while (i < LV_GENERATIONS && live_state.takes[i].state != LV_UNUSED)
        ++i;
    uint32_t pin = sb_pin_next();
    if (pin >= LV_SNAPSHOTS)
#endif
        return DK_LIVE_E_SNAPSHOTS;
    if (i == LV_GENERATIONS || live_state.next_generation >= 0xffffu || serial >= 0xfffff000u)
        return DK_LIVE_E_IDENTITIES;
    stream.generation = i;
    stream.epoch = live_state.epoch;
    stream.token = live_state.next_generation++;
    stream.pin = pin;
#if SB_PROJECT_RESIDENCY
    /* The logical project index is independent of volatile F1..F16.
     * Only the transfer identity addresses the DSP's upper bank. */
    stream.identity = ((LV_SNAPSHOTS + pin) << 16) | stream.token;
    waiting_for_pool = stream.age = 0;
#else
    stream.identity = (stream.pin << 16) | stream.token;
#endif
    stream.position = stream.count = stream.cancel = 0;
    stream.file = file;
    stream.stage = OPEN;
    stream.error = 0;
    struct lv_take *a = destination();
    a->state = LV_STAGING;
    a->token = stream.token;
    a->epoch = stream.epoch;
    a->origin = file->origin;
    a->slot = a->exported = a->export_leases = a->preview_leases = 0;
    a->source = 0;
    a->frames = file->frames;
    a->stereo = a->bytes = 0; /* Resolved from the checked file before allocation. */
    struct lv_capture_request duration;
    duration.tempo = lv_fw_tempo();
    duration.frames = 0;
    duration.settings.length = 0;
    for (uint32_t n = 0; n <= 7; ++n) {
        if (lv_duration(n, duration.tempo) == (int32_t)a->frames) {
            duration.frames = a->frames;
            duration.settings.length = n;
            break;
        }
    }
    a->trig_length = lv_capture_trig_length(&duration, a->frames);
    /* Keep the capture, retirement and pin paths out until the worker drains. */
    live_state.phase = LV_COMMITTING;
    sb_cue_stop();
    return 0;
}

void sb_restore_reply(uint32_t sequence, uint32_t identity)
{
    if (!stream.waiting || stream.acknowledged)
        return;
    if (sequence == stream.waiting && (identity & 0x3fffffffu) == stream.identity &&
        (identity & SB_RESTORE_OK))
        stream.acknowledged = identity;
    else if (++stream.age >= 512u)
        stream.acknowledged = SB_RESTORE_REJECT;
    else
        return;
    if (stream.worker > 0)
        dkrt_io_wake(stream.worker);
}

void sb_restore_stop(void)
{
    stream.cancel = 1;
    if (stream.worker > 0)
        dkrt_io_wake(stream.worker);
}

/* Project clear waits for a reservation or DMA submission already in
 * progress. It never waits for disk I/O, a UI callback or a DSP reply. */
int sb_restore_running(void)
{
    return stream.running != 0;
}

static int enter_pool(void)
{
    uint32_t irq = dkrt_irq_mask();
    int valid = !stream.cancel && live_state.epoch == stream.epoch;
    if (valid)
        stream.running = 1;
    dkrt_irq_restore(irq);
    if (!valid)
        sb_reader_abort(&stream.reader);
    return valid;
}

static int32_t send_page(uint32_t count)
{
    if (!enter_pool())
        return DK_LIVE_E_STALE;
    const struct lv_take *a = destination();
    page[0] = stream.epoch;
    page[1] = stream.identity;
    page[2] = a->block_start;
    page[3] = a->extent | (a->stereo ? 0u : SB_RESTORE_MONO);
    page[4] = a->frames;
    page[5] = stream.position;
    page[6] = stream.count = count;
    page[7] = ++serial;
    page[8] = ~serial;
    page[9] = SB_RESTORE_KEY;
    stream.acknowledged = stream.age = 0;
    __asm__ volatile("" ::: "memory");
    stream.waiting = serial;
    lv_fw_sample_page(SB_RESTORE_KEY, page, 1);
    stream.running = 0;
    return DK_IO_WAIT;
}

static int32_t fail(int32_t error)
{
    sb_reader_abort(&stream.reader);
    stream.error = error;
    if (stream.stage == OPEN || stream.stage == ABORT || stream.stage == COMMIT)
        return error;
    stream.stage = ABORT;
    return send_page(SB_RESTORE_ABORT);
}

int32_t sb_restore_step(int32_t job, uint32_t *frames)
{
    stream.worker = job;
    if (stream.cancel || live_state.epoch != stream.epoch) {
        /* A project clear owns the underlying memory now. Never send another
         * page from the old session into the new epoch. */
        sb_reader_abort(&stream.reader);
        stream.waiting = 0;
        return DK_LIVE_E_STALE;
    }
    if (stream.waiting) {
        if (!stream.acknowledged)
            return DK_IO_WAIT;
        stream.waiting = 0;
        if (stream.stage == ABORT) {
            /* A file error is local only after a confirmed DSP abort. */
            return stream.acknowledged == (SB_RESTORE_OK | stream.identity)
                       ? stream.error
                       : DK_LIVE_E_READBACK;
        }
        if (stream.acknowledged != (SB_RESTORE_OK | stream.identity))
            return fail(DK_LIVE_E_READBACK);
        if (stream.stage == COMMIT) {
            stream.stage = DONE;
            return 0;
        }
        stream.position += stream.count;
        *frames = stream.position;
        if (stream.position == stream.file->frames)
            stream.stage = FINAL;
    }
    int32_t rc;
    if (stream.stage == OPEN) {
        if (!stream.reader.opened) {
            rc = sb_reader_open(&stream.reader, stream.file);
            if (rc)
                return fail(rc);
        }
        if (!enter_pool())
            return DK_LIVE_E_STALE;
        struct lv_take *a = destination();
        a->stereo = !stream.reader.mono;
        a->bytes = sb_take_bytes(a->frames, a->stereo);
#if SB_PROJECT_RESIDENCY
        rc = ex_grab_restore(a, (a->bytes + 8207u) & ~8191u);
        stream.running = 0;
        if (rc == EX_RESTORE_BUSY) {
            if (++stream.age > 512u)
                return fail(DK_LIVE_E_RESERVED);
            waiting_for_pool = 1;
            return DK_IO_WAIT;
        }
#else
        rc = ex_grab(a, (a->bytes + 8207u) & ~8191u);
        stream.running = 0;
#endif
        if (rc)
            return fail(rc);
        stream.stage = READ;
    }
    if (stream.stage == FINAL) {
        rc = sb_reader_finish(&stream.reader);
        if (rc)
            return fail(rc);
        stream.stage = COMMIT;
        return send_page(0);
    }
    uint32_t count = stream.file->frames - stream.position;
    if (count > SB_RESTORE_FRAMES)
        count = SB_RESTORE_FRAMES;
    uint32_t bytes = count * (stream.reader.mono ? 2u : 4u);
    if (bytes & 2u)
        page[SB_RESTORE_HEADER + bytes / 4u] = 0;
    rc = sb_reader_read(&stream.reader, (uint8_t *)(page + SB_RESTORE_HEADER), bytes);
    return rc ? fail(rc) : send_page(count);
}

int32_t sb_restore_complete(int32_t result, struct sb_frozen *take)
{
    stream.worker = 0;
    uint32_t irq = dkrt_irq_mask();
    struct lv_take *a = destination();
    if (stream.epoch != live_state.epoch || a->epoch != stream.epoch || a->token != stream.token ||
        a->state != LV_STAGING) {
        dkrt_irq_restore(irq);
        return DK_LIVE_E_STALE;
    }
    if (!result && (stream.cancel || stream.stage != DONE || !a->extent))
        result = DK_LIVE_E_READBACK;
    /* Before allocation, an open failure leaves the row available. Once
     * submitted, a lost ACK cannot prove that the DSP released its pin. */
#if !SB_PROJECT_RESIDENCY
    if (a->extent && !sb_pin_claim(stream.pin, result != 0))
        result = DK_LIVE_E_STALE;
#endif
    if (result) {
        a->state = a->extent ? LV_QUARANTINED : LV_UNUSED;
    } else {
        a->state = LV_READY;
        a->exported = 1;
#if !SB_PROJECT_RESIDENCY
        struct lv_snapshot *s = &live_state.snapshots[stream.pin];
        s->origin = a->origin;
        s->generation = stream.generation + 1;
#endif
        take->epoch = a->epoch;
        take->token = a->token;
        take->pin = stream.pin;
        take->origin = a->origin;
        take->frames = a->frames;
        take->mono = !a->stereo;
    }
    live_state.phase = LV_IDLE;
    dkrt_irq_restore(irq);
    return result;
}
