/* OS 1.17 Sketchbook emulator prototype. MAIN captures belong to
 * main-capture.c. The stock adapter retains the existing panel ABI. */
#include "main-capture.h"
#include "sb-machine.h"
#include "pin.h"
#include "persistence.h"
#include "restore-stream.h"
#include "arena.h"
#include "live.h"
#include "port.h"
#include "preview.h"
#include "runtime-bridge.h"
#include <dk/platform/hash32.h>
#include "dk_fw_samples.h"
#include "dk_fw_project.h"
#include "dk_fw_recorder.h"
#include "dk_fw_rtos.h"
#include "dkrt_pool_lifecycle.h"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("no-jump-tables", "no-tree-switch-conversion",                                \
                     "no-tree-loop-distribute-patterns")
#endif

extern uint32_t dkrt_irq_mask(void);
extern void dkrt_irq_restore(uint32_t);
#if SB_PROJECT_RESIDENCY
#include "resident-transition.inc"
#else
static uint32_t post_clear_pending;
#endif
static dkslots_lease live_slots[LV_BUFFERS], frozen_slots[LV_SNAPSHOTS];

void lv_context(dk_live_context_info *out)
{
    uint32_t settings = lv_fw_project_settings(lv_fw_project_singleton());
    out->epoch = live_state.epoch;
    out->selected_track = settings ? dk_fw_project_selected_track(settings) : 0;
    out->tempo_milli_bpm = lv_fw_tempo() * 1000u / 120u;
    out->playing = lv_fw_playing();
    out->bar_available = lv_clock_available() != 0;
}

int32_t lv_choice(uint32_t kind, uint32_t index, char *out, uint32_t size)
{
    if (kind == DK_LIVE_CHOICE_SOURCE && index == DK_LIVE_SOURCE_EXT) {
        if (size < 4) return DK_LIVE_E_ARGUMENT;
        out[0] = 'E';
        out[1] = 'X';
        out[2] = 'T';
        out[3] = 0;
        return 0;
    }
    if (kind == DK_LIVE_CHOICE_SOURCE && index && index <= 16) {
        if (size < (index >= 10 ? 4u : 3u)) return DK_LIVE_E_ARGUMENT;
        *out++ = 'T';
        if (index >= 10) *out++ = '1';
        *out++ = (char)('0' + index % 10);
        *out = 0;
        return 0;
    }
    /* These authenticated label helpers use only their choice argument, not
     * a SamplerView. They return immutable firmware strings, copied here. */
    const char *a = kind == DK_LIVE_CHOICE_SOURCE ? dk_fw_recorder_source_prefix(0, index)
                                                  : dk_fw_recorder_channel_label(0, index);
    const char *b = kind == DK_LIVE_CHOICE_SOURCE ? dk_fw_recorder_source_suffix(0, index) : "";
    uint32_t na = 0, nb = 0;
    while (a[na])
        ++na;
    while (b[nb])
        ++nb;
    if (na + nb >= size)
        return DK_LIVE_E_ARGUMENT;
    for (uint32_t i = 0; i < na; ++i)
        out[i] = a[i];
    for (uint32_t i = 0; i <= nb; ++i)
        out[na + i] = b[i];
    return 0;
}

/* A whole-pool coordinator must first drain every participant, execute stock
 * clear, then invalidate broker leases. Never forget still-owned leases just
 * because this adapter's worker ended. core/sample-pool owns that hook and
 * notifies registered participants after invalidating the old broker leases. */
static void finish_clear(void)
{
#if SB_PROJECT_RESIDENCY
    if (!transition_ready())
        return;
#else
    if (sb_active() || !post_clear_pending || live_state.operation.job || live_state.operation.running)
        return;
#endif
    for (uint32_t i = 0; i < LV_BUFFERS; ++i)
        if (live_slots[i].token && !dkslots_check(&live_slots[i]))
            return;
    for (uint32_t i = 0; i < LV_SNAPSHOTS; ++i)
        if (frozen_slots[i].token && !dkslots_check(&frozen_slots[i]))
            return;
    for (uint32_t i = 0; i < LV_GENERATIONS; ++i)
        if (live_state.takes[i].lease.token && !dkslots_check(&live_state.takes[i].lease))
            return;
    for (uint32_t i = 0; i < LV_BUFFERS; ++i)
        live_slots[i].token = 0;
    for (uint32_t i = 0; i < LV_SNAPSHOTS; ++i)
        frozen_slots[i].token = 0;
#if SB_PROJECT_RESIDENCY
    transition_finish();
#else
    lv_release_session();
    post_clear_pending = 0;
#endif
}

