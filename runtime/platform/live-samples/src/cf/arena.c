/* DT2 OS 1.17, emulator. Stock records occupy the bottom of the arena.
 * Sketchbook packs aligned mono or stereo blocks from the top, reusing holes
 * only after the DSP and CPU have both released their references. */
#include "arena.h"
#include "pin.h"
#include "port.h"
#include "runtime-bridge.h"

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("no-jump-tables", "no-tree-switch-conversion",                                \
                     "no-tree-loop-distribute-patterns")
#endif

extern uint32_t dkrt_irq_mask(void);
extern void dkrt_irq_restore(uint32_t);
#define EX_BYTES LV_POOL_BYTES
/* Zero is a valid floor when no stock headroom remains. */
static volatile uint32_t ex_floor = EX_BYTES;
static volatile uint32_t ex_loading, ex_reserving;
int ex_busy(void) { return ex_loading || ex_reserving; }
#if SB_PROJECT_RESIDENCY
/* One-based generation links, ordered from high to low addresses. Entry
 * zero joins the two ends, so it also describes an empty pool at boot. */
_Static_assert(LV_GENERATIONS <= UINT16_MAX, "generation links");
static struct {
    uint16_t above, below, unlink_token;
} ex_order[LV_GENERATIONS + 1u];
#endif
/* Host tests replace the native address only. They still parse 52-byte records. */
#ifndef LV_ARENA_VECTOR
#include "dk_fw_samples.h"
static uint32_t literal(const uint8_t *site)
{
    __asm__("" : "+r"(site));
    return *(const volatile uint32_t *)site;
}
#define LV_ARENA_VECTOR ((const uintptr_t *)literal(&dk_fw_samples_record_vector))
#endif
/* Offsets in records include 1024 bytes of bias. Check before adding any
 * extent, including on the path that builds a DSP retirement request. */
static int valid_extent(uint32_t block, uint32_t bytes)
{
    if (block < 1024u || !bytes || bytes > EX_BYTES)
        return 0;
    uint32_t start = block - 1024u;
    return ((start | bytes) & 8191u) == 0 && start <= EX_BYTES - bytes;
}

/* OS 1.17 shares an exact four-word key before allocating. For a new
 * sample it tries the recorded gaps first, then the tail. Always validate
 * the entire native vector even after finding a usable record. */
struct native_space {
    uint32_t gap, shared;
};

static uint32_t ex_high(const uint32_t *key, struct native_space *space)
{
    const volatile uintptr_t *v = LV_ARENA_VECTOR;
    if (!v)
        return EX_BYTES;
    uintptr_t begin = v[0], end = v[1];
    if (end < begin || (begin & 3u) || (!begin && end) || (end - begin) % 52u ||
        (end - begin) / 52u > 1024u)
        return EX_BYTES;
    /* OS 1.17 appends after the final record and inserts gaps in address order. */
    uint32_t high = 0;
    for (uintptr_t p = begin; p < end; p += 52u) {
        const volatile uint32_t *r = (const volatile uint32_t *)p;
        uint32_t block = r[4], bytes = r[5], gap = r[6];
        if (!valid_extent(block, bytes) || block - 1024u < high || (gap & 8191u) ||
            gap > block - 1024u - high)
            return EX_BYTES;
        if (space) {
            if (gap > space->gap)
                space->gap = gap;
            if (r[0] == key[0] && r[1] == key[1] && r[2] == key[2] && r[3] == key[3])
                space->shared = bytes;
        }
        high = block - 1024u + bytes;
    }
    return high;
}

static uint32_t ex_fit(uint32_t size, uint32_t floor, uint32_t high)
{
    if (!size || (size & 8191u) || floor > EX_BYTES || size > floor || floor - size < high)
        return 0;
    return 1;
}
static int32_t end_reservation(int32_t status)
{
    uint32_t s = dkrt_irq_mask();
    ex_reserving = 0;
    dkrt_irq_restore(s);
    return status;
}

