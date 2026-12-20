/* Exercise the real persistence controller and save queue. Only native UI,
 * worker, DSP and storage boundaries are replaced. Each case boots afresh. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../src/cf/port.h"
#include "../src/cf/sb-machine.h"

static uint32_t kit = 7, pattern = 8;
static uint16_t sounds[16][0x450 / 2];
static const volatile uint8_t *sound(uint32_t owner, uint32_t track)
{
    assert(owner == kit && track < 16);
    return (const uint8_t *)sounds[track];
}
#undef LV_ACTIVE_KIT
#undef LV_ACTIVE_PATTERN
#define LV_ACTIVE_KIT (&kit)
#define LV_ACTIVE_PATTERN (&pattern)
#define sb_sound sound
#include "../src/cf/persistence.c"

enum { EPOCH = 4, TOKEN = 27, FRAMES = 1535, BYTES = 80 + 4 * FRAMES, HASH = 0x12345 };
struct lv_state live_state = {.epoch = EPOCH, .next_generation = 1};
static struct sb_links saved = {.project = 6, .kit = 0x101};
static uint32_t bindings[16], placements, loads, writes, receipts, link_writes, reads, published;
static int no_owner, rename_on_read, changed_name, allow_unlink, torn;
static uint32_t departures;
static int32_t resource;
static uint32_t identities, live_stamp;
static int32_t file_error = DK_FILE_E_NOFILE;
static enum failure { NONE, AUDIO_WRITE, LINK_WRITE, RESERVE_ID, BAD_AUDIO, SHORT_AUDIO, BAD_MAP } fault;
static unsigned invalid_receipts;
static const struct sb_save_file *loading;
static int32_t (*worker)(uint8_t *);
static void (*finish)(uint8_t *, int32_t);
static uint8_t *argument;

int32_t dkrt_io_post(uintptr_t step, uintptr_t done, uint8_t *ctx)
{
    assert(!worker);
    worker = (int32_t (*)(uint8_t *))step;
    finish = (void (*)(uint8_t *, int32_t))done;
    argument = ctx;
    return 1;
}

/* Never invoke a callback before the caller records its worker handle. */
static dk_live_save_context settle(uint32_t expected)
{
    dk_live_save_context info;
    for (int i = 0; i < 64; ++i) {
        if (worker) {
            int32_t rc = worker(argument);
            assert(rc <= 0);
            worker = 0;
            finish(argument, rc);
        }
        sb_persist_tick();
        sb_persist_open(&info);
        if (!worker && info.phase == expected)
            return info;
    }
    fprintf(stderr, "wanted phase %u, got %u, error %d, tracks %x\n", expected, info.phase,
            info.error, info.tracks);
    assert(0 && "controller failed to settle");
    return info;
}

void sb_project_observe(struct sb_project_view *out)
{
    *out =
        (struct sb_project_view){torn ? 0 : saved.kit, live_stamp, {no_owner, 0, 0, changed_name}};
}
int sb_project_owner(struct sb_destination *out, char name[17])
{
    ++identities;
    if (no_owner)
        return 0;
    *out = (struct sb_destination){saved.project, saved.kit, saved.pattern, 0};
    strcpy(name, changed_name ? "OTHER" : "ECHO");
    return 1;
}
int sb_available(void)
{
    return 1;
}
void sb_leave_kit(uint32_t outgoing, uint32_t epoch)
{
    assert(outgoing != kit && session.kit == outgoing && epoch == EPOCH && !worker);
    ++departures;
    memset(bindings, 0, sizeof bindings);
}
uint32_t sb_track_binding(uint32_t track)
{
    return bindings[track];
}

int32_t lv_assign(uint32_t row, uint32_t track)
{
    assert(row >= LV_BUFFERS && row < LV_BUFFERS + LV_SNAPSHOTS && track < 16);
    ++placements;
    bindings[track] = row + 1;
    sb_persist_changed(track);
    return 0;
}

int32_t sb_links_load(struct sb_links *links, const struct sb_destination *to, const char *name)
{
    assert(to->project == saved.project && to->kit == saved.kit);
    assert(!strcmp(name, changed_name ? "OTHER" : "ECHO"));
    ++loads;
    *links = saved;
    return 0;
}

