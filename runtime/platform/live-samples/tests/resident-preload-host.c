/* Real project preload, restore stream, writer and save queue. Native storage,
 * the panel, allocator and DSP are the host boundaries. */
#include <assert.h>
#include <string.h>
#include "../src/cf/port.h"
#include "../src/cf/arena.h"
#include "../src/cf/frozen-reader.h"
#include "../src/restore_protocol.h"

static uint32_t host_kit = 7, host_pattern = 8;
#undef LV_ACTIVE_KIT
#undef LV_ACTIVE_PATTERN
#define LV_ACTIVE_KIT (&host_kit)
#define LV_ACTIVE_PATTERN (&host_pattern)
#include "../src/cf/persistence.c"
#include "../src/cf/core.c"

enum { EPOCH = 4, REVISION = 6, A01 = 0x101, FRAMES = 513 };

static uint32_t stamp = REVISION, cursor = A01;
static unsigned other_slot, token_base, absent;
static const char names[2][17] = {"ECHO", "WAVE"};
static struct sb_links disk[SB_PROJECT_PATTERNS], saved_a01;
static uint32_t binding[SB_PROJECT_PATTERNS][16], writes, receipts, links_written;
enum { BYTES = 80 + FRAMES * 4, HASH = 0x12345, TOKEN = 18 };
static unsigned maps, opens, jobs, published, routed, woke, pool_waits, pool_calls;
static int32_t (*worker)(uint8_t *);
static void (*finish)(uint8_t *, int32_t);
static uint8_t *argument;
static const uint32_t *transfer;
static const char *scenario;
static void native_pattern(unsigned p);
static unsigned failed_publish, no_owner;
static unsigned detached, detach_index, unlink_attempts, masked;
static unsigned host_closed, export_pending, export_cancelled;

static int trial(const char *name)
{
    return !strcmp(scenario, name);
}

void sb_project_observe(struct sb_project_view *out)
{
    *out = (struct sb_project_view){cursor, 9, {1 + other_slot, 2, 3, 4}};
    if (trial("claim-switch") && cursor == A01 && !jobs)
        native_pattern(127);
}

int sb_project_owner(struct sb_destination *out, char name[17])
{
    assert(worker);
    if (no_owner)
        return 0;
    *out = (struct sb_destination){stamp, cursor, (cursor & 255u) - 1u, 0};
    memcpy(name, names[other_slot], 17);
    return 1;
}

static int interruption(void)
{
    return !strncmp(scenario, "interrupt-", 10);
}

static int full_bank(void)
{
    return trial("full") || trial("sweep") || trial("interrupt-file") || trial("interrupt-queued") ||
           trial("token-limit");
}

static int capacity_case(void)
{
    return trial("capacity") || trial("capacity-forced") || trial("capacity-expanded") ||
           (interruption() && !full_bank() && !other_slot);
}