static uint32_t literal(const uint8_t *site)
{
    __asm__("" : "+r"(site));
    return *(const volatile uint32_t *)site;
}
static volatile uint32_t *keys(void)
{
    return (volatile uint32_t *)literal(&dk_fw_samples_slot_keys);
}
static uint32_t project(void)
{
    return lv_fw_project_singleton();
}
static uint32_t wrapper(void)
{
    return lv_fw_project_settings(project());
}
static int current(struct lv_operation *op)
{
    return !op->cancel && op->epoch == live_state.epoch;
}
static int begin_commit(struct lv_operation *op)
{
    /* The final cache association is the commit boundary. NO is accepted up
       to this point; after it starts, a project transition still invalidates
       and drains it, while UI cancellation reports that finalization began.
       Never hold the interrupt mask across native loading or I/O. */
    uint32_t sr = dkrt_irq_mask();
    int admitted = current(op);
    if (admitted) {
        op->commit_started = 1;
        live_state.phase = LV_COMMITTING;
    }
    dkrt_irq_restore(sr);
    return admitted;
}

#include "sample-resources.inc"

/* Project keys are consulted but never changed: volatile sample keys exist
 * only in the native RAM cache. Stock project saving writes its own rows. */
static uint32_t *project_keys(uint32_t settings)
{
    if (!settings)
        return 0;
    uint32_t *vtable = *(uint32_t **)settings;
    uint32_t (*get)(uint32_t) = (void *)(uintptr_t)vtable[10];
    uint32_t data = get(settings);
    return data ? (uint32_t *)(data + LV_PROJECT_KEY_OFFSET) : 0;
}
int32_t lv_validate_take(const struct lv_take *take)
{
    if (take && !take->slot && take->state == LV_READY && take->epoch == live_state.epoch &&
        sb_private_geometry(take))
        return 0;
    if (!take || take->state != LV_READY || take->epoch != live_state.epoch || !take->slot ||
        take->slot >= 1024 || take->lease.slot != take->slot || dkslots_check(&take->lease) ||
        !take->frames || take->frames > LV_MAX_FRAMES || take->stereo > 1 ||
        take->bytes != 80u + take->frames * (take->stereo ? 4u : 2u) ||
        !same_key((const uint32_t *)&keys()[take->slot * 4u], take->key))
        return DK_LIVE_E_STALE;
    const uint32_t *vector = (const uint32_t *)literal(&dk_fw_samples_record_vector);
    const int32_t *map = (const int32_t *)literal(&dk_fw_samples_slot_map);
    const uint8_t *stereo = (const uint8_t *)literal(&dk_fw_samples_slot_stereo);
    if (vector[1] < vector[0] || (vector[1] - vector[0]) % 52u ||
        (vector[1] - vector[0]) / 52u > 1024u || map[take->slot] < 0 ||
        (uint32_t)map[take->slot] >= (vector[1] - vector[0]) / 52u)
        return DK_LIVE_E_STALE;
    const uint32_t *record = (const uint32_t *)(vector[0] + (uint32_t)map[take->slot] * 52u);
    if (record[4] != take->block_start || record[5] != take->extent ||
        (stereo[take->slot] != 0) != (take->stereo != 0))
        return DK_LIVE_E_STALE;
    return 0;
}
static int32_t claim_row(dkslots_lease *lease, uint32_t first, uint32_t last)
{
    if (lease->token) {
        if (dkslots_check(lease))
            return DK_LIVE_E_RESERVED;
        uint32_t *durable = project_keys(wrapper());
        if (!durable || durable[lease->slot * 4] != 0xffffffffu)
            return DK_LIVE_E_RESERVED;
        uint32_t id = keys()[lease->slot * 4];
        if (id != 0xffffffffu) {
            struct lv_take *take = find(id);
            if (!take || take->epoch != live_state.epoch ||
                !same_key((const uint32_t *)&keys()[lease->slot * 4], take->key))
                return DK_LIVE_E_RESERVED;
        }
        return 0;
    }
    return dkslots_claim(DKSLOTS_CAPTURE, first, last, lease) ? DK_LIVE_E_RESERVED : 0;
}
int32_t lv_reserve_row(uint32_t target)
{
    lv_init();
    if (target >= LV_BUFFERS || !wrapper())
        return DK_LIVE_E_CONTEXT;
    return 0;
}
uint32_t lv_reserved_slot(uint32_t target)
{
    return target < LV_BUFFERS && live_slots[target].token && !dkslots_check(&live_slots[target])
               ? live_slots[target].slot
               : 0;
}
static int32_t reserve_snapshot(uint32_t index)
{
    return claim_row(&frozen_slots[index], 1008, 1023);
}
int32_t live_sample_loader(const uint32_t *key, uint32_t slot)
{
    int reserved_row = 0;
    for (uint32_t i = 0; i < LV_BUFFERS; ++i)
        if (live_slots[i].token && live_slots[i].slot == slot)
            reserved_row = 1;
    for (uint32_t i = 0; i < LV_SNAPSHOTS; ++i)
        if (frozen_slots[i].token && frozen_slots[i].slot == slot)
            reserved_row = 1;
    /* The same owner protects borrowed private pins, including an old take
       which survives only through an already-playing stock voice. */
    for (uint32_t i = 0; slot && i < LV_GENERATIONS; ++i)
        if (live_state.takes[i].state && live_state.takes[i].slot == slot)
            reserved_row = 1;
    if (reserved_row) {
        struct lv_take *take = key ? find(key[0]) : 0;
        if (!take || !same_key(key, take->key))
            return -1;
    }
    return sb_load(key, slot);
}