int32_t sb_links_reserve(struct sb_links *links, uint32_t *id)
{
    if (fault == RESERVE_ID)
        return DK_FILE_E_FULL;
    *id = links->high_water = ++saved.high_water;
    return 0;
}

int32_t sb_links_put(struct sb_links *links, const struct sb_saved_link *link)
{
    ++link_writes;
    assert(receipts == saved.pattern + 1 + invalid_receipts && link->to.track == 1);
    assert(link->file.hash == HASH && link->file.id == saved.high_water);
    if (fault == LINK_WRITE)
        return DK_FILE_E_WRITE;
    if (fault == BAD_MAP)
        return DK_FILE_E_HASH;
    saved.files[1] = links->files[1] = link->file;
    return 0;
}

int32_t sb_links_remove(struct sb_links *links, const struct sb_destination *to)
{
    assert(allow_unlink && to->track < 16 && links->files[to->track].id);
    saved.files[to->track].id = links->files[to->track].id = 0;
    return 0;
}

int32_t lv_export_take(uint32_t generation, uint32_t token, uint32_t epoch, uint32_t row,
                       const char *path)
{
    assert(!generation && token == TOKEN && epoch == EPOCH && row == LV_BUFFERS);
    if (saved.pattern == 1)
        assert(!strcmp(path, "Sketchbook/ECHO-A02-BUF1-00000001"));
    else
        assert(!strcmp(path, saved.high_water == 1 ? "Sketchbook/ECHO-A01-BUF1-00000001"
                                                   : "Sketchbook/ECHO-A01-BUF1-00000002"));
    ++writes;
    return 3;
}

int32_t lv_export_cancel(void)
{
    return 0;
}
void lv_export_status(uint32_t *busy, int32_t *rc, uint32_t *bytes)
{
    *busy = 0;
    *rc = fault == AUDIO_WRITE ? DK_FILE_E_FULL : 0;
    *bytes = fault == AUDIO_WRITE ? 64 : BYTES;
}

int32_t lv_export_receipt(uint32_t epoch, uint32_t token, uint32_t *bytes, uint32_t *a, uint32_t *b)
{
    assert(fault != AUDIO_WRITE && epoch == EPOCH && token == TOKEN);
    ++receipts;
    *bytes = fault == SHORT_AUDIO ? BYTES - 4 : BYTES;
    *a = HASH;
    *b = fault == BAD_AUDIO ? HASH ^ 2u : HASH;
    invalid_receipts += fault == SHORT_AUDIO || fault == BAD_AUDIO;
    return 0;
}

static void publish(void)
{
    uint32_t i = published++;
    assert(i < LV_SNAPSHOTS);
    ++live_state.next_generation;
    live_state.takes[i] = (struct lv_take){
        .state = LV_READY, .epoch = EPOCH, .token = TOKEN + i, .frames = FRAMES, .stereo = 1};
    live_state.snapshots[i].generation = i + 1;
    live_state.snapshots_issued = i + 1;
}

int32_t sb_restore_prepare(const struct sb_save_file *file)
{
    assert(!loading && live_state.phase == LV_IDLE);
    if (resource && resource != DK_LIVE_E_RAM)
        return resource;
    loading = file;
    live_state.phase = LV_COMMITTING;
    return 0;
}

int32_t sb_restore_step(int32_t job, uint32_t *frames)
{
    assert(job == 1 && loading);
    ++reads;
    if (resource == DK_LIVE_E_RAM)
        return resource;
    if (loading->id == 1 && file_error)
        return file_error;
    if (rename_on_read)
        changed_name = 1;
    *frames = loading->frames;
    return 0;
}

void sb_restore_stop(void)
{
}
int32_t sb_restore_complete(int32_t result, struct sb_frozen *take)
{
    assert(loading);
    loading = 0;
    live_state.phase = LV_IDLE;
    if (!result) {
        uint32_t i = published;
        publish();
        *take = (struct sb_frozen){EPOCH, TOKEN + i, i, 0, FRAMES, 0};
    }
    return result;
}