static int32_t grab(struct lv_take *t, uint32_t size, int32_t contention)
{
    uint32_t s = dkrt_irq_mask();
    if (ex_loading || ex_reserving) {
        dkrt_irq_restore(s);
        return contention;
    }
    if (!t || t->state != LV_STAGING || t->extent || t->epoch != live_state.epoch) {
        dkrt_irq_restore(s);
        return DK_LIVE_E_RESERVED;
    }
#if SB_PROJECT_RESIDENCY
    if (live_state.phase == LV_DRAINING) {
        dkrt_irq_restore(s);
        return DK_LIVE_E_DRAINING;
    }
#endif
    uint32_t epoch = t->epoch, token = t->token;
    ex_reserving = 1;
    dkrt_irq_restore(s);
#if SB_PROJECT_RESIDENCY
    EX_Q[EX_REQUEST_BYTES] = 0;
#endif
    uint32_t high = ex_high(0, 0), floor = EX_BYTES, retained = EX_BYTES;
    uint32_t count = 0, total = 0;
#if SB_PROJECT_RESIDENCY
    /* Validate the entire chain even after finding a fit. Reservation
     * excludes competing inserts, removals and stock loads during the scan. */
    uint32_t id = (uint32_t)(t - live_state.takes) + 1u;
    if (!id || id > LV_GENERATIONS || !size || size > EX_BYTES || (size & 8191u))
        return end_reservation(DK_LIVE_E_RAM);
    uint32_t previous = 0, above = 0, largest = 0;
    for (uint32_t n = ex_order[0].below; n; n = ex_order[n].below) {
        if (n > LV_GENERATIONS || n == id || ex_order[n].above != previous ||
            ++count > LV_GENERATIONS)
            return end_reservation(DK_LIVE_E_RESERVED);
        const struct lv_take *a = &live_state.takes[n - 1u];
        if (a->state == LV_UNUSED || a->epoch != epoch || !valid_extent(a->block_start, a->extent))
            return end_reservation(DK_LIVE_E_RAM);
        uint32_t lo = a->block_start - 1024u;
        if (lo < high || lo + a->extent > retained)
            return end_reservation(DK_LIVE_E_RAM);
        /* Before a fit, floor follows retained down the chain. After a
         * fit, floor stays at the top of the chosen hole. Count only the
         * unused part of that hole, and every other gap in full. */
        uint32_t gap = retained - lo - a->extent;
        if (lo + a->extent + size > floor) {
            floor = lo;
            above = n;
        } else if (floor == retained)
            gap -= size;
        if (gap > largest)
            largest = gap;
        total += a->extent;
        retained = lo;
        previous = n;
    }
    if (previous != ex_order[0].above || count != EX_Q[12] || total != EX_Q[13] ||
        retained != ex_floor)
        return end_reservation(DK_LIVE_E_RESERVED);
    /* Native gaps below the final stock record belong to the stock
     * loader. Only the space above that boundary is usable by MAIN. */
    uint32_t tail = retained - high;
    if (floor == retained && tail >= size)
        tail -= size;
    if (tail > largest)
        largest = tail;
#else
    for (uint32_t i = 0; i < LV_GENERATIONS; i++) {
        const struct lv_take *a = &live_state.takes[i];
        if (a == t || a->state == LV_UNUSED)
            continue;
        if (a->epoch != epoch || !valid_extent(a->block_start, a->extent) ||
            a->block_start - 1024u < high || a->extent > EX_BYTES - total)
            return end_reservation(DK_LIVE_E_RAM);
        if (a->block_start - 1024u < retained)
            retained = a->block_start - 1024u;
        ++count;
        total += a->extent;
    }
    /* A stock clear can erase CPU descriptors while a private reader remains.
     * Keep the old ceiling until a real DSP retirement proves otherwise. */
    if (retained != ex_floor)
        return end_reservation(DK_LIVE_E_RESERVED);
    /* Conservatively fit the whole pending extent in one hole above the last stock byte. */
    for (uint32_t j = 0; j < LV_GENERATIONS && size <= floor; j++) {
        uint32_t next = floor;
        for (uint32_t i = 0; i < LV_GENERATIONS; i++) {
            struct lv_take *a = &live_state.takes[i];
            if (a == t || a->state == LV_UNUSED || !a->extent)
                continue;
            uint32_t lo = a->block_start - 1024u;
            if (lo < floor && lo + a->extent > floor - size && lo < next)
                next = lo;
        }
        if (next == floor)
            break;
        floor = next;
    }
#endif
    s = dkrt_irq_mask();
    if (epoch != live_state.epoch || t->state != LV_STAGING || t->epoch != epoch ||
        t->token != token || t->extent) {
        ex_reserving = 0;
        dkrt_irq_restore(s);
        return DK_LIVE_E_RESERVED;
    }
    int32_t status = DK_LIVE_E_RAM;
    if (ex_fit(size, floor, high)) {
        uint32_t lo = floor - size;
        t->block_start = lo + 1024u;
        t->extent = size;
#if SB_PROJECT_RESIDENCY
        uint32_t below = ex_order[above].below;
        ex_order[id].above = above;
        ex_order[id].below = below;
        ex_order[id].unlink_token = 0;
        ex_order[above].below = ex_order[below].above = id;
#endif
        ex_floor = lo < retained ? lo : retained;
        EX_Q[12] = count + 1u;
        EX_Q[13] = total + size;
        if (EX_Q[14] < total + size)
            EX_Q[14] = total + size;
        EX_Q[15] = ex_floor;
        EX_Q[16] = high;
        status = 0;
    }
    ex_reserving = 0;
    dkrt_irq_restore(s);
#if SB_PROJECT_RESIDENCY
    EX_Q[EX_FREE_BYTES] = EX_BYTES - high - total - (status ? 0 : size);
    EX_Q[EX_LARGEST_GAP] = largest;
    EX_Q[EX_REQUEST_BYTES] = size;
#endif
    return status;
}

