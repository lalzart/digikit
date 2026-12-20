#include "freeze-save.h"
#include <dk/platform/files.h>

/* The freestanding target has no libc for compiler-generated struct copies. */
static void copy_bytes(void *dst, const void *src, uint32_t bytes)
{
    for (uint32_t i = 0; i < bytes; ++i)
        ((uint8_t *)dst)[i] = ((const uint8_t *)src)[i];
}

static int same_take(const struct sb_frozen *a, const struct sb_frozen *b)
{
    return a->epoch == b->epoch && a->token == b->token && a->pin == b->pin &&
           a->origin == b->origin && a->frames == b->frames && a->mono == b->mono;
}

static int valid_target(const struct sb_destination *to)
{
    return to->project && to->kit && to->pattern < 128 && to->track < 16;
}

static int same_target(const struct sb_destination *a, const struct sb_destination *b)
{
    return valid_target(a) && a->project == b->project && a->kit == b->kit &&
           a->pattern == b->pattern && a->track == b->track;
}

static int safe(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

static void prefix(char out[13], const char *name)
{
    uint32_t n = 0;
    for (uint32_t i = 0; name && i < 12 && name[i]; ++i) {
        char c = name[i];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        if (safe(c))
            out[n++] = c;
    }
    if (!n)
        out[n++] = 'P';
    while (n < 13)
        out[n++] = 0;
}

static int valid_file(const struct sb_save_file *file)
{
    if (!file->id || file->pattern >= 128 || file->origin >= LV_BUFFERS || file->frames < 141 ||
        file->frames > LV_MAX_FRAMES || !file->prefix[0])
        return 0;
    for (uint32_t i = 0; i < sizeof file->prefix; ++i) {
        if (!file->prefix[i])
            return 1;
        if (!safe(file->prefix[i]))
            return 0;
    }
    return 0;
}

int sb_save_path(const struct sb_save_file *file, char out[64])
{
    if (!valid_file(file))
        return 0;
    /* Sketchbook/ECHO-B03-BUF1-0000002A. No arbitrary saved path components. */
    const char *folder = "Sketchbook/";
    uint32_t n = 0;
    while (folder[n]) {
        out[n] = folder[n];
        ++n;
    }
    for (uint32_t i = 0; file->prefix[i]; ++i)
        out[n++] = file->prefix[i];
    out[n++] = '-';
    out[n++] = (char)('A' + file->pattern / 16);
    uint32_t step = file->pattern % 16 + 1;
    out[n++] = (char)('0' + step / 10);
    out[n++] = (char)('0' + step % 10);
    out[n++] = '-';
    out[n++] = 'B';
    out[n++] = 'U';
    out[n++] = 'F';
    out[n++] = (char)('1' + file->origin);
    out[n++] = '-';
    for (uint32_t bits = 32; bits; bits -= 4)
        out[n++] = "0123456789ABCDEF"[(file->id >> (bits - 4)) & 15];
    out[n] = 0;
    return 1;
}

void sb_save_init(struct sb_save_queue *q, uint32_t epoch)
{
    q->epoch = epoch;
    q->project = q->active = q->last_id = q->count = 0;
    for (uint32_t i = 0; i < LV_SNAPSHOTS; ++i)
        q->entries[i].state = SB_SKIP;
}

static int32_t enqueue(struct sb_save_queue *q, struct sb_save_entry *e)
{
    q->pending[q->count++] = (uint8_t)e->take.pin;
    e->error = 0;
    e->state = SB_QUEUED;
    return SB_QUEUED;
}

int32_t sb_save_place(struct sb_save_queue *q, enum sb_save_action action, int32_t result,
                      const struct sb_placement *placed, const char *project,
                      struct sb_placement *receipt)
{
    if (result || (action != SB_FREEZE_TO_TRACK && action != SB_QUICK_FREEZE))
        return SB_SKIP;
    const struct sb_frozen *take = &placed->take;
    if (!q->epoch || take->epoch != q->epoch || (q->project && q->project != placed->to.project))
        return DK_LIVE_E_STALE;
    if (!placed->revision || !valid_target(&placed->to) || take->pin >= LV_SNAPSHOTS ||
        !take->token || take->token >= 0xffffu || take->origin >= LV_BUFFERS ||
        take->frames < 141 || take->frames > LV_MAX_FRAMES || take->mono > 1)
        return DK_LIVE_E_ARGUMENT;
    /* The recorder reuses a pin for the same take. Reject a second pin
     * claiming that token, or a pin changing identity within this epoch. */
    struct sb_save_entry *e = &q->entries[take->pin];
    if (e->state != SB_SKIP) {
        if (!same_take(&e->take, take))
            return DK_LIVE_E_STALE;
    } else {
        for (uint32_t i = 0; i < LV_SNAPSHOTS; ++i)
            if (q->entries[i].state && q->entries[i].take.token == take->token)
                return DK_LIVE_E_STALE;
        copy_bytes(&e->take, take, sizeof *take);
        e->file.id = e->file.hash = 0;
        e->file.frames = take->frames;
        e->file.origin = take->origin;
        e->file.pattern = placed->to.pattern;
        prefix(e->file.prefix, project);
        enqueue(q, e);
    }
    q->project = placed->to.project;
    copy_bytes(receipt, placed, sizeof *placed);
    return e->state;
}

void sb_save_prune(struct sb_save_queue *q, uint32_t keep)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < q->count; ++i) {
        uint32_t pin = q->pending[i];
        if (keep & (1u << pin))
            q->pending[n++] = (uint8_t)pin;
        else
            q->entries[pin].state = SB_SKIP;
    }
    q->count = n;
}