static void retry_save(enum failure failure, int replace)
{
    settle(DK_LIVE_SAVE_READY);
    publish();
    assert(!lv_assign(LV_BUFFERS, 1));
    assert(!sb_persist_placed(LV_BUFFERS, 1));
    assert(!sb_persist_releasable(0, TOKEN, 0));
    fault = failure;
    if (failure == BAD_MAP) {
        dk_live_save_context conflict = settle(DK_LIVE_SAVE_FAILED);
        assert(conflict.error == DK_FILE_E_HASH && sb_persist_retry() < 0);
        assert(!saved.files[1].id && bindings[1] == LV_BUFFERS + 1);
        assert(writes == 1 && receipts == 1 && link_writes == 1);
        return;
    }
    dk_live_save_context failed = settle(DK_LIVE_SAVE_RETRYABLE);
    assert(!sb_persist_releasable(0, TOKEN, 0));
    int32_t expected = failure == LINK_WRITE  ? DK_FILE_E_WRITE
                       : failure == BAD_AUDIO ? DK_FILE_E_HASH
                       : failure == SHORT_AUDIO ? DK_FILE_E_LENGTH
                                                : DK_FILE_E_FULL;
    assert(failed.error == expected);
    assert(!failed.tracks && !saved.files[1].id && bindings[1] == LV_BUFFERS + 1);
    fault = NONE;
    for (unsigned i = 0; i < 8; ++i)
        sb_persist_tick();
    assert(!worker && writes == (failure != RESERVE_ID) && link_writes == (failure == LINK_WRITE));
    if (replace) {
        /* T2 now has a regular sample. A stale retry cannot export its old
         * pin or publish a link, even if only the ID reservation failed. */
        bindings[1] = 0;
        sounds[1][0x40] = 12;
        sb_persist_changed(1);
        assert(sb_persist_retry() < 0);
        dk_live_save_context ready = settle(DK_LIVE_SAVE_READY);
        assert(!ready.tracks && !ready.error && !saved.files[1].id);
        assert(sb_persist_releasable(0, TOKEN, 0));
        assert(sb_persist_releasable(0, TOKEN, 1) == (failure == LINK_WRITE));
        assert(!bindings[1] && sounds[1][0x40] == 12 && placements == 1);
        assert(writes == (failure != RESERVE_ID) && link_writes == (failure == LINK_WRITE));
        return;
    }
    assert(sb_persist_retry() >= 0);
    dk_live_save_context done = settle(DK_LIVE_SAVED);
    assert(!done.error && done.tracks == 2 && saved.files[1].frames == FRAMES);
    assert(published == 1 && placements == 1 && receipts == 1 + invalid_receipts && loads == 1);
    assert(writes == (failure == AUDIO_WRITE || invalid_receipts ? 2u : 1u) &&
           link_writes == (failure == LINK_WRITE ? 2u : 1u));
    assert(saved.high_water == writes && saved.files[1].id == saved.high_water);
}

static void shared_retry(void)
{
    settle(DK_LIVE_SAVE_READY);
    publish();
    /* Two destinations request the same take before storage answers. */
    assert(!lv_assign(LV_BUFFERS, 15));
    assert(!sb_persist_placed(LV_BUFFERS, 15));
    assert(!lv_assign(LV_BUFFERS, 1));
    assert(!sb_persist_placed(LV_BUFFERS, 1));
    fault = RESERVE_ID;
    settle(DK_LIVE_SAVE_RETRYABLE);
    assert(!writes && !saved.high_water);
    bindings[15] = 0;
    sounds[15][0x40] = 12;
    sb_persist_changed(15);
    fault = NONE;
    assert(sb_persist_retry() >= 0);
    dk_live_save_context done = settle(DK_LIVE_SAVED);
    assert(!done.error && done.tracks == 2 && saved.files[1].id == 1 && !saved.files[15].id);
    assert(!bindings[15] && sounds[15][0x40] == 12 && bindings[1] == LV_BUFFERS + 1);
    assert(placements == 2 && published == 1 && writes == 1 && receipts == 1 && link_writes == 1);
}