int32_t ex_grab(struct lv_take *t, uint32_t size)
{
    return grab(t, size, DK_LIVE_E_RESERVED);
}

#if SB_PROJECT_RESIDENCY
int32_t ex_grab_restore(struct lv_take *t, uint32_t size)
{
    return grab(t, size, EX_RESTORE_BUSY);
}
#endif

/* The native resolver accepts a matching identity with stale size (status 2).
 * Re-read the same canonical key the loader uses before admitting any growth.
 * Keep metadata access outside the IRQ mask. The stock worker must serialize
 * changes to the resource until the loader finishes. */
extern int32_t live_resource_resolve(const uint32_t *, uint32_t *);
extern int32_t live_resource_key(uint32_t, uint32_t *);

static int stock_fits(const uint32_t *key, uint32_t *resolved)
{
    uint32_t id;
    if (!key || !key[2] || key[2] > EX_BYTES || live_resource_resolve(key, &id) <= 0 ||
        live_resource_key(id, resolved) || resolved[0] != id || !resolved[2] ||
        resolved[2] > EX_BYTES)
        return 0;
    uint32_t size = (resolved[2] + 8207u) & ~8191u;
    struct native_space space = {0, 0};
    uint32_t high = ex_high(resolved, &space);
    if (high > ex_floor)
        return 0;
    return size == space.shared || size <= space.gap || ex_fit(size, ex_floor, high);
}

extern int32_t original_sample_loader(const uint32_t *, uint32_t);
int32_t sb_load(const uint32_t *key, uint32_t slot)
{
    uint32_t sr = dkrt_irq_mask();
    if (ex_reserving || ex_loading) {
        ++EX_Q[18];
        dkrt_irq_restore(sr);
        return -1;
    }
    uint32_t epoch = live_state.epoch, resolved[4];
    ex_loading = 1;
    ++EX_Q[17];
    dkrt_irq_restore(sr);
    int32_t rc = -1;
    if (ex_floor == EX_BYTES)
        rc = original_sample_loader(key, slot);
    else if (stock_fits(key, resolved) && epoch == live_state.epoch)
        rc = original_sample_loader(resolved, slot);
    else
        ++EX_Q[18];
    sr = dkrt_irq_mask();
    ex_loading = 0;
    dkrt_irq_restore(sr);
    return rc;
}