static void put_settings(uint32_t w, const struct lv_settings *in)
{
    lv_fw_rec_set_source(w, in->source);
    lv_fw_rec_set_channel(w, in->channel);
    lv_fw_rec_set_length(w, in->length);
    lv_fw_rec_set_monitor(w, in->monitor);
}
void lv_restore_settings(void)
{
    struct lv_operation *op = &live_state.operation;
    if (!op->capture.borrowed)
        return;
    if (project() == op->capture.project && wrapper() == op->capture.wrapper)
        put_settings(op->capture.wrapper, &op->capture.normal);
    /* A stale wrapper must never leave an immortal borrowed/busy lease. */
    op->capture.borrowed = 0;
}

static int32_t copy_recording(struct lv_operation *op, struct lv_take *take)
{
    take->frames = lv_fw_recorder_count(op->capture.controller);
    /* UI polling can stop the recorder a few frames after the admitted end.
       Copy exactly the planned endpoint; an early manual finish stays shorter.
       This also makes an admitted exact-30s take obey its original bound. */
    if (take->frames > op->capture.frames)
        take->frames = op->capture.frames;
    if (take->frames < 141)
        return DK_LIVE_E_SHORT;
    if (take->frames > LV_MAX_FRAMES)
        return DK_LIVE_E_TOO_LONG;
    take->trig_length = lv_capture_trig_length(&op->capture, take->frames);
    take->stereo = op->capture.settings.channel == 0;
    uint32_t pcm = take->frames * (take->stereo ? 4u : 2u);
    take->bytes = pcm + 80u;
    take->source=0;
    return DK_LIVE_OK;
}