static void partial_restore(int occupied)
{
    saved.high_water = 2;
    saved.files[0] = (struct sb_save_file){1, FRAMES, HASH, 0, 0, "ECHO"};
    saved.files[1] = saved.files[2] = (struct sb_save_file){2, FRAMES, HASH, 0, 0, "ECHO"};
    sounds[0][0x40] = occupied ? 17 : 0;
    /* The last track changed independently. Include it in the skipped mask
     * without replacing the first failure reason or touching its slot. */
    saved.files[15] = saved.files[1];
    sounds[15][0x40] = 18;
    struct sb_links before = saved;
    dk_live_save_context done = settle(DK_LIVE_SAVE_PARTIAL);
    assert(done.frames == 0x8001 && sounds[15][0x40] == 18 && !bindings[15]);
    assert(occupied ? done.error == DK_LIVE_E_STALE : done.error == file_error);
    assert(done.tracks == 6 && !bindings[0] && sounds[0][0x40] == (occupied ? 17 : 0));
    assert(bindings[1] == LV_BUFFERS + 1 && bindings[2] == bindings[1]);
    assert(placements == 2 && published == 1 && reads == (occupied ? 1u : 2u));
    assert(!memcmp(&before, &saved, sizeof saved) && !writes && !link_writes);
}

static void save_as(void)
{
    no_owner = 1;
    settle(DK_LIVE_SAVE_RAM_ONLY);
    for (unsigned i = 0; i < 12; ++i)
        settle(DK_LIVE_SAVE_RAM_ONLY);
    assert(identities == 1 && !loads);
    /* Native Save As changes only the live name here. */
    no_owner = 0;
    dk_live_save_context ready = settle(DK_LIVE_SAVE_READY);
    assert(!ready.error && !ready.tracks && loads == 1 && !reads && !writes);
    publish();
    assert(!lv_assign(LV_BUFFERS, 1));
    assert(!sb_persist_placed(LV_BUFFERS, 1));
    dk_live_save_context done = settle(DK_LIVE_SAVED);
    assert(done.tracks == 2 && writes == 1 && receipts == 1 && link_writes == 1);
}

static void clean_switch(void)
{
    settle(DK_LIVE_SAVE_READY);
    ++live_stamp;
    ++saved.project;
    settle(DK_LIVE_SAVE_READY);
    assert(loads == 2 && session.owner.project == saved.project);
    changed_name = 1;
    settle(DK_LIVE_SAVE_READY);
    assert(loads == 3 && !strcmp(session.name, "OTHER"));
    sb_persist_close();
    ++live_state.epoch;
    ++kit;
    ++pattern;
    saved.kit = 0x201;
    no_owner = 1;
    settle(DK_LIVE_SAVE_RAM_ONLY);
    assert(loads == 3 && !session.ready && !session.owner.project);
    changed_name = no_owner = 0;
    saved.files[1] = (struct sb_save_file){2, FRAMES, HASH, 0, 0, "ECHO"};
    dk_live_save_context done = settle(DK_LIVE_RESTORED);
    assert(loads == 4 && done.tracks == 2 && placements == 1 && reads == 1 && !writes);
}

static void switched_before_callback(void)
{
    saved.files[1] = (struct sb_save_file){2, FRAMES, HASH, 0, 0, "ECHO"};
    dk_live_save_context info;
    sb_persist_open(&info);
    assert(worker && !worker(argument));
    worker = 0;
    finish(argument, 0);
    sb_persist_tick();
    assert(worker && !worker(argument) && reads == 1);
    worker = 0;
    ++live_stamp;
    finish(argument, 0);
    dk_live_save_context failed = settle(DK_LIVE_SAVE_FAILED);
    assert(failed.error == DK_LIVE_E_STALE && !published && !placements && !writes);
}

static void release_shared(void)
{
    allow_unlink = 1;
    saved.files[1] = saved.files[15] = (struct sb_save_file){2, FRAMES, HASH, 0, 0, "ECHO"};
    saved.high_water = 2;
    settle(DK_LIVE_RESTORED);
    assert(published == 1 && placements == 2 && !sb_persist_releasable(0, TOKEN, 0));
    for (unsigned t = 1; t <= 15; t += 14) {
        bindings[t] = 0;
        sb_persist_changed(t);
        assert(!sb_persist_releasable(0, TOKEN, 0));
        sb_persist_tick();
        assert(worker && !sb_persist_releasable(0, TOKEN, 1));
        settle(DK_LIVE_SAVED);
        assert(sb_persist_releasable(0, TOKEN, 1) == (t == 15));
    }
    assert(!sb_persist_releasable(0, TOKEN + 1, 0));
    sb_persist_released(0, TOKEN + 1);
    assert(sb_persist_releasable(0, TOKEN, 1));
    sb_persist_released(0, TOKEN);
    assert(!sb_persist_releasable(0, TOKEN, 1));
    assert(saved.high_water == 2 && !writes && !link_writes);
}