int32_t sb_links_load(struct sb_links *links, const struct sb_destination *to, const char *name)
{
    assert(worker && to->project == REVISION + other_slot && !strcmp(name, names[other_slot]));
    assert(maps < SB_PROJECT_PATTERNS && to->pattern == maps &&
           to->kit == A01 + 256 * other_slot + maps);
    memset(links, 0, sizeof *links);
    memcpy(links->name, name, 4);
    links->project = to->project;
    links->kit = to->kit;
    links->pattern = maps;
    if (capacity_case()) {
        /* Leave one spare directory entry. H16 also needs A01 T2,
         * so changing that track consumes the final entry. */
        if (maps < SB_RESIDENT_TAKES / 16) {
            for (unsigned t = 0; t < 16; ++t)
                if (maps != 1 || t != 0)
                    links->files[t] = (struct sb_save_file){t + 1, FRAMES, 123, maps, 0, "ECHO"};
            links->high_water = 16;
            if (maps == 1)
                links->files[15].id = links->high_water = 17;
        } else if (maps == 127) {
            links->files[1] = disk[0].files[1];
            links->high_water = 2;
        }
        disk[maps++] = *links;
        return 0;
    }
    if (!maps && !other_slot && saved_a01.kit) {
        /* Replay A's actual reserved sector, including its advanced ID.
         * Regenerating it here could hide a lost link or reservation. */
        *links = saved_a01;
        disk[maps++] = *links;
        return 0;
    }
    unsigned filled = full_bank() ? SB_RESIDENT_TAKES / 16 : 2;
    if (trial("empty") ||
        (maps >= filled && !trial("all") && !trial("scan-switch") && !trial("too-many"))) {
        disk[maps++] = *links;
        return 0;
    }
    links->high_water = 16;
    links->revision = 2 + maps;
    links->hash = 3 + 2 * maps;
    /* A02 reuses tracks 1..15. T16 has the same local ID in both maps but
     * its own path, even with identical frame count, origin and file hash. */
    for (unsigned t = 0; t < 16; ++t)
        links->files[t] = (struct sb_save_file){
            t + 1, FRAMES, 123, (full_bank() || trial("too-many")) ? maps : t == 15 ? maps % 2 : 0,
            0,     "ECHO"};
    if (trial("too-many") && maps == SB_RESIDENT_TAKES / 16)
        memset(&links->files[1], 0, 15 * sizeof links->files[0]); /* Exactly one extra path. */
    if (other_slot)
        for (unsigned t = 0; t < 16; ++t) {
            memcpy(links->files[t].prefix, name, 5);
            links->files[t].hash += 2;
        }
    if (maps && trial("write-collision"))
        links->files[15].id = links->high_water = 17;
    if (maps == 64 && trial("scan-switch"))
        native_pattern(64);
    if (maps && trial("conflict"))
        links->files[0].hash += 2;
    if (!maps && trial("reopen")) {
        links->files[1].id = links->high_water = 17;
        links->files[1].hash = HASH;
        memset(&links->files[8], 0, sizeof links->files[8]);
    }
    disk[maps++] = *links;
    return 0;
}

static unsigned expected_count(void)
{
    if (capacity_case())
        return SB_RESIDENT_TAKES - 1;
    return trial("empty") ? 0 : full_bank() ? SB_RESIDENT_TAKES : trial("reopen") ? 18 : 17;
}

int32_t sb_reader_open(struct sb_reader *r, const struct sb_save_file *file)
{
    assert(worker && maps == SB_PROJECT_PATTERNS && !r->opened && opens < expected_count());
    if (trial("return") || interruption())
        assert(!strcmp(file->prefix, names[other_slot]) && file->hash == 123 + 2 * other_slot);
    if (capacity_case()) {
        unsigned flat = opens + (opens >= 16);
        assert(file->pattern == flat / 16);
        assert(file->id == (flat == 31 ? 17 : flat % 16 + 1));
    } else if (opens == 16 && trial("write-collision")) {
        assert(file->id == 17 && file->pattern == 1);
    } else if (trial("reopen")) {
        static const unsigned ids[] = {1,  17, 3,  4,  5,  6,  7, 8, 10,
                                       11, 12, 13, 14, 15, 16, 2, 9, 16};
        assert(file->id == ids[opens] && file->pattern == (opens == 17));
    } else {
        assert(file->id == (opens < 16 || full_bank() ? opens % 16 + 1 : 16));
        assert(file->pattern == opens / 16);
    }
    ++opens;
    if (opens == absent || (trial("file-missing") && opens == 2))
        return DK_FILE_E_NOFILE;
    if (trial("file-multi") && (opens == 1 || opens == 9))
        return opens == 1 ? DK_FILE_E_NOFILE : DK_FILE_E_LENGTH;
    if (trial("file-owner") && opens == 17) {
        ++stamp;
        return DK_FILE_E_NOFILE;
    }
    r->opened = 1;
    r->remaining = file->frames * 4;
    return 0;
}

