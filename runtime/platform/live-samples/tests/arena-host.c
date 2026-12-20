/* Exercise the production ownership logic with synthetic stock records and DSP replies. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
static uintptr_t stock_vector[2];
#define LV_ARENA_VECTOR stock_vector
#include "../src/cf/arena.c"

#include "../src/cf/core.c"
#include "project-directory.h"

static uint16_t project_hold[LV_GENERATIONS];
int sb_pin_held(uint32_t i)
{
    assert(i < LV_GENERATIONS);
    return project_hold[i] != 0;
}
static uint32_t records[10][13];
static uint32_t masked, posts, loads, sent[5], failed, cases;

static uint32_t resolved[4], native_call[4], reload, invalid, resolves, changed_size;

int32_t live_resource_resolve(const uint32_t *key, uint32_t *out)
{
    assert(!masked && ex_loading && key && out);
    ++resolves;
    if (invalid == 1)
        return -1;
    memcpy(resolved, key, sizeof(resolved));
    *out = key[0];
    if (reload == 2) {
        reload = 0;
        lv_invalidate();
    }
    if (changed_size) {
        resolved[2] = changed_size;
        return 2;
    }
    return 1;
}

int32_t live_resource_key(uint32_t id, uint32_t *out)
{
    assert(!masked && ex_loading && id == resolved[0]);
    if (invalid == 2)
        return -1;
    memcpy(out, resolved, sizeof(resolved));
    return 0;
}

uint32_t dkrt_irq_mask(void)
{
    assert(!masked);
    masked = 1;
    return 0;
}
void dkrt_irq_restore(uint32_t sr)
{
    assert(masked && !sr);
    masked = 0;
    if (reload == 1 && ex_reserving) {
        reload = 0;
        lv_invalidate();
        lv_release_session();
    }
}
int32_t original_sample_loader(const uint32_t *key, uint32_t slot)
{
    assert(!masked && key && slot);
    memcpy(native_call, key, sizeof(native_call));
    ++loads;
    return 0;
}
int32_t lv_fw_sample_page(uint32_t command, const void *page, uint32_t mode)
{
    assert(!masked && command == 0x534b4433u && mode == 1);
    memcpy(sent, page, sizeof(sent));
    return 0;
}
int32_t dkrt_job_post(uintptr_t step, uintptr_t done, uint8_t *ctx)
{
    assert(!masked);
    int32_t result = ((int32_t (*)(uint8_t *))step)(ctx);
    ((void (*)(uint8_t *, int32_t))done)(ctx, result);
    return ++posts;
}

static void reset(void)
{
    assert(!masked && !ex_reserving && !ex_loading && !retire_job);
    memset(&live_state, 0, sizeof(live_state));
    memset(records, 0, sizeof(records));
    stock_vector[0] = stock_vector[1] = (uintptr_t)records;
    live_state.epoch = 4;
    retire_serial = retire_index = loads = posts = 0;
    ex_floor = EX_BYTES;
#if SB_PROJECT_RESIDENCY
    memset(ex_order, 0, sizeof ex_order);
#endif
    reload = invalid = resolves = changed_size = 0;
}

#define PAGE_PAIR 8192u
static struct lv_take *stage(uint32_t id)
{
    struct lv_take *t = &live_state.takes[id];
    t->state = LV_STAGING;
    t->epoch = live_state.epoch;
    t->token = id + 1u;
    return t;
}
static struct lv_take *allocate(uint32_t id, uint32_t bytes)
{
    struct lv_take *t = stage(id);
    assert(!ex_grab(t, bytes));
    assert(t->extent == bytes);
    t->state = LV_READY;
    return t;
}
static void reply(void)
{
    ++EX_Q[4];
    for (unsigned i = 0; i < 5; ++i)
        EX_Q[32 + i] = sent[i];
    EX_Q[37] = sent[0];
}
static void check(int ok, const char *name)
{
    ++cases;
    if (!ok) {
        ++failed;
        fprintf(stderr, "FAIL %s\n", name);
    }
}
static void native_layout(void)
{
    reset();
#if SB_PROJECT_RESIDENCY
    struct lv_take *reader = stage(0);
    ex_loading = 1;
    check(ex_grab_restore(reader, PAGE_PAIR) == EX_RESTORE_BUSY && !reader->extent,
          "a restore can yield while stock owns the arena");
    check(ex_grab(reader, PAGE_PAIR) == DK_LIVE_E_RESERVED, "capture stays exclusive");
    ex_loading = 0;
    ex_reserving = 1;
    check(ex_grab_restore(reader, PAGE_PAIR) == EX_RESTORE_BUSY && !reader->extent,
          "a concurrent reservation also defers restore");
    ex_reserving = 0;
    check(!ex_grab_restore(reader, PAGE_PAIR) && reader->extent == PAGE_PAIR,
          "the original descriptor can resume when the lease ends");
    check(ex_grab_restore(reader, PAGE_PAIR) == DK_LIVE_E_RESERVED,
          "an invalid second allocation is a permanent refusal");
    reset();
#endif
    stock_vector[1] += 52;
    records[0][4] = 1024;
    struct lv_take *t = stage(0);
    check(ex_grab(t, PAGE_PAIR) == DK_LIVE_E_RAM && !t->extent && !EX_Q[12],
          "empty extent in a live stock record");
    reset();
    stock_vector[1] += 104;
    records[0][4] = 1024;
    records[0][5] = PAGE_PAIR * 2;
    records[1][4] = 1024 + PAGE_PAIR;
    records[1][5] = PAGE_PAIR;
    check(ex_grab(stage(0), PAGE_PAIR) == DK_LIVE_E_RAM, "overlapping stock records");
    reset();
    stock_vector[1] += 52;
    records[0][4] = 1024;
    records[0][5] = EX_BYTES - PAGE_PAIR;
    t = allocate(0, PAGE_PAIR);
    check(t->block_start == 1024 + EX_BYTES - PAGE_PAIR, "exact fit at native boundary");
    check(ex_grab(stage(1), PAGE_PAIR) == DK_LIVE_E_RAM && EX_Q[12] == 1,
          "no room for another take");
    uint32_t key[4] = {1, 1, 1104, 1};
    check(sb_load(key, 1) < 0 && !loads, "refuse stock growth across live take");
    records[0][5] -= PAGE_PAIR;
    check(!sb_load(key, 1) && loads == 1, "allow exact native growth to private boundary");
    records[0][5] = UINT32_MAX;
    check(sb_load(key, 1) < 0 && loads == 1, "overflowing stock extent");
    reset();
    stock_vector[1] += 51;
    check(ex_grab(stage(0), PAGE_PAIR) == DK_LIVE_E_RAM, "partial native record");
}
static void retirement(void)
{
    reset();
    struct lv_take *a = allocate(0, PAGE_PAIR);
    struct lv_take *b = allocate(1, PAGE_PAIR);
    live_state.live[0] = 2;
    a->export_leases = 1;
    retire_tick();
    check(!posts, "protected during export");
    a->export_leases = 0;
    retire_tick();
    assert(posts == 1);
    reply();
    uint32_t old = a->block_start;
    a->block_start -= 2 * PAGE_PAIR;
    retire_tick();
    check(a->state == LV_READY && EX_Q[12] == 2, "old range cannot release a moved take");
    if (a->state == LV_UNUSED)
        return;
    a->block_start = old;
    a->extent += PAGE_PAIR;
    retire_tick();
    check(a->state == LV_READY, "old range cannot release a resized take");
    a->extent -= PAGE_PAIR;
    --EX_Q[34];
    retire_tick();
    check(a->state == LV_READY, "stale token cannot release");
    reply();
    --EX_Q[33];
    retire_tick();
    check(a->state == LV_READY, "stale epoch cannot release");
    reply();
    a->preview_leases = 1;
    retire_tick();
    check(a->state == LV_READY, "recheck lease on acceptance");
    a->preview_leases = 0;
    retire_tick();
    check(a->state == LV_UNUSED && b->state == LV_READY && EX_Q[10] == 1 && EX_Q[12] == 1,
          "release only the intended take");
    check(allocate(2, PAGE_PAIR)->block_start == old, "reuse confirmed hole");
}
static void guard_edges(void)
{
    uint32_t key[4] = {1, 1, 1104, 1};
    reset();
    /* Synthetic limit case for the allocator, beyond any single UI take. */
    struct lv_take *t = allocate(0, EX_BYTES);
    check(sb_load(key, 1) < 0 && loads == 0, "zero floor is occupied");
    check(ex_grab(t, PAGE_PAIR) == DK_LIVE_E_RESERVED && t->extent == EX_BYTES,
          "reject reallocation of a live slot");
    reset();
    stock_vector[1] += 52;
    records[0][4] = 1024 + 1;
    records[0][5] = PAGE_PAIR;
    check(ex_grab(stage(0), PAGE_PAIR) == DK_LIVE_E_RAM, "unaligned native block");
    reset();
    records[0][4] = 1024;
    records[0][5] = PAGE_PAIR;
    records[1][4] = 1024 + 3 * PAGE_PAIR;
    records[1][5] = PAGE_PAIR;
    stock_vector[1] += 104;
    t = allocate(0, PAGE_PAIR);
    check(EX_Q[16] == 4 * PAGE_PAIR, "gap between native records");
    uint32_t old_block = t->block_start;
    t->block_start = 1023;
    check(ex_grab(stage(1), PAGE_PAIR) == DK_LIVE_E_RAM && EX_Q[12] == 1,
          "malformed private record prevents further allocation");