static void move_to(unsigned index)
{
    kit = 7 + 2 * index;
    pattern = kit + 1;
    saved.pattern = index;
    saved.kit = 0x101 + index;
    memset(saved.files, 0, sizeof saved.files);
    saved.files[1] = (struct sb_save_file){2, FRAMES, HASH, index, 0, "ECHO"};
    saved.high_water = 2;
}

static void pattern_roundtrip(void)
{
    char label[16];
    move_to(0);
    assert(!sb_persist_revision());
    settle(DK_LIVE_RESTORED);
    uint32_t original = sb_persist_revision();
    assert(original && !sb_persist_label(0, TOKEN, label, 15));
    assert(sb_persist_label(0, TOKEN, label, sizeof label) && !strcmp(label, "A01-B1-00000002"));
    bindings[8] = 1;
    live_state.live[0] = 1;
    move_to(1);
    torn = 1;
    sb_persist_tick();
    assert(!departures && !worker && !sb_persist_visible(0, TOKEN));
    torn = 0;
    live_state.phase = LV_COMMITTING;
    sb_persist_tick();
    assert(!departures && !worker);
    live_state.phase = LV_IDLE;
    sb_persist_tick(); /* An already open session follows without reopening the panel. */
    assert(worker && departures == 1 && !bindings[8] && !bindings[1]);
    assert(sb_persist_revision() != original && !sb_persist_visible(0, TOKEN));
    dk_live_save_context b = settle(DK_LIVE_RESTORED);
    assert(b.tracks == 2 && reads == 2 && bindings[1] == LV_BUFFERS + 2);
    assert(sb_persist_visible(0, TOKEN) && sb_persist_label(0, TOKEN, label, sizeof label));
    assert(!strcmp(label, "A01-B1-00000002"));
    live_state.live[0] = 0;
    assert(!sb_persist_visible(0, TOKEN) && !sb_persist_label(0, TOKEN, label, sizeof label));
    bindings[8] = LV_BUFFERS + 1;
    assert(sb_persist_visible(0, TOKEN));
    bindings[8] = 0;
    live_state.live[0] = 1;
    assert(sb_persist_releasable(0, TOKEN, 1) && !sb_persist_releasable(1, TOKEN + 1, 1));
    assert(sb_persist_label(1, TOKEN + 1, label, sizeof label) &&
           !strcmp(label, "A02-B1-00000002"));
    assert(!sb_persist_label(1, TOKEN, label, sizeof label));
    move_to(0);
    dk_live_save_context a = settle(DK_LIVE_RESTORED);
    assert(a.tracks == 2 && reads == 2 && loads == 3 && departures == 2);
    assert(live_state.live[0] == 1 && bindings[1] == LV_BUFFERS + 1 && !bindings[8]);
    assert(sb_persist_visible(0, TOKEN) && sb_persist_releasable(1, TOKEN + 1, 1));
    assert(!writes && !link_writes && placements == 3);
    /* A changed content hash cannot use a verified row for the old file. */
    move_to(1);
    saved.files[1].hash += 2;
    settle(DK_LIVE_RESTORED);
    assert(reads == 3 && bindings[1] == LV_BUFFERS + 3);
    original = sb_persist_revision();
    sb_persist_close();
    assert(original != sb_persist_revision() && !sb_persist_visible(2, TOKEN + 2));
}

static void pattern_full_kit(void)
{
    /* Sixteen distinct files, including the largest pattern and track.
     * Leave and return before idle reclaim has released any resident audio. */
    file_error = 0;
    move_to(127);
    saved.high_water = 16;
    for (unsigned t = 0; t < 16; ++t)
        saved.files[t] = (struct sb_save_file){t + 1, FRAMES, HASH, 127, 0, "ECHO"};
    struct sb_links original = saved;
    assert(settle(DK_LIVE_RESTORED).tracks == 0xffff && reads == 16);
    for (unsigned t = 0; t < 16; ++t) {
        assert(bindings[t] == LV_BUFFERS + t + 1);
        assert(!sb_persist_releasable(t, TOKEN + t, 1));
    }
    char label[16];
    assert(sb_persist_label(15, TOKEN + 15, label, sizeof label));
    assert(!strcmp(label, "H16-B1-00000010"));
    move_to(0);
    saved.files[1].id = saved.high_water = 0;
    assert(!settle(DK_LIVE_SAVE_READY).tracks);
    for (unsigned t = 0; t < 16; ++t)
        assert(!bindings[t] && sb_persist_releasable(t, TOKEN + t, 1));
    move_to(127);
    saved = original;
    assert(settle(DK_LIVE_RESTORED).tracks == 0xffff);
    for (unsigned t = 0; t < 16; ++t)
        assert(bindings[t] == LV_BUFFERS + t + 1);
    assert(reads == 16 && placements == 32 && departures == 2 && !writes && !link_writes);
}