int32_t sb_reader_read(struct sb_reader *r, uint8_t *dst, uint32_t n)
{
    assert(worker && r->opened && n && n <= r->remaining);
    memset(dst, 0, n);
    r->remaining -= n;
    return 0;
}

int32_t sb_reader_finish(struct sb_reader *r)
{
    assert(worker && r->opened && !r->remaining);
    r->opened = 0;
    if ((trial("file-corrupt") || trial("file-abort-lost")) && opens == 16)
        return DK_FILE_E_HASH;
    return 0;
}

void sb_reader_abort(struct sb_reader *r)
{
    r->opened = 0;
}

int32_t ex_grab_restore(struct lv_take *take, uint32_t bytes)
{
    if (opens == 1 && !strncmp(scenario, "pool-", 5)) {
        ++pool_calls;
        assert(!take->extent && take->state == LV_STAGING && !routed);
        if (trial("pool-invalid"))
            return DK_LIVE_E_RESERVED;
        if (!trial("pool-resume") || pool_calls <= 11)
            return EX_RESTORE_BUSY;
    }
    if (opens == 17 && trial("ram"))
        return DK_LIVE_E_RAM;
    take->block_start = opens * bytes;
    take->extent = bytes;
    return 0;
}

void sb_routes_snapshot(uint32_t epoch, uint32_t kit0)
{
    assert(!worker && epoch == live_state.epoch && kit0 == 7);
}
void sb_routes_recall(uint32_t epoch, uint32_t kit)
{
    assert(!worker && epoch == live_state.epoch && kit == host_kit);
}
int sb_routes_publish(uint32_t epoch, uint32_t kit0, uintptr_t pattern0,
                      const uint16_t sources[SB_PROJECT_PATTERNS][16],
                      const struct sb_project_view *owner)
{
    assert(owner->cursor == cursor && owner->stamp == 9);
    if (trial("scan-switch") && !failed_publish++) {
        native_pattern(127);
        return 0;
    }
    assert(!worker && !published && opens == expected_count());
    assert(epoch == EPOCH + live_state.project_clears && kit0 == 7 && pattern0 == 8);
    for (unsigned t = 0; t < 16; ++t) {
        unsigned a = t + 1;
        unsigned b = t == 15 ? 17 : t + 1;
        if (trial("reopen")) {
            a = t == 8 ? 0 : t < 8 ? t + 1 : t;
            b = t == 1 ? 16 : t == 8 ? 17 : t == 15 ? 18 : a;
        }
        for (unsigned p = 0; p < SB_PROJECT_PATTERNS; ++p) {
            unsigned expected = p % 2 ? b : a;
            if (trial("empty") || (p >= 2 && !trial("all") && !trial("scan-switch")))
                expected = 0;
            if (full_bank())
                expected = p < SB_RESIDENT_TAKES / 16 ? p * 16 + t + 1 : 0;
            if (capacity_case()) {
                unsigned flat = p * 16 + t;
                expected = flat < SB_RESIDENT_TAKES && flat != 16 ? flat + 1u - (flat > 16) : 0;
                if (p == 127 && t == 1)
                    expected = 2;
            }
            assert(sources[p][t] == expected);
        }
    }
    for (unsigned i = 0; i < opens; ++i) {
        if (i + 1u == absent || (trial("file-missing") && i == 1) ||
            (trial("file-multi") && (i == 0 || i == 8))) {
            assert(live_state.takes[i].state == LV_UNUSED && !live_state.resident[i]);
        } else if (trial("file-corrupt") && i == 15) {
            assert(live_state.takes[i].state == LV_QUARANTINED && !live_state.resident[i]);
        } else {
            assert(live_state.takes[i].state == LV_READY && !live_state.takes[i].slot);
            assert(live_state.resident[i] == i + 1u);
        }
    }
    ++published;
    routed = 1;
    return 1;
}