/* Research path for the coupled simulator, stereo only. */
static uint32_t ex_right[1024] __attribute__((aligned(16)));
static uint32_t ex_page[1024] __attribute__((aligned(16)));
static int32_t ex_write(struct lv_operation *op,struct lv_take *t){
    if(!t->stereo || op->target || !t->frames)return DK_LIVE_E_FORMAT;
    uint32_t size=(t->bytes+8207u)&~8191u;
    int32_t admitted=ex_grab(t,size);
    if(admitted)return admitted;
    uint32_t off=t->block_start-1024u;
    /* Take is stopped. The recorder owns the input. Read at most 512 frames per lock
       and leave only the two output pages resident while the stock sender runs. */
    const uint32_t pages=size/8192u;
    uint32_t at=0;
    for(uint32_t page=0;page<pages;page++){
        uint32_t dest=page?0u:16u;
        if(!page)for(uint32_t k=0;k<8;k++){ex_page[k]=0;ex_right[k]=0;}
        while(at<t->frames && dest<2048u){
            if(!current(op))return DK_LIVE_CANCELLED;
            uint32_t n=t->frames-at;
            if(n>512u)n=512u;
            if(n>2048u-dest)n=2048u-dest;
            lv_fw_recorder_lock();
            const uint16_t *data=(const uint16_t *)lv_fw_recorder_chunk(at,n,0);
            if(!data){lv_fw_recorder_unlock();return DK_LIVE_E_LOAD;}
            for(uint32_t j=0;j<n/2u;j++){
                ex_page[dest/2u+j]=(uint32_t)data[4*j]|((uint32_t)data[4*j+2]<<16);
                ex_right[dest/2u+j]=(uint32_t)data[4*j+1]|((uint32_t)data[4*j+3]<<16);
            }
            if(n&1u){
                ex_page[(dest+n-1)/2]=data[2*n-2];
                ex_right[(dest+n-1)/2]=data[2*n-1];
            }
            lv_fw_recorder_unlock();
            dest+=n;at+=n;
        }
        for(uint32_t k=(dest+1u)/2u;k<1024u;k++){ex_page[k]=0;ex_right[k]=0;}
        if(!current(op))return DK_LIVE_CANCELLED;
        lv_fw_sample_page(off/4096u+page,ex_page,1);
        if(!current(op))return DK_LIVE_CANCELLED;
        lv_fw_sample_page(off/4096u+pages+page,ex_right,1);
    }
    if(at!=t->frames)return DK_LIVE_E_LOAD;
    if(!begin_commit(op))return DK_LIVE_CANCELLED;
    for(uint32_t j=0;j<1024u;j++)ex_page[j]=0;
    ex_page[0]=LV_DSP_POOL_BASE+off+32u;
    ex_page[1]=ex_page[0]+size/2u;
    ex_page[2]=t->frames;
    ex_page[3]=48000;
    ex_page[4]=1;
    ex_page[5]=off+32u;
    ex_page[6]=off+32u+size/2u;
    ex_page[7]=op->target;
    EX_Q[9]=EX_Q[4];
    lv_fw_sample_page(0x534b4431u,ex_page,1);
    if(!current(op))return DK_LIVE_CANCELLED;
    t->state=LV_READY;
    live_state.live[op->target]=op->generation+1u;
    ++live_state.publications;
    return 0;
}

static int32_t capture_step(uint8_t *context)
{
    struct lv_operation *op = (struct lv_operation *)context;
    struct lv_take *take = &live_state.takes[op->generation];
    op->running = 1;
    __asm__ volatile("" ::: "memory");
    int32_t result = current(op) ? copy_recording(op, take) : DK_LIVE_CANCELLED;
    if(!result && current(op)) result=ex_write(op,take);
    if (!current(op) && !result)
        result = DK_LIVE_CANCELLED;
    if (take->source) {
        lv_fw_free(take->source);
        take->source = 0;
    }
    if(result)take->state=take->extent?LV_QUARANTINED:LV_UNUSED;
    op->result = result;
    op->complete = 1;
    __asm__ volatile("" ::: "memory");
    op->running = 0;
    return 0;
}

static int32_t slot_work_begin(struct lv_operation *op)
{
    if(op->kind==LV_CAPTURE)return 0;
    const dkslots_lease *alias =
        op->kind == LV_CAPTURE ? &live_slots[op->target] : &frozen_slots[op->snapshot.index];
    if (dkslots_begin(alias, 0))
        return DK_LIVE_E_RESERVED;
    if (op->kind == LV_CAPTURE && dkslots_begin(&live_state.takes[op->generation].lease, 0)) {
        dkslots_end(alias);
        return DK_LIVE_E_RESERVED;
    }
    op->slot_work = 1;
    return 0;
}
static void slot_work_end(struct lv_operation *op)
{
    if (!op->slot_work)
        return;
    const dkslots_lease *alias =
        op->kind == LV_CAPTURE ? &live_slots[op->target] : &frozen_slots[op->snapshot.index];
    if (op->kind == LV_CAPTURE)
        dkslots_end(&live_state.takes[op->generation].lease);
    dkslots_end(alias);
    op->slot_work = 0;
}
static void capture_done(uint8_t *context, int32_t status)
{
    struct lv_operation *op = (struct lv_operation *)context;
    slot_work_end(op);
    op->job = 0;
    if (op->epoch == live_state.epoch) {
        /* Automatic cancellation retains its typed cause through worker drain.
           A new capture always clears last during admission. */
        live_state.last = op->cancel || status == -80
                              ? (live_state.last < 0 ? live_state.last : DK_LIVE_CANCELLED)
                          : op->result ? op->result
                                       : DK_LIVE_DONE;
        lv_fw_recorder_discard(op->capture.controller);
        lv_restore_settings();
        live_state.phase = LV_IDLE;
    } else if (post_clear_pending) {
        lv_restore_settings();
        finish_clear();
    }
}

