#include <assert.h>
#include <string.h>
#include <dk/platform/files.h>
#include "../src/cf/freeze-save.h"

enum { FRAMES = 143, BYTES = 80 + 4 * FRAMES };

struct file {
    char path[64];
    uint8_t audio[BYTES];
    uint32_t size;
};
struct drive {
    struct file files[6];
    uint32_t count;
    struct sb_saved_link links[16];
};

static const struct sb_placement first = {
    .to = {.project = 7, .kit = 9, .pattern = 18, .track = 15},
    .revision = 12,
    .take = {.epoch = 3, .token = 18, .pin = 0, .origin = 0, .frames = FRAMES}};

/* Synthetic native file with nonzero stereo PCM and a zero trailer.
 * The drive fake compares independent source and stored byte checksums.
 * The real writer must supply the SDK's odd content hash. */
static void record(uint8_t audio[BYTES], uint8_t pass)
{
    memset(audio, 0, BYTES);
    audio[1] = 1;
    audio[6] = (4 * FRAMES) >> 8;
    audio[7] = (4 * FRAMES) & 255;
    audio[10] = 0xbb;
    audio[11] = 0x80;
    audio[20] = 127;
    for (uint32_t i = 0; i < FRAMES * 4; ++i)
        audio[64 + i] = (uint8_t)(i + pass);
}
static uint32_t digest(const uint8_t *audio)
{
    uint32_t h = 2166136261u;
    for (uint32_t i = 0; i < BYTES; ++i)
        h = (h ^ audio[i]) * 16777619u;
    return h | 1u;
}

static struct file *find(struct drive *drive, const char *path)
{
    for (uint32_t i = 0; i < drive->count; ++i)
        if (!strcmp(drive->files[i].path, path))
            return &drive->files[i];
    return 0;
}

enum fault { OK, FULL, INTERRUPTED, CORRUPT, SHORT };

static int write_file(struct drive *drive, struct sb_save_queue *q, const struct sb_save_job *job,
                      const uint8_t *audio, enum fault fault)
{
    if (find(drive, job->path))
        return sb_save_finish(q, job, DK_FILE_E_EXISTS, 0, 0, 0);
    if (fault == FULL)
        return sb_save_finish(q, job, DK_FILE_E_FULL, 0, 0, 0);
    assert(drive->count < 6);
    struct file *file = &drive->files[drive->count++];
    strcpy(file->path, job->path);
    /* A direct write may leave an incomplete file at its final path. */
    memcpy(file->audio, audio, 512);
    file->size = 512;
    if (fault == INTERRUPTED)
        return sb_save_finish(q, job, DK_FILE_E_WRITE, file->size, 0, 0);
    if (fault != SHORT) {
        memcpy(file->audio + 512, audio + 512, BYTES - 512);
        file->size = BYTES;
    }
    if (fault == CORRUPT)
        file->audio[64] ^= 8;
    return sb_save_finish(q, job, 0, file->size, digest(audio), digest(file->audio));
}

static int publish(struct drive *d, struct sb_save_queue *q, const struct sb_placement *receipt,
                   const struct sb_placement *now, int metadata_full)
{
    struct sb_saved_link candidate;
    if (!sb_save_link(q, receipt, now, &candidate) || metadata_full)
        return 0;
    d->links[now->to.track] = candidate;
    return 1;
}

static const uint8_t *reopen(struct drive *d, const struct sb_destination *to)
{
    const struct sb_saved_link *link = &d->links[to->track];
    char path[64];
    if (!sb_save_path(&link->file, path))
        return 0;
    const struct file *file = find(d, path);
    if (!file || !sb_save_restore(link, to, file->size, digest(file->audio)))
        return 0;
    return file->audio;
}