/* Simulator only. Exactly one immutable retirement request may be outstanding.
   Publication and unpin never modify the retired extent, even on a lost reply. */
static uint32_t retire_page[1024] __attribute__((aligned(16)));
static volatile uint32_t retire_job;
static uint32_t retire_index, retire_serial;
#if SB_PROJECT_RESIDENCY
enum { EX_CLOSE = 0x53424452u, EX_UNLINK = 0x534c0000u };

/* A promoted recording keeps its original allocation even if its DSP
 * row differs. Keep the authorization with the allocation until ACK. */
void ex_unlink_resident(uint32_t i, uint32_t epoch, uint32_t token)
{
    if (i >= SB_RESIDENT_TAKES || !epoch || epoch != live_state.epoch || !token || token >= 0xffffu)
        return;
    uint32_t gen = live_state.resident[i];
    if (!gen || gen > LV_GENERATIONS || live_state.project_row[gen - 1u] != i + 1u)
        return;
    i = gen - 1u;
    const struct lv_take *a = &live_state.takes[i];
    if (a->epoch == epoch && a->token == token && a->state == LV_READY && a->exported && !a->slot &&
        !a->lease.token)
        ex_order[i + 1u].unlink_token = (uint16_t)token;
}

/* Re-freezing the same still-pinned BUF can revive an unlinked file.
 * The F and/or live reference prevents a retirement from starting. */
void ex_relink_resident(uint32_t index)
{
    uint32_t gen = index < SB_RESIDENT_TAKES ? live_state.resident[index] : 0;
    if (gen && gen <= LV_GENERATIONS && retire_index != gen &&
        live_state.project_row[gen - 1u] == index + 1u)
        ex_order[gen].unlink_token = 0;
}

static uint32_t retire_kind(uint32_t i)
{
    uint32_t row = live_state.project_row[i];
    return ex_order[i + 1u].unlink_token && row && row <= SB_RESIDENT_TAKES &&
                   live_state.resident[row - 1u] == i + 1u
               ? EX_UNLINK | (row - 1u)
               : 0;
}
#endif

static int can_retire(uint32_t i)
{
    const struct lv_take *a = &live_state.takes[i];
    if (sb_pin_held(i) || !a->token || !valid_extent(a->block_start, a->extent) ||
        a->state != LV_READY || a->epoch != live_state.epoch || a->preview_leases ||
        a->export_leases)
        return 0;
#if SB_PROJECT_RESIDENCY
    if (retire_kind(i)) {
        if (ex_order[i + 1u].unlink_token != a->token || !a->exported ||
            a->slot || a->lease.token)
            return 0;
    } else if (a->exported)
        return 0;
#else
    if (a->exported)
        return 0;
#endif
    for (uint32_t n = 0; n < LV_BUFFERS; ++n)
        if (live_state.live[n] == i + 1u)
            return 0;
    for (uint32_t n = 0; n < LV_SNAPSHOTS; ++n)
        if (live_state.snapshots[n].generation == i + 1u)
            return 0;
    return 1;
}
#if SB_PROJECT_RESIDENCY
static int draining(void)
{
    const struct lv_operation *op = &live_state.operation;
    return live_state.phase == LV_DRAINING && live_state.project_clears && live_state.epoch &&
           !op->job && !op->running && !op->slot_work;
}

/* All producers have stopped. Even aborted or partially restored buffers
 * need the same positive DSP proof as a fully published recording. */
static int can_drain(uint32_t i)
{
    const struct lv_take *a = &live_state.takes[i];
    return draining() && a->state != LV_UNUSED && a->token && a->token < 0xffffu && a->epoch &&
           a->epoch < live_state.epoch && !a->export_leases && !a->preview_leases &&
           !a->lease.token && !a->slot && valid_extent(a->block_start, a->extent);
}

/* Verify the address and both neighboring links before sending and again
 * under the interrupt mask before unlinking. Never scan the pool here. */