void sb_routes_clear(void)
{
    routed = 0;
}

int32_t dkrt_io_post(uintptr_t step, uintptr_t done, uint8_t *ctx)
{
    assert(!worker);
    worker = (int32_t (*)(uint8_t *))step;
    finish = (void (*)(uint8_t *, int32_t))done;
    argument = ctx;
    return ++jobs;
}

void dkrt_io_wake(int32_t job)
{
    assert(worker && (unsigned)job == jobs);
    woke = 1;
}

int32_t lv_fw_sample_page(uint32_t key, const void *page, uint32_t count)
{
    assert(worker && !transfer && key == SB_RESTORE_KEY && count == 1);
    transfer = page;
    /* Pin 0..15 remains available for captures while the resident DSP bank
     * starts at 16, including the commit page for the last physical row. */
    assert(opens && transfer[1] == (((LV_SNAPSHOTS + opens - 1u) << 16) | (token_base + opens)));
    return 0;
}

static void native_pattern(unsigned p)
{
    cursor = A01 + 256 * other_slot + p;
    host_kit = 7 + p * ROUTE_KIT_STRIDE;
    host_pattern = 8 + p * ROUTE_PATTERN_STRIDE;
}

static void run_step(void)
{
    int32_t rc = worker(argument);
    if (rc == DK_IO_MORE) {
        assert(!transfer && sb_persist.stage == DISCOVER);
        if (trial("close-scan") && maps == 63) {
            sb_persist_close();
            assert(!sb_persist_drained() && !published);
        }
        return;
    }
    if (rc == DK_IO_WAIT) {
        if (!transfer) {
            assert(!strncmp(scenario, "pool-", 5) && opens == 1 && !published);
            ++pool_waits;
            woke = 0;
            if (trial("pool-close"))
                sb_persist_close();
            else
                sb_persist_tick();
            assert(woke && !project_pool.loaded);
            return;
        }
        assert(transfer && !published);
        int last = opens == 17 && transfer[6] == 0;
        woke = 0;
        if ((last && trial("no-ack")) ||
            (transfer[6] == SB_RESTORE_ABORT && trial("file-abort-lost"))) {
            /* The last COMMIT never arrives. A late preceding page cannot
             * release the reservation or make either map visible. */
            for (unsigned i = 0; !woke && i < 1024; ++i) {
                sb_restore_reply(transfer[7] - 1, SB_RESTORE_OK | transfer[1]);
                sb_persist_tick();
                assert(!published);
            }
        } else {
            if (last && trial("owner"))
                ++stamp;
            sb_restore_reply(transfer[7], SB_RESTORE_OK | transfer[1]);
        }
        assert(woke);
        transfer = 0;
        return;
    }
    assert(rc <= 0 && !transfer);
    worker = 0;
    if (!rc && opens == 17 && trial("epoch"))
        ++live_state.epoch;
    if (sb_persist.stage == LINK && trial("write-callback"))
        native_pattern(1);
    finish(argument, rc);
}

int sb_available(void)
{
    return !host_closed;
}
int sb_active(void)
{
    return 0;
}
void sb_cue_stop(void)
{
}
uint32_t dkrt_irq_mask(void)
{
    assert(!masked);
    masked = 1;
    return 0;
}
void dkrt_irq_restore(uint32_t mask)
{
    assert(masked && !mask);
    masked = 0;
}
uint32_t lv_fw_tempo(void)
{
    return 120;
}
int sb_routes_editable(uint32_t k)
{
    unsigned p = (cursor & 255u) - 1u;
    return routed && p < SB_PROJECT_PATTERNS && k == host_kit && k == 7 + p * ROUTE_KIT_STRIDE &&
           host_pattern == 8 + p * ROUTE_PATTERN_STRIDE;
}