#if SB_PROJECT_RESIDENCY
    check(!EX_Q[EX_REQUEST_BYTES], "bad chain invalidates the previous space sample");
#endif
    retire_tick();
    check(!posts, "malformed retirement request withheld");
    t->block_start = old_block;
    live_state.snapshots[0].generation = 1;
    retire_tick();
    check(!posts, "snapshot keeps generation");
    live_state.snapshots[0].generation = 0;
    retire_tick();
    assert(posts == 1);
    reply();
    ++live_state.epoch;
    retire_tick();
    check(t->state == LV_READY, "project change invalidates pending confirmation");
    reset();
}

static void guarded_loads(void)
{
    uint32_t key[4] = {12, 87, 1104, 106};
    reset();
    check(sb_load(key, 3) == 0 && loads == 1 && !resolves, "stock-only path unchanged");
    reset();
    allocate(0, PAGE_PAIR);
    records[0][4] = 1024;
    records[0][5] = EX_BYTES - 2 * PAGE_PAIR;
    stock_vector[1] += 52;
    changed_size = PAGE_PAIR;
    check(sb_load(key, 3) < 0 && !loads, "resolved size plus trailer exceeds headroom");
    changed_size = UINT32_MAX;
    check(sb_load(key, 3) < 0 && !loads, "oversize resolved key cannot wrap");
    changed_size = PAGE_PAIR - 16;
    uint32_t before = loads;
    check(!sb_load(key, 3) && loads == before + 1 && native_call[2] == changed_size &&
              key[2] == 1104,
          "honor a current exact fit without mutating a stale project key");
    before = loads;
    changed_size = 0;
    invalid = 1;
    check(sb_load(key, 3) < 0 && loads == before, "unresolved key");
    invalid = 2;
    check(sb_load(key, 3) < 0 && loads == before, "metadata unavailable");
    invalid = 0;
    reload = 2;
    check(sb_load(key, 3) < 0 && loads == before, "project changed during resolution");

    reset();
    allocate(0, PAGE_PAIR);
    records[0][4] = 1024;
    records[0][5] = EX_BYTES - 2 * PAGE_PAIR;
    records[1][4] = 1024 + EX_BYTES - 2 * PAGE_PAIR;
    records[1][5] = PAGE_PAIR;
    stock_vector[1] += 104;
    memcpy(records[1], key, sizeof(key));
    check(!sb_load(key, 7) && loads == 1, "share exact native key when no tail remains");
    for (unsigned i = 0; i < 4; ++i) {
        uint32_t candidate[4];
        memcpy(candidate, key, sizeof(key));
        ++candidate[i];
        check(sb_load(candidate, 7) < 0, "near match must never take dedup path");
    }
    records[0][5] -= PAGE_PAIR;
    records[1][6] = 2 * PAGE_PAIR;
    key[0]++;
    check(sb_load(key, 3) < 0, "reject gap over inconsistent native boundary");
    records[1][6] = PAGE_PAIR - 1;
    check(sb_load(key, 3) < 0, "reject unaligned gap");
    records[1][6] = PAGE_PAIR;
    check(!sb_load(key, 3), "reuse exact interior native gap");
    records[0][4] = 1024 + PAGE_PAIR;
    records[0][6] = PAGE_PAIR;
    check(sb_load(key, 3) < 0, "bad later record invalidates early usable gap");
}