int32_t sb_save_retry(struct sb_save_queue *q, const struct sb_frozen *take)
{
    if (take->pin >= LV_SNAPSHOTS)
        return DK_LIVE_E_ARGUMENT;
    struct sb_save_entry *e = &q->entries[take->pin];
    if (e->state != SB_RETRY || !same_take(&e->take, take))
        return DK_LIVE_E_STALE;
    return enqueue(q, e);
}

int32_t sb_save_next(struct sb_save_queue *q, uint32_t id, struct sb_save_job *job)
{
    if (!q->count || q->active)
        return SB_SKIP;
    if (id <= q->last_id)
        return DK_LIVE_E_IDENTITIES;
    struct sb_save_entry *e = &q->entries[q->pending[0]];
    e->file.id = id;
    if (!sb_save_path(&e->file, job->path))
        return DK_FILE_E_PATH;
    copy_bytes(&job->take, &e->take, sizeof e->take);
    job->id = q->active = q->last_id = id;
    e->state = SB_WRITING;
    --q->count;
    for (uint32_t i = 0; i < q->count; ++i)
        q->pending[i] = q->pending[i + 1];
    return SB_WRITING;
}

int32_t sb_save_finish(struct sb_save_queue *q, const struct sb_save_job *job, int32_t result,
                       uint32_t physical_bytes, uint32_t stream_hash, uint32_t close_hash)
{
    if (!q->active || q->active != job->id || job->take.pin >= LV_SNAPSHOTS)
        return DK_LIVE_E_STALE;
    struct sb_save_entry *e = &q->entries[job->take.pin];
    if (e->state != SB_WRITING || e->file.id != job->id || !same_take(&e->take, &job->take))
        return DK_LIVE_E_STALE;
    q->active = 0;
    if (result == DK_FILE_E_EXISTS)
        return enqueue(q, e);
    if (!result && physical_bytes != sb_take_bytes(e->take.frames, !e->take.mono))
        result = DK_FILE_E_LENGTH;
    if (!result && (!(stream_hash & 1u) || stream_hash != close_hash))
        result = DK_FILE_E_HASH;
    if (result) {
        e->error = result;
        e->state = SB_RETRY;
        return SB_RETRY;
    }
    e->file.hash = close_hash;
    e->state = SB_VERIFIED;
    return SB_VERIFIED;
}

int sb_save_link(const struct sb_save_queue *q, const struct sb_placement *receipt,
                 const struct sb_placement *current, struct sb_saved_link *out)
{
    const struct sb_frozen *take = &receipt->take;
    if (take->pin >= LV_SNAPSHOTS || take->epoch != q->epoch || receipt->to.project != q->project ||
        !same_target(&receipt->to, &current->to) || !receipt->revision ||
        receipt->revision != current->revision || !same_take(take, &current->take))
        return 0;
    const struct sb_save_entry *e = &q->entries[take->pin];
    if (e->state != SB_VERIFIED || !same_take(take, &e->take))
        return 0;
    copy_bytes(&out->to, &receipt->to, sizeof out->to);
    copy_bytes(&out->file, &e->file, sizeof out->file);
    return 1;
}

int sb_save_restore(const struct sb_saved_link *link, const struct sb_destination *to,
                    uint32_t physical_bytes, uint32_t hash)
{
    return same_target(&link->to, to) && valid_file(&link->file) && (hash & 1u) &&
           hash == link->file.hash && (physical_bytes == sb_take_bytes(link->file.frames, 1) ||
                                      physical_bytes == sb_take_bytes(link->file.frames, 0));
}