uint32_t sb_routes_bound(uint32_t k, uint32_t t)
{
    unsigned p = (k - 7) / ROUTE_KIT_STRIDE;
    assert(p < SB_PROJECT_PATTERNS && k == 7 + p * ROUTE_KIT_STRIDE && t < 16);
    return binding[p][t];
}

uint32_t sb_track_binding(uint32_t t)
{
    return sb_routes_bound(host_kit, t);
}

/* Keep this suite on the fallback where a DSP handoff is unavailable.
 * resident-create-host.c exercises real pin and route promotion. */
int sb_pin_handoff(uint32_t pin, uint32_t row, uint32_t token)
{
    (void)pin;
    (void)row;
    (void)token;
    return -1;
}

void sb_routes_promote(uint32_t p, uint32_t track, uint32_t pin, uint32_t row)
{
    (void)p;
    (void)track;
    (void)pin;
    (void)row;
    assert(0);
}

void ex_relink_resident(uint32_t index)
{
    (void)index;
    assert(0);
}

uint32_t sb_src_binding(uint32_t t)
{
    return sb_track_binding(t);
}

int sb_routes_resident_busy(uint32_t index)
{
    assert(masked && !worker && routed && index < expected_count());
    return trial("unlink-busy");
}

void ex_unlink_resident(uint32_t index, uint32_t epoch, uint32_t token)
{
    assert(masked && !worker && !session.io && !detached && epoch == EPOCH);
    assert(live_state.takes[index].token == token && token == index + 1u);
    assert(!project_pool.refs[index].tracks && !project_pool.refs[index].pin);
    detach_index = index;
    ++detached;
}

#include "resident-writer-host.inc"
#include "resident-interrupt-host.inc"