static int32_t discard(void)
{
    if (sb_active()) { sb_abort(DK_LIVE_CANCELLED); return 0; }
    struct lv_operation *op = &live_state.operation;
    if (live_state.phase == LV_IDLE)
        return 0;
    if (sb_pin_releasing())
        return DK_LIVE_E_DRAINING;
    if (op->commit_started && op->epoch == live_state.epoch && !op->cancel)
        return DK_LIVE_E_DRAINING;
    op->cancel = 1;
    if (op->job) {
        live_state.phase = LV_DRAINING;
        return 0;
    }
    /* Pinning never borrows the stock recorder. During a project clear
     * the old capture controller may no longer belong to this session. */
    if (op->kind == LV_FREEZE) {
        sb_pin_invalidate();
        live_state.phase = LV_DRAINING;
        return 0;
    }
    lv_fw_recorder_discard(op->capture.controller);
    lv_restore_settings();
    live_state.takes[op->generation].state = LV_QUARANTINED;
    live_state.phase = LV_IDLE;
    live_state.last = DK_LIVE_CANCELLED;
    return 0;
}

static void fail_capture(int32_t result)
{
    discard();
    live_state.last = result;
}

static int32_t freeze_step(uint8_t *context)
{
    struct lv_operation *op = (struct lv_operation *)context;
    struct lv_take *take = &live_state.takes[op->generation];
    op->running = 1;
    __asm__ volatile("" ::: "memory");
    int32_t result = DK_LIVE_CANCELLED;
    if (take->state == LV_READY && begin_commit(op))
        result = dk_fw_samples_loader_load(take->key, frozen_slots[op->snapshot.index].slot) == 0
                     ? 0
                     : DK_LIVE_E_LOAD;
    if (!result && current(op)) {
        live_state.snapshots[op->snapshot.index].origin = take->origin;
        live_state.snapshots[op->snapshot.index].generation = op->generation + 1u;
    } else if (!result) {
        dk_fw_samples_slot_release(frozen_slots[op->snapshot.index].slot);
        lv_fw_slot_clear(frozen_slots[op->snapshot.index].slot);
        result = DK_LIVE_CANCELLED;
    }
    op->result = result;
    op->complete = 1;
    __asm__ volatile("" ::: "memory");
    op->running = 0;
    return 0;
}

static void freeze_done(uint8_t *context, int32_t status)
{
    struct lv_operation *op = (struct lv_operation *)context;
    slot_work_end(op);
    op->job = 0;
    if (op->epoch == live_state.epoch) {
        live_state.last = op->cancel || status == -80 ? DK_LIVE_CANCELLED
                          : op->result                ? op->result
                                                      : DK_LIVE_DONE;
        live_state.phase = LV_IDLE;
    } else if (post_clear_pending) {
        finish_clear();
    }
}