/* Independent address bitmap. A native record occupies each set page pair
 * in the 64 KiB immediately below the private floor. Compare the admission
 * decision to all possible placements, including a run at either edge. */
static void native_gaps(void)
{
    unsigned passed = 0, errors = 0;
    for (unsigned layout = 0; layout < 256; ++layout) {
        reset();
        allocate(0, PAGE_PAIR);
        uint32_t base = ex_floor - 8 * PAGE_PAIR;
        records[0][4] = 1024;
        records[0][5] = base;
        unsigned count = 1, end = 0;
        for (unsigned j = 0; j < 8; ++j) {
            if (!(layout & (1u << j)))
                continue;
            records[count][4] = 1024 + base + j * PAGE_PAIR;
            records[count][5] = PAGE_PAIR;
            records[count][6] = (j - end) * PAGE_PAIR;
            end = j + 1;
            ++count;
        }
        stock_vector[1] += count * 52;
        for (unsigned width = 1; width <= 9; ++width) {
            uint32_t key[4] = {37, 23, width * PAGE_PAIR - 16, 3};
            int fits = 0;
            for (unsigned j = 0; j + width <= 8; ++j)
                if (!(layout & (((1u << width) - 1u) << j)))
                    fits = 1;
            uint32_t before = loads;
            int rc = sb_load(key, 4);
            if ((rc == 0) != fits || loads != before + fits || ex_floor != EX_BYTES - PAGE_PAIR)
                ++errors;
            else
                ++passed;
        }
    }
    check(!errors, "all native gap and tail placements");
    printf("2304 synthetic stock admissions, %u matched, %u differed\n", passed, errors);
}