static int ordered(uint32_t id)
{
    uint32_t above = ex_order[id].above, below = ex_order[id].below;
    if (above > LV_GENERATIONS || below > LV_GENERATIONS || ex_order[above].below != id ||
        ex_order[below].above != id || !EX_Q[12])
        return 0;
    const struct lv_take *a = &live_state.takes[id - 1u];
    uint32_t lo = a->block_start - 1024u;
    /* Never drop the last fence on a partial or inconsistent index. */
    if ((!above && !below) != (EX_Q[12] == 1u) || (!above && !below && EX_Q[13] != a->extent) ||
        a->extent > EX_Q[13] || lo < ex_floor || (!below && lo != ex_floor))
        return 0;
    if (above) {
        const struct lv_take *up = &live_state.takes[above - 1u];
        if (!valid_extent(up->block_start, up->extent) || up->block_start - 1024u < lo + a->extent)
            return 0;
    }
    if (below) {
        const struct lv_take *down = &live_state.takes[below - 1u];
        if (!valid_extent(down->block_start, down->extent) ||
            down->block_start - 1024u + down->extent > lo)
            return 0;
    }
    return 1;
}

static int eligible(uint32_t i, uint32_t kind)
{
    return (kind == EX_CLOSE ? can_drain(i) : kind == retire_kind(i) && can_retire(i)) &&
           ordered(i + 1u);
}
#endif

/* A reply for an older address range must never authorize freeing the
 * current block, even if the table index, token and epoch still match. */
static int same_retirement(uint32_t i)
{
    const struct lv_take *a = &live_state.takes[i];
#if SB_PROJECT_RESIDENCY
    return eligible(i, retire_page[5]) &&
#else
    return can_retire(i) &&
#endif
           a->epoch == retire_page[1] && a->token == retire_page[2] &&
           LV_DSP_POOL_BASE + (a->block_start - 1024u) == retire_page[3] &&
           a->extent == retire_page[4] - retire_page[3];
}