static void gestures_and_reopen(void)
{
    struct drive d = {0};
    struct sb_save_queue q;
    sb_save_init(&q, 3);
    struct sb_placement r, other, t2 = first;
    struct sb_save_job job, ignored;
    uint8_t live[BYTES], pinned[BYTES];
    for (uint8_t pass = 0; pass < 10; ++pass) {
        record(live, pass);
        assert(sb_save_place(&q, SB_ASSIGN, 0, &first, "Echo", &r) == SB_SKIP);
    }
    assert(sb_save_place(&q, SB_PIN_ONLY, 0, &first, "Echo", &r) == SB_SKIP);
    assert(sb_save_place(&q, SB_FREEZE_TO_TRACK, -1, &first, "Echo", &r) == SB_SKIP);
    assert(sb_save_place(&q, SB_QUICK_FREEZE, -1, &first, "Echo", &r) == SB_SKIP);
    assert(sb_save_next(&q, 42, &job) == SB_SKIP && !d.count);
    memcpy(pinned, live, BYTES);
    assert(sb_save_place(&q, SB_FREEZE_TO_TRACK, 0, &first, "../Echo!", &r) == SB_QUEUED);
    t2.to.track = 1;
    assert(sb_save_place(&q, SB_QUICK_FREEZE, 0, &t2, "Other", &other) == SB_QUEUED);
    assert(sb_save_next(&q, 42, &job) == SB_WRITING);
    assert(!strcmp(job.path, "Sketchbook/ECHO-B03-BUF1-0000002A"));
    assert(sb_save_place(&q, SB_QUICK_FREEZE, 0, &t2, 0, &other) == SB_WRITING);
    assert(!publish(&d, &q, &r, &first, 0));
    record(live, 11);
    assert(job.take.token == first.take.token && job.take.pin == 0);
    assert(write_file(&d, &q, &job, pinned, OK) == SB_VERIFIED);
    assert(!reopen(&d, &first.to)); /* File close alone creates no playable link. */
    assert(!publish(&d, &q, &r, &first, 1));
    assert(!reopen(&d, &first.to));
    assert(publish(&d, &q, &r, &first, 0));
    assert(publish(&d, &q, &other, &t2, 0));
    assert(sb_save_place(&q, SB_QUICK_FREEZE, 0, &t2, "New", &other) == SB_VERIFIED);
    assert(sb_save_next(&q, 43, &ignored) == SB_SKIP && d.count == 1);

    sb_save_init(&q, 4); /* Clear transient state as on a project reopen. */
    assert(!memcmp(reopen(&d, &first.to), pinned, BYTES));
    assert(!memcmp(reopen(&d, &t2.to), pinned, BYTES));
    assert(memcmp(reopen(&d, &first.to), live, BYTES));
    d.links[15] = (struct sb_saved_link){0}; /* Detach T16. */
    assert(!reopen(&d, &first.to) && reopen(&d, &t2.to) && d.count == 1);
    d.files[0].audio[66] ^= 1;
    assert(!reopen(&d, &t2.to));
    d.files[0].audio[66] ^= 1;
    d.files[0].size--;
    assert(!reopen(&d, &t2.to));
    d.files[0].size++;
    ++t2.to.kit;
    assert(!reopen(&d, &t2.to));
    --t2.to.kit;
    d.count = 0;
    assert(!reopen(&d, &t2.to));
}

static void failed_replacement(enum fault fault, int32_t expected)
{
    struct drive d = {0};
    struct sb_save_queue q;
    sb_save_init(&q, first.take.epoch);
    struct sb_placement r, next = first;
    struct sb_save_job job;
    uint8_t a[BYTES], b[BYTES];
    record(a, 1);
    record(b, 2);
    assert(sb_save_place(&q, SB_FREEZE_TO_TRACK, 0, &first, "P", &r) == SB_QUEUED);
    assert(sb_save_next(&q, 1, &job) == SB_WRITING);
    assert(write_file(&d, &q, &job, a, OK) == SB_VERIFIED);
    assert(publish(&d, &q, &r, &first, 0));
    ++next.take.epoch;
    ++next.revision;
    sb_save_init(&q, next.take.epoch); /* Even identical boot tokens cannot replace an old file. */
    assert(sb_save_place(&q, SB_QUICK_FREEZE, 0, &next, "P", &r) == SB_QUEUED);
    assert(sb_save_next(&q, 1, &job) == SB_WRITING);
    assert(write_file(&d, &q, &job, b, OK) == SB_QUEUED);
    assert(sb_save_next(&q, 1, &job) == DK_LIVE_E_IDENTITIES);
    assert(sb_save_next(&q, 2, &job) == SB_WRITING);
    assert(write_file(&d, &q, &job, b, fault) == SB_RETRY);
    assert(q.entries[0].error == expected && !publish(&d, &q, &r, &next, 0));
    assert(!memcmp(reopen(&d, &first.to), a, BYTES));
    struct sb_save_job stale = job;
    assert(sb_save_retry(&q, &r.take) == SB_QUEUED);
    assert(sb_save_next(&q, 3, &job) == SB_WRITING);
    assert(sb_save_finish(&q, &stale, 0, BYTES, 1, 1) == DK_LIVE_E_STALE);
    assert(write_file(&d, &q, &job, b, OK) == SB_VERIFIED);
    assert(sb_save_finish(&q, &job, 0, BYTES, 1, 1) == DK_LIVE_E_STALE);
    assert(!publish(&d, &q, &r, &next, 1));
    assert(!memcmp(reopen(&d, &first.to), a, BYTES));
    assert(publish(&d, &q, &r, &next, 0));
    assert(!memcmp(reopen(&d, &next.to), b, BYTES));
    assert(!memcmp(d.files[0].audio, a, BYTES));
}