static void project_boundaries(void)
{
    reset();
    struct lv_take *t = allocate(0, PAGE_PAIR);
    retire_tick();
    assert(posts == 1);
    uint32_t old = ex_floor;
    lv_invalidate();
    lv_release_session();
    reply();
    retire_tick();
    check(t->state == LV_UNUSED && ex_floor == old && !EX_Q[10],
          "old reply after project clear cannot lift the private fence");
    uint32_t key[4] = {13, 21, old, 2};
    check(sb_load(key, 3) < 0 && !loads, "stock reload must stay below retired project memory");
    key[2] -= 16;
    check(!sb_load(key, 3) && loads == 1, "stock reload up to retained boundary");
    check(ex_grab(stage(0), PAGE_PAIR) < 0, "missing old descriptors cannot authorize reuse");

    reset();
    reload = 1;
    t = stage(0);
    check(ex_grab(t, PAGE_PAIR) < 0 && !t->extent && ex_floor == EX_BYTES && !ex_reserving,
          "clear during reservation cannot publish an orphan");
}

#if SB_PROJECT_RESIDENCY
static void drain_admissions(void)
{
    reset();
    struct lv_take *saved = allocate(0, PAGE_PAIR);
    saved->exported = 1;
    struct lv_take *partial = allocate(1, PAGE_PAIR);
    partial->state = LV_QUARANTINED;
    uint32_t native = ex_floor, key[4] = {1, 2, 1104, 4};
    records[0][4] = 1024;
    records[0][5] = native;
    stock_vector[1] += 52;
    live_state.phase = LV_DRAINING;
    check(!ex_project_drain() && !posts, "drain requires an invalidated epoch");
    lv_invalidate();
    check(!ex_project_drain() && posts == 1 && sent[2] == partial->token,
          "drain the interrupted extent first");
    check(sb_load(key, 3) < 0 && !loads, "pending reader protects the native boundary");
    reply();
    check(!ex_project_drain() && posts == 2 && ex_floor == native + PAGE_PAIR,
          "release only the proven extent to stock");
    check(!sb_load(key, 3) && loads == 1, "admit a native sample inside the proven space");
    records[0][5] += PAGE_PAIR;
    check(sb_load(key, 3) < 0 && loads == 1, "next extent still belongs to Sketchbook");
    reply();
    ++EX_Q[13];
    check(!ex_project_drain() && ex_floor == native + PAGE_PAIR,
          "an inconsistent total cannot lift the last fence");
    --EX_Q[13];
    check(ex_project_drain() && ex_floor == EX_BYTES && !EX_Q[12] && !EX_Q[13],
          "all readers finished and native growth is unrestricted");
    check(!sb_load(key, 3) && loads == 2, "native loader resumes after a full drain");
}
#endif