int32_t lv_freeze(uint32_t target)
{
#if SB_PROJECT_RESIDENCY
    if (!sb_persist_editable(*LV_ACTIVE_KIT))
        return DK_LIVE_E_RESERVED;
#endif
    struct lv_operation *op = &live_state.operation;
    if (live_state.phase != LV_IDLE)
        return DK_LIVE_E_RECORDING;
    if (target >= LV_BUFFERS)
        return DK_LIVE_E_ARGUMENT;
    uint32_t live = live_state.live[target];
    if (!live)
        return DK_LIVE_E_EMPTY;
    if (live > LV_GENERATIONS) return DK_LIVE_E_STALE;
    if (!live_state.takes[live - 1u].slot) return sb_pin_start(target);
    if (lv_validate_take(&live_state.takes[live - 1u]))
        return DK_LIVE_E_STALE;
    if (live_state.snapshots_issued == LV_SNAPSHOTS)
        return DK_LIVE_E_SNAPSHOTS;
    if (live_state.next_operation >= 0x7ffffffeu || live_state.epoch >= 0x7ffffffeu)
        return DK_LIVE_E_IDENTITIES;
    int32_t reserved = reserve_snapshot(live_state.snapshots_issued);
    if (reserved < 0)
        return reserved;
    op->id = live_state.next_operation++;
    op->epoch = live_state.epoch;
    op->generation = live - 1u;
    op->target = target;
    op->cancel = op->complete = op->running = 0;
    op->commit_started = 0;
    op->kind = LV_FREEZE;
    op->snapshot.index = live_state.snapshots_issued++;
    op->result = DK_LIVE_OK;
    live_state.phase = LV_FINISHING;
    op->job = slot_work_begin(op) ? 0
                                  : (uint32_t)dkrt_job_post((uintptr_t)freeze_step,
                                                            (uintptr_t)freeze_done, (uint8_t *)op);
    if ((int32_t)op->job <= 0) {
        slot_work_end(op);
        op->job = 0;
        live_state.phase = LV_IDLE;
        return DK_LIVE_E_LOAD;
    }
    return (int32_t)op->id;
}

#include "track-assignment.inc"

int32_t lv_finish(void)
{
    if (live_state.phase != LV_RECORDING)
        return DK_LIVE_E_CONTEXT;
    live_state.operation.capture.finish = 1;
    return 0;
}

int32_t lv_cancel(void)
{
    return discard();
}

/* Inform the panel without reserving memory. Admission still rechecks
 * ownership and the allocator under their normal guards. */
uint32_t lv_record_wait(void)
{
    if (!sb_available()) return DK_LIVE_WAIT_PROJECT;
#if SB_PROJECT_RESIDENCY
    if (!sb_persist_editable(*LV_ACTIVE_KIT)) return DK_LIVE_WAIT_PROJECT;
#endif
    return ex_busy() ? DK_LIVE_WAIT_SAMPLES : DK_LIVE_AVAILABLE;
}

int32_t lv_record(uint32_t target, const struct lv_settings *settings, uint32_t step)
{
#if SB_PROJECT_RESIDENCY
    if (!sb_persist_editable(*LV_ACTIVE_KIT))
        return DK_LIVE_E_RESERVED;
#endif
    if (!settings || target >= LV_BUFFERS)
        return DK_LIVE_E_ARGUMENT;
    if (!sb_available()) return DK_LIVE_E_CONTEXT;
    if (settings->source > DK_LIVE_SOURCE_EXT || settings->channel > 3u || settings->monitor)
        return DK_LIVE_E_FORMAT;
    if (live_state.phase != LV_IDLE)
        return DK_LIVE_E_RECORDING;
    struct lv_operation *op = &live_state.operation;
    uint32_t controller = lv_fw_recorder_controller();
    if (!controller)
        return DK_LIVE_E_CONTEXT;
    uint32_t recorder_state = lv_fw_recorder_state(controller);
    if (recorder_state)
        return recorder_state == 2 ? DK_LIVE_E_RECORDING : DK_LIVE_E_RECORDER_IN_USE;
    uint32_t w = wrapper();
    if (!w)
        return DK_LIVE_E_CONTEXT;
    uint32_t playing = lv_fw_playing();
    struct lv_clock_sample clock;
    if (settings->start == DK_LIVE_START_STEP) {
        if (playing != 1)
            return DK_LIVE_E_STEP_STOPPED;
        lv_clock_sample(&clock);
        if (!clock.valid)
            return DK_LIVE_E_CLOCK;
        if (step > clock.length)
            return DK_LIVE_E_STEP_RANGE;
    }
    int32_t reservation = lv_reserve_row(target);
    if (reservation < 0)
        return reservation;
    if (playing && !settings->start && !lv_clock_available())
        return DK_LIVE_E_CLOCK;
    int32_t result=lv_prepare(target,settings,lv_fw_tempo(),playing);
    if(result<0){live_state.last=result;return result;}
    op->capture.controller = controller;
    op->capture.wrapper = w;
    op->capture.project = project();
    if (settings->start == DK_LIVE_START_STEP) {
        op->capture.clock_epoch = clock.epoch;
        lv_arm_step(&op->cue, step, &clock);
    } else {
        op->capture.clock_epoch = lv_clock_epoch();
        op->capture.start_bar = lv_clock_serial();
    }
    return sb_arm(op);
}