int main(int argc, char **argv)
{
    assert(argc == 2);
    scenario = argv[1];
    lv_init();
    live_state.epoch = EPOCH;
    if (trial("token-limit")) {
        /* Leave exactly one fewer usable token than the full bank requires. */
        token_base = 0xffffu - SB_RESIDENT_TAKES;
        live_state.next_generation = token_base + 1;
    }
    dk_live_save_context info;
    if (trial("sweep")) {
        sweep_bank();
        return 0;
    }
    if (trial("busy-row"))
        live_state.resident[1] = UINT16_MAX;
    if (trial("return")) {
        /* Identical pattern addresses and file numbers on two saved
         * projects. Drive discovery without ever opening the panel. */
        for (unsigned pass = 0; pass < 3; ++pass) {
            other_slot = pass & 1u;
            stamp = REVISION + other_slot;
            native_pattern(0);
            token_base = 17 * pass;
            auto_load();
            assert(!memcmp(&session.links, &disk[0], sizeof session.links));
            assert(session.owner.kit == cursor && session.owner.project == stamp);
            assert(live_state.takes[0].token == token_base + 1);
            assert(live_state.takes[16].epoch == EPOCH + pass);
            if (!pass) {
                for (unsigned t = 0; t < 16; ++t)
                    binding[0][t] = LV_BUFFERS + LV_SNAPSHOTS + t + 1;
                sb_pattern_snapshot(0x1500, host_kit);
                assert(sb_pattern_probe[2] == 1);
            }
            select_pattern(1);
            assert(!memcmp(&session.links, &disk[1], sizeof session.links));
            if (pass) {
                /* Stock can keep the clipboard address across LOAD. It
                 * must not revive even after returning to the same stamp. */
                sb_pattern_apply(host_kit, 0x1500);
                assert(!sb_pattern_probe[3] && !session.io && sb_persist.stage == IDLE);
                assert((int32_t)sb_pattern_probe[5] == DK_LIVE_E_STALE);
            }
            sb_persist_close();
            lv_invalidate();
            assert(!routed && sb_persist_drained());
            /* The allocator's positive release proof is covered separately. */
            sb_persist_reset();
            reset_host_rows();
            lv_release_session();
        }
        return 0;
    }
    if (trial("claim-switch")) {
        sb_persist_open(&info);
        assert(!project_pool.epoch && !jobs && cursor == A01 + 127);
    }
    if (trial("all") || trial("empty")) {
        native_pattern(127);
        sb_persist_auto();
        assert(!project_pool.epoch);
        sb_persist_auto();
        assert(project_pool.epoch == EPOCH);
    }
    if (trial("unnamed")) {
        no_owner = 1;
        sb_persist_auto();
        sb_persist_auto();
        sb_persist_tick();
        assert(worker);
        run_step();
        assert(!worker && !maps && !project_pool.epoch && !project_pool.closed);
        assert(sb_persist.phase == DK_LIVE_SAVE_RAM_ONLY);
        for (unsigned i = 0; i < 10; ++i) {
            sb_persist_open(&info);
            sb_persist_auto();
            sb_persist_tick();
            assert(info.phase == DK_LIVE_SAVE_RAM_ONLY && !worker && !project_pool.epoch);
        }
        no_owner = 0;
        for (unsigned i = 0; i < 65 && !project_pool.epoch; ++i)
            sb_persist_auto();
        assert(project_pool.epoch == EPOCH);
    }
    sb_persist_open(&info);
    assert(info.phase == DK_LIVE_RESTORING);
    /* Each 513-frame file needs two data pages, COMMIT and its completion.
     * Leave one final tick to publish the whole directory. */
    unsigned limit = SB_PROJECT_PATTERNS + 4 * SB_RESIDENT_TAKES + 1;
    if (trial("pool-timeout"))
        limit += 512;
    for (unsigned i = 0; i < limit && info.phase == DK_LIVE_RESTORING; ++i) {
        sb_persist_tick();
        if (worker)
            run_step();
        sb_persist_open(&info);
    }
    if ((trial("close-scan") || trial("pool-close")) && worker)
        run_step();
    assert(!worker && !live_state.snapshots_issued);
    if (!strncmp(scenario, "pool-", 5)) {
        if (trial("pool-resume")) {
            assert(pool_waits == 11 && pool_calls == 12 && opens == expected_count());
            assert(info.phase == DK_LIVE_RESTORED && published && routed);
        } else {
            assert(opens == 1 && !routed && !published && sb_persist_drained());
            assert(info.phase == DK_LIVE_SAVE_FAILED && live_state.takes[0].state == LV_UNUSED);
            if (trial("pool-close"))
                assert(pool_waits == 1 && pool_calls == 1 && info.error == DK_LIVE_E_STALE);
            else {
                assert(info.error == DK_LIVE_E_RESERVED);
                assert(pool_waits == (trial("pool-timeout") ? 512u : 0u));
                assert(pool_calls == pool_waits + 1);
            }
        }
        return 0;
    }
    if (trial("close-scan")) {
        assert(maps == 63 && sb_persist_drained() && !published && !opens);
        assert(info.phase == DK_LIVE_SAVE_FAILED && info.error == DK_LIVE_E_STALE);
        assert(project_pool.closed && project_pool.epoch == EPOCH);
        return 0;
    }
    if (trial("busy-row")) {
        assert(!published && !routed && info.phase == DK_LIVE_SAVE_FAILED);
        assert(opens == 1 && info.error == DK_LIVE_E_SNAPSHOTS);
        assert(live_state.resident[1] == UINT16_MAX && live_state.takes[1].state == LV_UNUSED);
        return 0;
    }
    if (trial("file-owner") || trial("file-abort-lost")) {
        assert(!published && !routed && info.phase == DK_LIVE_SAVE_FAILED);
        if (trial("file-owner"))
            assert(info.error == DK_LIVE_E_STALE && opens == 17);
        else
            assert(info.error == DK_LIVE_E_READBACK && opens == 16 &&
                   live_state.takes[15].state == LV_QUARANTINED);
        return 0;
    }
    if (trial("file-missing") || trial("file-corrupt") || trial("file-multi")) {
        unsigned mask = trial("file-missing") ? 2u : trial("file-multi") ? 0x101u : 0x8000u;
        int32_t reason = trial("file-corrupt") ? DK_FILE_E_HASH : DK_FILE_E_NOFILE;
        assert(published == 1 && routed && opens == 17 && sb_persist_editable(host_kit));
        assert(info.phase == DK_LIVE_SAVE_PARTIAL && info.error == reason && info.frames == mask);
        assert(info.tracks == (0xffffu ^ mask) && !memcmp(&session.links, &disk[0], sizeof session.links));
        for (unsigned i = 0; i < 17; ++i)
            assert(sb_persist_resident_token(i) == (mask & (1u << i) ? 0 : i + 1u));
        select_pattern(1);
        sb_persist_open(&info);
        if (trial("file-corrupt"))
            assert(info.phase == DK_LIVE_RESTORED && info.tracks == 0xffffu && !info.error);
        else
            assert(info.phase == DK_LIVE_SAVE_PARTIAL && info.frames == mask);
        select_pattern(0);
        sb_persist_open(&info);
        assert(info.phase == DK_LIVE_SAVE_PARTIAL && info.frames == mask && !writes);
        if (trial("file-missing")) {
            /* Editing another track must preserve both references to the missing file. */
            sb_persist_changed(8);
            drain();
            sb_persist_open(&info);
            assert(info.phase == DK_LIVE_SAVE_PARTIAL && info.frames == 2 && !disk[0].files[8].id);
            assert(disk[0].files[1].id == 2 && disk[1].files[1].id == 2);
        }
        return 0;
    }
    if (trial("token-limit")) {
        assert(info.phase == DK_LIVE_SAVE_FAILED && info.error == DK_LIVE_E_IDENTITIES);
        assert(maps == SB_PROJECT_PATTERNS && opens == SB_RESIDENT_TAKES - 1);
        assert(!published && !routed && !session.started && project_pool.loaded == opens);
        assert(live_state.next_generation == 0xffffu &&
               project_pool.refs[opens - 1].token == 0xfffeu);
        assert(live_state.takes[opens].state == LV_UNUSED);
        transition_begin();
        transition_cleared();
        assert(transition_ready());
        transition_finish();
        assert(sb_available() && !project_pool.epoch && live_state.next_generation == 0xffffu);
        for (unsigned i = 0; i < LV_GENERATIONS; ++i)
            assert(live_state.takes[i].state == LV_UNUSED);
        return 0;
    }
    if (trial("too-many")) {
        assert(maps == 1 + SB_RESIDENT_TAKES / 16 && !published && !opens);
        assert(project_pool.unique == SB_RESIDENT_TAKES && !project_pool.loaded);
        assert(!routed && !sb_persist_editable(host_kit) && live_state.next_generation == 1);
        assert(info.phase == DK_LIVE_SAVE_FAILED && info.error == DK_LIVE_E_IDENTITIES);
        return 0;
    }
    assert(maps == (trial("conflict") ? 2u : SB_PROJECT_PATTERNS));
    if (trial("claim-switch")) {
        assert(info.phase == DK_LIVE_RESTORED && session.owner.pattern == 127);
        assert(sb_persist_editable(host_kit) && published && routed);
        return 0;
    }
    if (trial("all") || trial("scan-switch") || trial("empty")) {
        assert(published == 1 && routed && session.owner.pattern == 127);
        assert(!memcmp(&session.links, &disk[127], sizeof session.links));
        assert(sb_persist_editable(host_kit));
        unsigned before = jobs;
        for (unsigned i = 0; i < 384; ++i) {
            select_pattern((i * 53) % SB_PROJECT_PATTERNS);
            assert(sb_persist.tracks == (trial("empty") ? 0 : 0xffff));
        }
        assert(jobs == before && opens == expected_count());
        return 0;
    }
    if (interruption()) {
        assert(info.phase == DK_LIVE_RESTORED && published && routed);
        if (trial("interrupt-guard") || trial("interrupt-guard-retry"))
            guard_writer();
        else if (full_bank())
            interrupt_verified_file();
        else
            interrupt_writer();
        return 0;
    }
    if (capacity_case()) {
        assert(info.phase == DK_LIVE_RESTORED && published && routed);
        fill_directory();
        return 0;
    }
    if (!strncmp(scenario, "unlink", 6)) {
        assert(info.phase == DK_LIVE_RESTORED && published && routed);
        unlink_take();
        return 0;
    }
    if (!strncmp(scenario, "write", 5) || trial("retry")) {
        assert(info.phase == DK_LIVE_RESTORED && published == 1 && routed);
        write_take();
        return 0;
    }
    if (trial("shared") || trial("full") || trial("reopen") || trial("unnamed")) {
        assert(info.phase == DK_LIVE_RESTORED && published == 1 && routed);
        unsigned before = jobs;
        for (unsigned p = 1; p <= 4; ++p) {
            select_pattern(p & 1);
            sb_persist_open(&info);
            assert(info.phase == DK_LIVE_RESTORED && sb_persist_editable(host_kit));
        }
        sb_persist_close();
        sb_persist_open(&info);
        assert(!routed && jobs == before);
        assert(info.phase == DK_LIVE_SAVE_FAILED && info.error == DK_LIVE_E_STALE);
        return 0;
    }
    assert(info.phase == DK_LIVE_SAVE_FAILED && !published && !routed);
    if (trial("conflict")) {
        assert(!opens);
        assert(info.error == DK_LIVE_E_STALE);
    } else {
        assert(opens == 17 && live_state.takes[16].state != LV_READY);
        if (trial("no-ack")) {
            assert(info.error == DK_LIVE_E_READBACK &&
                   live_state.takes[16].state == LV_QUARANTINED);
        } else if (trial("ram"))
            assert(info.error == DK_LIVE_E_RAM);
        else
            assert((trial("owner") || trial("epoch")) && info.error == DK_LIVE_E_STALE);
    }
    return 0;
}