static int32_t retire_send(uint8_t *ctx __attribute__((unused)))
{
    if (!retire_index || !same_retirement(retire_index - 1u))
        return -1;
    lv_fw_sample_page(0x534b4433u, retire_page, 1);
    return 0;
}
static void retire_sent(uint8_t *ctx __attribute__((unused)), int32_t rc)
{
    if (rc) {
        ++EX_Q[45];
        retire_index = 0;
        EX_Q[40] = 0;
    }
    retire_job = 0;
}
#if SB_PROJECT_RESIDENCY
static void retire_advance(uint32_t kind)
{
    /* The worker still owns its page until retire_sent. An old ordinary
     * request may have lost its reply. Supersede it with a fresh serial,
     * keeping its extent reserved until the new proof arrives. */
    if (retire_job || ex_loading || ex_reserving)
        return;
    if (retire_index && (retire_page[5] == EX_CLOSE) != (kind == EX_CLOSE)) {
        if (kind != EX_CLOSE)
            return;
        retire_index = EX_Q[40] = 0;
    }
#else
void retire_tick(void)
{
    if (live_state.phase != LV_IDLE || retire_job)
        return;
#endif
    if (retire_index) {
#if !SB_PROJECT_RESIDENCY
        if (retire_page[1] != live_state.epoch)
            return;
#endif
        uint32_t i = retire_index - 1u;
        uint32_t sr = dkrt_irq_mask();
        struct lv_take *a = &live_state.takes[i];
        uint32_t match = EX_Q[32] == retire_serial && EX_Q[33] == a->epoch &&
                         EX_Q[34] == a->token && EX_Q[35] == retire_page[3] &&
                         EX_Q[36] == retire_page[4] && EX_Q[37] == retire_serial &&
                         EX_Q[4] != EX_Q[43] && !ex_reserving && !ex_loading && same_retirement(i);
        if (!match) {
            dkrt_irq_restore(sr);
            return;
        }
        EX_Q[41] = a->token;
        EX_Q[42] = a->extent;
#if SB_PROJECT_RESIDENCY
        uint32_t above = ex_order[retire_index].above, below = ex_order[retire_index].below;
        ex_order[above].below = below;
        ex_order[below].above = above;
        ex_order[retire_index].above = ex_order[retire_index].below = 0;
        ex_order[retire_index].unlink_token = 0;
        uint32_t row = live_state.project_row[i];
        if (row && row <= SB_RESIDENT_TAKES && live_state.resident[row - 1u] == i + 1u)
            live_state.resident[row - 1u] = 0;
        live_state.project_row[i] = 0;
        if (!below)
            ex_floor = above ? live_state.takes[above - 1u].block_start - 1024u : EX_BYTES;
        --EX_Q[12];
        EX_Q[13] -= a->extent;
        EX_Q[15] = ex_floor;
        a->state = LV_UNUSED;
        a->extent = a->block_start = 0;
#else
        a->state = LV_UNUSED;
        a->extent = 0;
        a->block_start = 0;
        uint32_t floor = EX_BYTES, n = 0, size = 0;
        for (uint32_t j = 0; j < LV_GENERATIONS; j++) {
            const struct lv_take *b = &live_state.takes[j];
            if (!b->extent || b->state == LV_UNUSED)
                continue;
            ++n;
            size += b->extent;
            if (b->block_start - 1024u < floor)
                floor = b->block_start - 1024u;
        }
        ex_floor = floor;
        EX_Q[12] = n;
        EX_Q[13] = size;
        EX_Q[15] = floor;
#endif
        ++EX_Q[10];
        EX_Q[44] += EX_Q[38];
        EX_Q[47] += EX_Q[39];
        retire_index = 0;
        EX_Q[40] = 0;
        dkrt_irq_restore(sr);
    }
    if (retire_serial >= 0x7ffffffeu)
        return;
#if SB_PROJECT_RESIDENCY
    /* Release the lowest extent first so each confirmation immediately
     * increases the safe upper bound for the native sample loader. */
    uint32_t limit = kind == EX_CLOSE ? ex_order[0].above : LV_GENERATIONS;
    if (!limit || limit > LV_GENERATIONS)
        return;
    uint32_t first = kind == EX_CLOSE ? limit - 1u : 0;
    for (uint32_t i = first; i < limit; ++i) {
        uint32_t request = kind == EX_CLOSE ? EX_CLOSE : retire_kind(i);
        if (!eligible(i, request))
            continue;
        retire_page[5] = request;
#else
    for (uint32_t i = 0; i < LV_GENERATIONS; i++) {
        if (!can_retire(i))
            continue;
#endif
        const struct lv_take *a = &live_state.takes[i];
        retire_page[0] = ++retire_serial;
        retire_page[1] = a->epoch;
        retire_page[2] = a->token;
        retire_page[3] = LV_DSP_POOL_BASE + a->block_start - 1024u;
        retire_page[4] = retire_page[3] + a->extent;
        retire_index = i + 1u;
        EX_Q[40] = retire_serial;
        EX_Q[43] = EX_Q[4];
        retire_job = 1;
        if ((int32_t)dkrt_job_post((uintptr_t)retire_send, (uintptr_t)retire_sent,
                                   (uint8_t *)retire_page) <= 0) {
            retire_job = 0;
            retire_index = 0;
            EX_Q[40] = 0;
            ++EX_Q[45];
        }
        return;
    }
}

#if SB_PROJECT_RESIDENCY
void retire_tick(void)
{
    if (live_state.phase == LV_IDLE)
        retire_advance(0);
}

int ex_project_drain(void)
{
    if (!draining())
        return 0;
    retire_advance(EX_CLOSE);
    if (retire_index || retire_job || ex_loading || ex_reserving || ex_order[0].above ||
        ex_order[0].below || EX_Q[12] || EX_Q[13] || ex_floor != EX_BYTES)
        return 0;
    /* A missing index is not evidence of a free block. This final check
     * runs only once the chain is empty, with interrupts enabled. */
    for (uint32_t i = 0; i < LV_GENERATIONS; ++i) {
        const struct lv_take *a = &live_state.takes[i];
        if (a->extent || a->block_start || a->export_leases || a->preview_leases || a->lease.token)
            return 0;
    }
    return draining() && !retire_job && !ex_loading && !ex_reserving;
}
#endif