void live_tick(void)
{
    lv_init();
    finish_clear();
    if (sb_active()) {
        sb_tick(project(), wrapper());
#if SB_PROJECT_RESIDENCY
        if (post_clear_pending)
            live_state.phase = LV_DRAINING;
#endif
        return;
    }
    if(!post_clear_pending)retire_tick();
    if (post_clear_pending || sb_pin_tick())
        return;
    struct lv_operation *op = &live_state.operation;
    if (live_state.phase != LV_ARMED && live_state.phase != LV_RECORDING &&
        live_state.phase != LV_FINISHING)
        return;
    if (op->cancel) {
        discard();
        return;
    }
    if (op->kind == LV_FREEZE)
        return;
    if (op->epoch != live_state.epoch || project() != op->capture.project ||
        wrapper() != op->capture.wrapper) {
        discard();
        return;
    }
    if (lv_fw_tempo() != op->capture.tempo) {
        fail_capture(DK_LIVE_E_TEMPO);
        return;
    }
    if (lv_fw_playing() != op->capture.playing) {
        fail_capture(DK_LIVE_E_CONTEXT);
        return;
    }
    if (live_state.phase == LV_ARMED) {
        if (op->capture.settings.start == DK_LIVE_START_STEP) {
            struct lv_clock_sample clock;
            lv_clock_sample(&clock);
            int32_t due = lv_step_due(op, &clock);
            if (due < 0)
                fail_capture(due);
            if (due <= 0)
                return;
        } else {
            if (!lv_clock_available() || lv_clock_epoch() != op->capture.clock_epoch) {
                fail_capture(DK_LIVE_E_CLOCK);
                return;
            }
            uint32_t serial = lv_clock_serial();
            if (serial == op->capture.start_bar)
                return;
            if (serial != op->capture.start_bar + 1u) {
                fail_capture(DK_LIVE_E_CLOCK);
                return;
            }
        }
        lv_fw_recorder_start(op->capture.controller);
        live_state.phase = LV_RECORDING;
    }
    if (live_state.phase == LV_RECORDING) {
        uint32_t state = lv_fw_recorder_state(op->capture.controller);
        if (state == 2 && (op->capture.finish ||
                           lv_fw_recorder_count(op->capture.controller) >= op->capture.frames)) {
            lv_fw_recorder_stop(op->capture.controller);
            live_state.phase = LV_FINISHING;
        } else if (state == 3 || state == 4)
            live_state.phase = LV_FINISHING;
        else if (state != 2) {
            discard();
            return;
        }
    }
    if (live_state.phase == LV_FINISHING && !op->job &&
        lv_fw_recorder_state(op->capture.controller) == 4) {
        op->job = slot_work_begin(op)
                      ? 0
                      : (uint32_t)dkrt_job_post((uintptr_t)capture_step, (uintptr_t)capture_done,
                                                (uint8_t *)op);
        if ((int32_t)op->job <= 0) {
            slot_work_end(op);
            op->job = 0;
            fail_capture(DK_LIVE_E_LOAD);
        }
    }
}

static void pool_quiesce(void *context)
{
    (void)context;
    lv_init();
#if SB_PROJECT_RESIDENCY
    transition_begin();
#else
    sb_persist_close();
    sb_close();
    /* Queued old work checks the invalidated epoch before any I/O. Running
       native work publishes its drain flag itself, without a UI callback. */
    live_state.operation.cancel = 1;
    discard();
    lv_restore_settings();
    lv_invalidate();
    live_state.phase = LV_DRAINING;
#endif
    dkslots_close();
    while (live_state.operation.running || sb_restore_running())
        dk_fw_rtos_sleep_us(1000);
    lv_export_quiesce();
    lv_preview_quiesce();
    /* Broker reset is deferred until all old native jobs have completed. */
#if !SB_PROJECT_RESIDENCY
    post_clear_pending = 1;
#endif
}

static void pool_cleared(void *context)
{
    (void)context;
#if SB_PROJECT_RESIDENCY
    transition_cleared();
#endif
    finish_clear();
}

int32_t lv_attach_pool(void)
{
    static const dkpool_lifecycle participant = {pool_quiesce, pool_cleared, 0};
    return dkpool_lifecycle_register(&participant);
}