static void pattern_refreeze(void)
{
    /* Same live BUF and content, independent file ID sequences. */
    move_to(0);
    saved.files[1].id = 0;
    saved.high_water = 0;
    settle(DK_LIVE_SAVE_READY);
    publish();
    live_state.live[0] = 1;
    assert(!lv_assign(LV_BUFFERS, 1) && !sb_persist_placed(LV_BUFFERS, 1));
    settle(DK_LIVE_SAVED);
    struct sb_links first = saved;
    assert(first.files[1].id == 1 && first.files[1].pattern == 0);
    move_to(1);
    saved.files[1].id = 0;
    saved.high_water = 0;
    settle(DK_LIVE_SAVE_READY);
    assert(sb_persist_visible(0, TOKEN) && !bindings[1]);
    assert(!lv_assign(LV_BUFFERS, 1) && !sb_persist_placed(LV_BUFFERS, 1));
    settle(DK_LIVE_SAVED);
    assert(saved.files[1].id == 1 && saved.files[1].pattern == 1);
    assert(writes == 2 && receipts == 2 && link_writes == 2 && !reads);
    move_to(0);
    saved = first;
    file_error = 0;
    settle(DK_LIVE_RESTORED);
    assert(saved.files[1].pattern == 0 && bindings[1] == LV_BUFFERS + 2 && reads == 1);
    assert(writes == 2 && link_writes == 2 && published == 2 && live_state.live[0] == 1);
}

static void pattern_pressure(int32_t fail, int protected)
{
    move_to(0);
    settle(DK_LIVE_RESTORED);
    move_to(1);
    resource = fail;
    for (unsigned i = 0; i < 4 && !session.pressure; ++i) {
        sb_persist_tick();
        if (worker) {
            int32_t rc = worker(argument);
            worker = 0;
            finish(argument, rc);
        }
    }
    assert(session.pressure == fail && !worker && sb_persist_releasable(0, TOKEN, 1));
    assert(!sb_persist_releasable(0, TOKEN, 0));
    if (protected) {
        for (unsigned i = 0; i < 132; ++i)
            sb_persist_tick();
        dk_live_save_context info = settle(DK_LIVE_SAVE_PARTIAL);
        assert(info.error == fail && info.frames == 2 && !info.tracks);
        assert(saved.files[1].id == 2 && !bindings[1] && !writes && !link_writes);
        return;
    }
    live_state.snapshots[0].generation = 0;
    sb_persist_released(0, TOKEN);
    resource = 0;
    if (fail != DK_LIVE_E_SNAPSHOTS) {
        sb_persist_tick();
        assert(!worker); /* DSP unpin alone does not retire the PCM. */
        live_state.takes[0].state = LV_UNUSED;
    }
    dk_live_save_context info = settle(DK_LIVE_RESTORED);
    assert(info.tracks == 2 && !info.error && published == 2 && bindings[1] == LV_BUFFERS + 2);
}