static uint32_t random_word(void)
{
    static uint32_t seed = 0xe3099a17u;
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

#if SB_PROJECT_RESIDENCY
static void check_space(uint64_t used, uint32_t bytes)
{
    unsigned total = 0, largest = 0, run = 0;
    for (unsigned i = 0; i < 64; ++i) {
        if (used & (UINT64_C(1) << i))
            run = 0;
        else {
            ++total;
            if (++run > largest)
                largest = run;
        }
    }
    assert(EX_Q[EX_REQUEST_BYTES] == bytes && EX_Q[EX_FREE_BYTES] == total * PAGE_PAIR &&
           EX_Q[EX_LARGEST_GAP] == largest * PAGE_PAIR);
}
#endif

/* A 64-bit bitmap models the last 64 page pairs. Native records cover everything
 * below. The oracle tries each address in order, independent of the production
 * allocator's extent search. A confirmed cancellation is unowned and must pass
 * the same DSP fence as a replaced take. */
static void pressure(void)
{
    uint32_t base = EX_BYTES - 64 * PAGE_PAIR;
    uint64_t used = 0, owned[LV_BUFFERS] = {0};
    uint32_t accepted = 0, canceled = 0, refused = 0, released = 0;
    reset();
    records[0][4] = 1024;
    records[0][5] = base;
    stock_vector[1] += 52;
    for (unsigned k = 0; k < 8192; ++k) {
        unsigned slot = random_word() % LV_BUFFERS;
        int width = (int)(random_word() % 23) + 1;
        int cancel = !(random_word() % 4);
        uint64_t bits = (UINT64_C(1) << width) - 1;
        int pos = 64 - width;
        while (pos >= 0 && ((bits << pos) & used))
            --pos;

        unsigned i = 0;
        while (i < LV_GENERATIONS && live_state.takes[i].state != LV_UNUSED)
            ++i;
        assert(i < LV_GENERATIONS);
        struct lv_take *t = stage(i);
        t->token = k + 1;
        uint32_t bytes = (uint32_t)width * PAGE_PAIR;
        int32_t rc = ex_grab(t, bytes);
#if SB_PROJECT_RESIDENCY
        check_space(pos < 0 ? used : used | (bits << pos), bytes);
#endif
        if (pos < 0) {
            assert(rc == DK_LIVE_E_RAM && !t->extent && !t->block_start);
            t->state = LV_UNUSED;
            ++refused;
            continue;
        }
        assert(!rc && t->block_start == 1024 + base + (uint32_t)pos * PAGE_PAIR);
        assert(t->extent == bytes);
        t->state = LV_READY;
        ++accepted;
        uint64_t chosen = bits << pos;
        uint64_t pending = cancel ? chosen : owned[slot];
        uint32_t pending_id = cancel ? i + 1u : live_state.live[slot];
        used |= chosen;
        if (cancel) {
            ++canceled;
        } else {
            live_state.live[slot] = i + 1u;
            owned[slot] = chosen;
        }
        uint32_t before = posts;
        retire_tick();
        if (pending) {
            assert(posts == before + 1 && retire_index == pending_id);
            uint32_t peak = EX_Q[13];
            retire_tick();
            assert(retire_index == pending_id && EX_Q[13] == peak);
            reply();
            --EX_Q[37];
            retire_tick();
            assert(retire_index == pending_id && EX_Q[13] == peak);
            reply();
            retire_tick();
            assert(!retire_index && EX_Q[10] == ++released);
            used &= ~pending;
        } else {
            assert(before == posts);
        }
        unsigned pages = 0;
        for (uint64_t b = used; b; b &= b - 1)
            ++pages;
        assert(EX_Q[13] == pages * PAGE_PAIR);
        for (unsigned j = 0; j < LV_BUFFERS; ++j) {
            uint32_t id = live_state.live[j];
            assert(!id || live_state.takes[id - 1].state == LV_READY);
        }
    }
    check(accepted && canceled && refused && released && !masked, "pressure mix");
    printf("8192 requests, %u accepted including %u cancellations, %u refused, %u releases\n",
           accepted, canceled, refused, released);
}

/* Test-only bridge between a project catalogue and the existing arena.
 * sb_pin_held stands in for the additional ownership check before retire.
 * PCM is synthetic. No stock OS, sequencer or DSP runs in this harness. */
static void project_across_patterns(void)
{
    enum { frames = 96000, extent = (frames * 4 + 80 + 8207) & ~8191, blocks = 22 };
    static struct project_directory d;
    static uint8_t pcm[blocks * extent];
    struct sb_links a = {.project = 31, .kit = 0x101, .name = "ECHO", .high_water = 16};
    for (unsigned i = 0; i < 16; ++i)
        a.files[i] = (struct sb_save_file){i + 1, frames, 123, 0, 0, "ECHO"};
    struct sb_links b = a;
    b.kit++;
    b.pattern++;
    b.files[15].pattern = 1;

    reset();
    project_start(&d, live_state.epoch, &a);
    assert(!project_index(&d, &a));
    b.name[3] = 'X';
    assert(project_index(&d, &b) == DK_LIVE_E_STALE);
    b.name[3] = 'O';
    assert(!project_index(&d, &b));
    assert(d.size == 17 && d.links[0] == 2 && d.links[15] == 1 && d.links[16] == 1);

    /* Fill the pool except for seventeen saved takes, four buffers and one
     * replacement. Allocate in reverse order so a project ID is never used
     * directly as an arena index or an audio token. */
    uint32_t base = EX_BYTES - blocks * extent;
    records[0][4] = 1024;
    records[0][5] = base;
    stock_vector[1] += sizeof records[0];
    for (unsigned i = 0; i < blocks; ++i) {
        struct lv_take *t = allocate(i, extent);
        if (i < 17) {
            unsigned id = 17 - i;
            d.token[id - 1] = t->token;
            project_hold[i] = id;
        } else if (i < 21)
            live_state.live[i - 17] = i + 1;
        else
            t->state = LV_STAGING;
        memset(pcm + (t->block_start - 1024 - base), i + 1, extent);
    }
    assert(EX_Q[12] == blocks && EX_Q[13] == sizeof pcm && ex_floor == base);
    const uint32_t key[] = {1, 2, 1104, 1};
    assert(sb_load(key, 1) < 0 && !loads);
    assert(ex_grab(stage(22), PAGE_PAIR) == DK_LIVE_E_RAM);
    live_state.takes[22].state = LV_UNUSED;

    struct project_routes active;
    assert(!project_prepare(&d, live_state.epoch, 0, 0, &active));
    assert(active.take[15] == 16);
    struct project_routes prior = active;
    uint16_t pending_token = d.token[16];
    d.token[16] = 0;
    assert(project_prepare(&d, live_state.epoch, 1, 0, &active) == DK_LIVE_E_EMPTY);
    assert(!memcmp(&active, &prior, sizeof prior));
    assert(project_prepare(&d, live_state.epoch + 1, 1, 0, &active) == DK_LIVE_E_STALE);
    assert(!memcmp(&active, &prior, sizeof prior));
    d.token[16] = pending_token;
    assert(!project_prepare(&d, live_state.epoch, 1, 0x8000, &active));
    assert(!active.take[15]); /* A native selection or lock wins. */

    for (unsigned n = 0; n < 256; ++n) {
        unsigned p = 1 - (n & 1);
        assert(!project_prepare(&d, live_state.epoch, p, 0, &active));
        for (unsigned track = 0; track < 16; ++track) {
            unsigned id = active.take[track];
            assert(id == track + 1 + (track == 15 ? p : 0));
            unsigned i = 17 - id;
            const struct lv_take *t = &live_state.takes[i];
            assert(project_hold[i] == id && t->token == d.token[id - 1]);
            assert(t->state == LV_READY && !t->slot && t->epoch == d.epoch);
            uint8_t *left = pcm + (t->block_start - 1024 - base) + 32;
            assert(left[0] == i + 1 && left[extent / 2] == i + 1);
        }
        retire_tick();
        assert(!posts && !loads && EX_Q[12] == blocks);
    }
    /* Removing the last saved link permits retirement. The old extent is
     * still occupied while a reader is draining, even after row removal. */
    struct lv_take *old = &live_state.takes[0];
    uint32_t old_block = old->block_start;
    d.routes[1].take[15] = 0;
    --d.links[16];
    assert(!d.links[16]);
    d.token[16] = 0;
    project_hold[0] = 0;
    retire_tick();
    assert(posts == 1 && sent[2] == pending_token);
    reply();
    EX_Q[34]++; /* stale acknowledgement */
    retire_tick();
    assert(old->extent && EX_Q[12] == blocks);
    assert(ex_grab(stage(22), extent) == DK_LIVE_E_RAM);
    live_state.takes[22].state = LV_UNUSED;
    reply();
    retire_tick();
    assert(!old->extent && EX_Q[12] == blocks - 1);
    assert(allocate(22, extent)->block_start == old_block);
    printf(
        "17 frozen, 4 live, 1 replacement, %u bytes. 256 full kit changes. Directory %zu bytes.\n",
        EX_Q[13], sizeof d);
}

static void test_fragmentation(void)
{
    reset();
    unsigned part = (48000u * 4 + 80 + 8207) / PAGE_PAIR;
    unsigned wanted = (96000u * 4 + 80 + 8207) / PAGE_PAIR;
    records[0][4] = 1024;
    records[0][5] = EX_BYTES - 4 * part * PAGE_PAIR;
    stock_vector[1] += 52;
    for (unsigned n = 0; n < 4; n++) {
        allocate(n, part * PAGE_PAIR);
        if (n % 2)
            project_hold[n] = 1;
    }
    retire_tick();
    reply();
    retire_tick();
    reply();
    retire_tick();
    assert(EX_Q[12] == 2 && EX_Q[13] == 2 * part * PAGE_PAIR);
    assert(2 * part > wanted);
    assert(ex_grab(stage(4), wanted * PAGE_PAIR) == DK_LIVE_E_RAM);
    printf("fragmentation, %u available in two %u byte holes. Request for %u rejected.\n",
           2 * part * PAGE_PAIR, part * PAGE_PAIR, wanted * PAGE_PAIR);
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "project")) {
        project_across_patterns();
        memset(project_hold, 0, sizeof project_hold);
        test_fragmentation();
        return 0;
    }
    assert(argc == 1);
    native_layout();
    retirement();
    guard_edges();
    guarded_loads();
    native_gaps();
    project_boundaries();
#if SB_PROJECT_RESIDENCY
    drain_admissions();
#endif
    pressure();
    printf("%u arena checks, %u failures\n", cases, failed);
    return failed != 0;
}