static void stale_and_bounded(void)
{
    struct sb_save_queue q;
    sb_save_init(&q, first.take.epoch);
    struct sb_placement p = first, r;
    struct sb_save_job job, second;
    for (uint32_t i = 0; i < LV_SNAPSHOTS; ++i) {
        p.take.pin = i;
        p.take.token = first.take.token + i;
        assert(sb_save_place(&q, SB_QUICK_FREEZE, 0, &p, "123456789012345", &r) == SB_QUEUED);
    }
    ++p.take.token;
    assert(sb_save_place(&q, SB_QUICK_FREEZE, 0, &p, "x", &r) == DK_LIVE_E_STALE);
    p.take.pin = LV_SNAPSHOTS;
    assert(sb_save_place(&q, SB_QUICK_FREEZE, 0, &p, "x", &r) == DK_LIVE_E_ARGUMENT);
    for (uint32_t i = 0; i < LV_SNAPSHOTS; ++i) {
        assert(sb_save_next(&q, i + 1, &job) == SB_WRITING && job.take.pin == i);
        assert(sb_save_next(&q, i + 2, &second) == SB_SKIP);
        assert(sb_save_finish(&q, &job, 0, BYTES, 3, 3) == SB_VERIFIED);
    }
    assert(sb_save_next(&q, 10, &job) == SB_SKIP);
    struct sb_placement stale[] = {r, r, r, r, r, r, r};
    ++stale[0].to.project;
    ++stale[1].to.kit;
    ++stale[2].to.pattern;
    --stale[3].to.track;
    ++stale[4].take.epoch;
    ++stale[5].take.token;
    ++stale[6].revision;
    struct sb_saved_link link;
    /* If a project change is observed before a new epoch, fail closed even
     * when the supplied project and current destination agree with each other. */
    assert(sb_save_place(&q, SB_QUICK_FREEZE, 0, &stale[0], "other", &p) == DK_LIVE_E_STALE);
    assert(!sb_save_link(&q, &stale[0], &stale[0], &link));
    for (uint32_t i = 0; i < sizeof stale / sizeof stale[0]; ++i)
        assert(!sb_save_link(&q, &r, &stale[i], &link));
    assert(sb_save_link(&q, &r, &r, &link));
    link.file.prefix[0] = '/';
    char path[64];
    assert(!sb_save_path(&link.file, path));
    memset(link.file.prefix, 'A', sizeof link.file.prefix);
    assert(!sb_save_path(&link.file, path));
    sb_save_init(&q, first.take.epoch + 1);
    assert(!sb_save_link(&q, &r, &r, &link));
    assert(sb_save_place(&q, SB_QUICK_FREEZE, 0, &r, "x", &p) == DK_LIVE_E_STALE);
}

int main(void)
{
    gestures_and_reopen();
    failed_replacement(FULL, DK_FILE_E_FULL);
    failed_replacement(INTERRUPTED, DK_FILE_E_WRITE);
    failed_replacement(CORRUPT, DK_FILE_E_HASH);
    failed_replacement(SHORT, DK_FILE_E_LENGTH);
    stale_and_bounded();
    return 0;
}