static void pattern_refusal(int pending)
{
    move_to(0);
    if (pending) {
        saved.files[1].id = 0;
        settle(DK_LIVE_SAVE_READY);
        publish();
        assert(!lv_assign(LV_BUFFERS, 1) && !sb_persist_placed(LV_BUFFERS, 1));
    } else
        settle(DK_LIVE_RESTORED);
    move_to(1);
    if (!pending)
        ++saved.project;
    dk_live_save_context info = settle(DK_LIVE_SAVE_FAILED);
    assert(info.error == DK_LIVE_E_STALE && loads == 1 && !writes && !link_writes);
    assert(reads == !pending && departures == !pending);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    int replace = !strncmp(argv[1], "replace-", 8);
    const char *scenario = argv[1] + (replace ? 8 : 0);
    if (!strcmp(scenario, "patterns"))
        pattern_roundtrip();
    else if (!strcmp(scenario, "pattern-full-kit"))
        pattern_full_kit();
    else if (!strcmp(scenario, "pattern-refreeze"))
        pattern_refreeze();
    else if (!strcmp(scenario, "pattern-revision"))
        pattern_refusal(0);
    else if (!strcmp(scenario, "pattern-pending"))
        pattern_refusal(1);
    else if (!strcmp(scenario, "pattern-rows"))
        pattern_pressure(DK_LIVE_E_SNAPSHOTS, 0);
    else if (!strcmp(scenario, "pattern-ram"))
        pattern_pressure(DK_LIVE_E_RAM, 0);
    else if (!strcmp(scenario, "pattern-busy"))
        pattern_pressure(DK_LIVE_E_SNAPSHOTS, 1);
    else if (!strcmp(scenario, "release-shared"))
        release_shared();
    else if (!strcmp(scenario, "audio"))
        retry_save(AUDIO_WRITE, replace);
    else if (!strcmp(scenario, "bad-audio"))
        retry_save(BAD_AUDIO, replace);
    else if (!strcmp(scenario, "short-audio"))
        retry_save(SHORT_AUDIO, replace);
    else if (!strcmp(scenario, "bad-map"))
        retry_save(BAD_MAP, replace);
    else if (!strcmp(scenario, "link"))
        retry_save(LINK_WRITE, replace);
    else if (!strcmp(scenario, "reserve"))
        retry_save(RESERVE_ID, replace);
    else if (!strcmp(argv[1], "shared"))
        shared_retry();
    else if (!strcmp(argv[1], "missing"))
        partial_restore(0);
    else if (!strcmp(argv[1], "occupied"))
        partial_restore(1);
    else if (!strcmp(argv[1], "corrupt")) {
        file_error = DK_FILE_E_HASH;
        partial_restore(0);
    } else if (!strcmp(argv[1], "save-as"))
        save_as();
    else if (!strcmp(argv[1], "clean-switch"))
        clean_switch();
    else if (!strcmp(argv[1], "changed-before-callback"))
        switched_before_callback();
    else if (!strcmp(argv[1], "switch-after-take")) {
        no_owner = 1;
        settle(DK_LIVE_SAVE_RAM_ONLY);
        ++live_state.next_generation;
        no_owner = 0;
        dk_live_save_context failed = settle(DK_LIVE_SAVE_FAILED);
        assert(failed.error == DK_LIVE_E_STALE && !loads && !writes && !link_writes);
    } else if (!strcmp(argv[1], "switch-after-edit")) {
        settle(DK_LIVE_SAVE_READY);
        sb_persist_changed(1);
        ++live_stamp;
        dk_live_save_context failed = settle(DK_LIVE_SAVE_FAILED);
        assert(failed.error == DK_LIVE_E_STALE && loads == 1 && !writes && !link_writes);
    } else if (!strcmp(argv[1], "changed-during-read")) {
        saved.files[1] = (struct sb_save_file){2, FRAMES, HASH, 0, 0, "ECHO"};
        rename_on_read = 1;
        dk_live_save_context done = settle(DK_LIVE_SAVE_FAILED);
        assert(done.error == DK_LIVE_E_STALE && !done.tracks && reads == 1);
        assert(!placements && !published && !writes && !link_writes);
    } else if (!strcmp(argv[1], "changed-before-retry")) {
        settle(DK_LIVE_SAVE_READY);
        publish();
        assert(!lv_assign(LV_BUFFERS, 1) && !sb_persist_placed(LV_BUFFERS, 1));
        fault = LINK_WRITE;
        settle(DK_LIVE_SAVE_RETRYABLE);
        changed_name = 1;
        fault = NONE;
        assert(sb_persist_retry() < 0);
        dk_live_save_context done = settle(DK_LIVE_SAVE_FAILED);
        assert(done.error == DK_LIVE_E_STALE && !done.tracks && !saved.files[1].id);
        assert(writes == 1 && receipts == 1 && link_writes == 1);
    } else {
        assert(!strcmp(argv[1], "unsaved"));
        no_owner = 1;
        settle(DK_LIVE_SAVE_RAM_ONLY);
        assert(!loads && !reads && !placements && !writes && !link_writes);
    }
}