int sb_routes_paste(uint32_t epoch, uint32_t p, const uint16_t rows[16])
{
    (void)epoch;
    (void)p;
    (void)rows;
    assert(0);
    return 0;
}

int32_t sb_links_paste(struct sb_links *dst, uint32_t p, uint32_t revision, uint32_t hash)
{
    (void)dst;
    (void)p;
    (void)revision;
    (void)hash;
    assert(0);
    return DK_LIVE_E_STALE;
}

int32_t sb_links_revise(const struct sb_destination *from, const char *name, uint32_t rev,
                        uint32_t hash, const struct sb_destination *to, const char *target_name,
                        uint32_t *receipt, int copy)
{
    (void)from;
    (void)name;
    (void)rev;
    (void)hash;
    (void)to;
    (void)target_name;
    (void)receipt;
    (void)copy;
    assert(0);
    return DK_LIVE_E_STALE;
}

int32_t sb_links_allowed(uint32_t slot, uint32_t stamp)
{
    assert(slot < 128 && stamp && stamp != UINT32_MAX);
    return 0;
}
int32_t sb_links_hold(uint32_t slot, uint32_t stamp)
{
    (void)slot;
    (void)stamp;
    assert(0);
    return DK_LIVE_E_STALE;
}
enum sb_slot_state sb_project_slot_state(uint32_t slot, uint32_t *stamp)
{
    (void)slot;
    (void)stamp;
    assert(0);
    return SB_SLOT_UNKNOWN;
}
int sb_routes_adopt(uint32_t epoch, const struct sb_project_view *view)
{
    (void)epoch;
    (void)view;
    assert(0);
    return 0;
}
