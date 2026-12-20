/* A Sketchbook link file belongs in the DigiKit store. It contains neither
 * firmware project bytes nor volatile addresses, sample slots or pin IDs. */
#include "saved-links.h"
#include "runtime-bridge.h"
#include <dk/core/status.h>
#include <dk/platform/files.h>
#include <dk/platform/hash32.h>

enum { MAGIC = 0x53424c32u, PATH_BYTES = 80, HEADER = 64, ROW = 28, TRACKS = 16 };
/* The I/O job serializes all calls, keeping this sector off the task stack. */
static uint8_t page[HEADER + TRACKS * ROW] __attribute__((aligned(16)));
_Static_assert(sizeof page == 512, "one link sector");

static uint32_t get(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static uint32_t hash_page(void)
{
    dk_hash32 hash;
    dkrt_hash32_init((uint8_t *)&hash);
    dkrt_hash32_update((uint8_t *)&hash, page, sizeof page);
    return dkrt_hash32_finish((uint8_t *)&hash);
}

static int matches(const struct sb_links *ctx, const struct sb_destination *to)
{
    return ctx && to && ctx->project && ctx->project == to->project && ctx->kit &&
           ctx->kit == to->kit && ctx->pattern == to->pattern && to->pattern < 128 &&
           to->track < TRACKS;
}

static void hex(uint8_t *p, uint32_t v, uint32_t digits)
{
    while (digits) {
        p[--digits] = "0123456789ABCDEF"[v & 15];
        v >>= 4;
    }
}

static void path_for(const struct sb_links *ctx, uint8_t *path)
{
    static const uint8_t pattern[] =
        "sketchbook/links/00000000-00000000-00-00000000000000000000000000000000.sbl";
    _Static_assert(sizeof pattern <= PATH_BYTES, "link path overflow");
    for (uint32_t i = 0; i < sizeof pattern; ++i)
        path[i] = pattern[i];
    hex(path + 17, ctx->project, 8);
    hex(path + 26, ctx->kit, 8);
    hex(path + 35, ctx->pattern, 2);
    /* Save As can retain both the previous slot and stamp. Encode the
     * complete name, including punctuation, separately from the shortened
     * audio prefix. An unconfirmed rename never inherits a previous map. */
    for (uint32_t i = 0; i < sizeof ctx->name; ++i)
        hex(path + 38 + 2 * i, ctx->name[i], 2);
}

static int valid(const struct sb_save_file *f)
{
    char path[64];
    return (f->hash & 1u) && sb_save_path(f, path);
}

static int equal(const struct sb_save_file *a, const struct sb_save_file *b)
{
    if (a->id != b->id || a->frames != b->frames || a->hash != b->hash ||
        a->pattern != b->pattern || a->origin != b->origin)
        return 0;
    for (uint32_t i = 0; i < sizeof a->prefix; ++i) {
        if (a->prefix[i] != b->prefix[i])
            return 0;
        if (!a->prefix[i])
            return 1;
    }
    return 0;
}

static void unpack(struct sb_save_file *f, const uint8_t *p)
{
    f->id = get(p);
    f->frames = get(p + 4);
    f->hash = get(p + 8);
    f->pattern = p[12];
    f->origin = p[13];
    for (uint32_t i = 0; i < sizeof f->prefix; ++i)
        f->prefix[i] = (char)p[14 + i];
}

static int all_zero(const uint8_t *p, uint32_t count)
{
    for (uint32_t i = 0; i < count; ++i)
        if (p[i])
            return 0;
    return 1;
}

/* Stored words are big endian. Rows are indexed by destination track.
 * Each shared ID must describe exactly the same immutable audio. */
static int decode(struct sb_links *ctx)
{
    if (get(page) != MAGIC || get(page + 4) != ctx->project || get(page + 8) != ctx->kit ||
        get(page + 12) != ctx->pattern || !all_zero(page + 40, HEADER - 40))
        return 0;
    for (uint32_t i = 0; i < sizeof ctx->name; ++i)
        if (page[24 + i] != ctx->name[i])
            return 0;
    ctx->high_water = get(page + 16);
    ctx->revision = get(page + 20);
    if (!ctx->high_water || !ctx->revision)
        return 0;
    for (uint32_t i = 0; i < TRACKS; ++i) {
        const uint8_t *p = page + HEADER + i * ROW;
        struct sb_save_file *f = &ctx->files[i];
        unpack(f, p);
        if (!f->id) {
            if (!all_zero(p, ROW))
                return 0;
            continue;
        }
        if (f->id > ctx->high_water || !valid(f) || p[27])
            return 0;
        for (uint32_t j = 0; j < i; ++j)
            if (ctx->files[j].id == f->id && !equal(f, &ctx->files[j]))
                return 0;
    }
    return 1;
}

int32_t sb_links_load(struct sb_links *ctx, const struct sb_destination *to, const char *name)
{
    if (!ctx)
        return DK_LIVE_E_ARGUMENT;
    for (uint32_t i = 0; i < sizeof *ctx; ++i)
        ((uint8_t *)ctx)[i] = 0;
    if (!name || !*name || !to || !to->project || !to->kit || to->pattern >= 128 ||
        to->track >= TRACKS)
        return DK_LIVE_E_ARGUMENT;
    for (uint32_t i = 0; i < sizeof ctx->name && name[i]; ++i)
        ctx->name[i] = (uint8_t)name[i];
    ctx->project = to->project;
    ctx->kit = to->kit;
    ctx->pattern = to->pattern;
    uint8_t path[PATH_BYTES];
    path_for(ctx, path);
    DkrtStoreFile file;
    int32_t lease = dkrt_store_lease(path, &file);
    if (lease == DKRT_E_NOT_FOUND)
        return 0;
    int32_t rc = lease < 0 ? lease : DK_FILE_E_STATE;
    if (lease > 0) {
        rc = file.size == sizeof page ? dkrt_store_read(&file, 0, 1, page) : DK_FILE_E_LENGTH;
        dkrt_store_unlease(lease);
        if (!rc) {
            ctx->hash = get(file.sha);
            if (hash_page() != ctx->hash)
                rc = DK_FILE_E_HASH;
            else if (!decode(ctx))
                rc = DK_LIVE_E_FORMAT;
        }
    }
    if (rc)
        ctx->project = 0;
    return rc;
}

const struct sb_save_file *sb_links_find(const struct sb_links *ctx,
                                         const struct sb_destination *to)
{
    return matches(ctx, to) && ctx->files[to->track].id ? &ctx->files[to->track] : 0;
}

static void pack(uint8_t *p, const struct sb_save_file *f)
{
    dk_hash32_bytes(f->id, p);
    dk_hash32_bytes(f->frames, p + 4);
    dk_hash32_bytes(f->hash, p + 8);
    p[12] = (uint8_t)f->pattern;
    p[13] = (uint8_t)f->origin;
    for (uint32_t i = 0; i < 12 && f->prefix[i]; ++i)
        p[14 + i] = (uint8_t)f->prefix[i];
}

/* Check the previous table entry after acquiring the single writer. A
 * stale in-memory copy must not erase a later placement or resurrect a
 * deleted document. The staged replacement stays unnamed until close. */
static int32_t previous(const uint8_t *path, uint32_t expected)
{
    DkrtStoreFile file;
    int32_t lease = dkrt_store_lease(path, &file);
    if (lease == DKRT_E_NOT_FOUND)
        return expected ? DK_LIVE_E_STALE : 0;
    if (lease <= 0)
        return lease ? lease : DK_FILE_E_STATE;
    dkrt_store_unlease(lease);
    return file.size == sizeof page && get(file.sha) == expected ? 0 : DK_LIVE_E_STALE;
}

/* Do not report an unchanged link as committed after another writer has
 * moved that destination. A no-op needs only the table entry, not a write. */
static int32_t unchanged(const struct sb_links *ctx)
{
    uint8_t path[PATH_BYTES];
    path_for(ctx, path);
    return previous(path, ctx->hash);
}

static int32_t commit(struct sb_links *ctx, uint32_t track, const struct sb_save_file *change,
                      uint32_t high)
{
    if (ctx->revision == UINT32_MAX)
        return DK_LIVE_E_IDENTITIES;
    for (uint32_t i = 0; i < sizeof page; ++i)
        page[i] = 0;
    dk_hash32_bytes(MAGIC, page);
    dk_hash32_bytes(ctx->project, page + 4);
    dk_hash32_bytes(ctx->kit, page + 8);
    dk_hash32_bytes(ctx->pattern, page + 12);
    dk_hash32_bytes(high, page + 16);
    dk_hash32_bytes(ctx->revision + 1u, page + 20);
    for (uint32_t i = 0; i < sizeof ctx->name; ++i)
        page[24 + i] = ctx->name[i];
    for (uint32_t i = 0; i < TRACKS; ++i) {
        const struct sb_save_file *f = i == track ? change : &ctx->files[i];
        if (f && f->id)
            pack(page + HEADER + i * ROW, f);
    }
    uint8_t path[PATH_BYTES], expected[4], actual[4];
    path_for(ctx, path);
    uint32_t hash = hash_page();
    dk_hash32_bytes(hash, expected);
    int32_t h = dkrt_file_create(DK_FILES_STORE, path, sizeof page, expected,
                                 ctx->revision ? DK_FILE_REPLACE : 0);
    if (h <= 0)
        return h == DK_FILE_E_EXISTS || !h ? DK_LIVE_E_STALE : h;
    int32_t rc = ctx->revision ? previous(path, ctx->hash) : 0;
    if (!rc)
        rc = dkrt_file_write(h, 0, page, sizeof page);
    if (rc) {
        dkrt_file_abort(h);
        return rc;
    }
    rc = dkrt_file_close(h, actual);
    if (rc == DK_FILE_E_BUSY)
        dkrt_file_abort(h);
    if (rc)
        return rc;
    if (get(actual) != hash) {
        ctx->project = 0;
        return DK_FILE_E_HASH;
    }
    if (track < TRACKS)
        unpack(&ctx->files[track], page + HEADER + track * ROW);
    ctx->high_water = high;
    ++ctx->revision;
    ctx->hash = hash;
    return 0;
}

int32_t sb_links_put(struct sb_links *ctx, const struct sb_saved_link *link)
{
    if (!link || !matches(ctx, &link->to))
        return DK_LIVE_E_STALE;
    const struct sb_save_file *f = &link->file;
    if (!valid(f))
        return DK_LIVE_E_FORMAT;
    for (uint32_t i = 0; i < TRACKS; ++i)
        if (ctx->files[i].id == f->id && !equal(&ctx->files[i], f))
            return DK_LIVE_E_STALE;
    if (equal(&ctx->files[link->to.track], f))
        return unchanged(ctx);
    return commit(ctx, link->to.track, f, f->id > ctx->high_water ? f->id : ctx->high_water);
}

int32_t sb_links_remove(struct sb_links *ctx, const struct sb_destination *to)
{
    if (!matches(ctx, to))
        return DK_LIVE_E_STALE;
    return ctx->files[to->track].id ? commit(ctx, to->track, 0, ctx->high_water) : unchanged(ctx);
}

int32_t sb_links_reserve(struct sb_links *ctx, uint32_t *id)
{
    if (!ctx || !ctx->project || !id)
        return DK_LIVE_E_ARGUMENT;
    uint32_t high = ctx->high_water;
#if SB_PROJECT_RESIDENCY
    if (ctx->project_high > high)
        high = ctx->project_high;
#endif
    if (high == UINT32_MAX)
        return DK_LIVE_E_IDENTITIES;
    int32_t rc = commit(ctx, TRACKS, 0, high + 1u);
    if (!rc)
        *id = ctx->high_water;
    return rc;
}

#if SB_PROJECT_RESIDENCY
/* One scratch sector context shared exclusively by serialized workers. */
static struct sb_links next;

/* A verified CLEAR can leave its previous stamp on the card. A later
 * rename back to the old text would otherwise revive that exact namespace.
 * One add-only marker excludes every former name for just that slot/stamp.
 * Treat even a damaged marker as a refusal. Never modify an existing one. */
static void hold_path(uint8_t path[PATH_BYTES], uint32_t slot, uint32_t stamp)
{
    static const uint8_t pattern[] = "sketchbook/cleared/00000000-00.hold";
    for (unsigned i = 0; i < sizeof pattern; ++i)
        path[i] = pattern[i];
    hex(path + 19, stamp, 8);
    hex(path + 28, slot, 2);
}

int32_t sb_links_allowed(uint32_t slot, uint32_t stamp)
{
    if (slot >= 128 || !stamp || stamp == UINT32_MAX)
        return DK_LIVE_E_STALE;
    uint8_t path[PATH_BYTES];
    hold_path(path, slot, stamp);
    DkrtStoreFile file;
    int32_t lease = dkrt_store_lease(path, &file);
    if (lease == DKRT_E_NOT_FOUND)
        return 0;
    if (lease <= 0)
        return lease ? lease : DK_FILE_E_STATE;
    dkrt_store_unlease(lease);
    return DK_LIVE_E_STALE;
}

int32_t sb_links_hold(uint32_t slot, uint32_t stamp)
{
    if (slot >= 128 || !stamp || stamp == UINT32_MAX)
        return DK_LIVE_E_STALE;
    uint8_t path[PATH_BYTES], expected[4], actual[4];
    hold_path(path, slot, stamp);
    dk_hash32 hash;
    page[0] = 1;
    dkrt_hash32_init((uint8_t *)&hash);
    dkrt_hash32_update((uint8_t *)&hash, page, 1);
    uint32_t digest = dkrt_hash32_finish((uint8_t *)&hash);
    dk_hash32_bytes(digest, expected);
    int32_t h = dkrt_file_create(DK_FILES_STORE, path, 1, expected, 0);
    if (h == DK_FILE_E_EXISTS)
        return 0;
    if (h <= 0)
        return h ? h : DK_FILE_E_STATE;
    int32_t rc = dkrt_file_write(h, 0, page, 1);
    if (rc) {
        dkrt_file_abort(h);
        return rc;
    }
    rc = dkrt_file_close(h, actual);
    if (rc == DK_FILE_E_BUSY)
        dkrt_file_abort(h);
    if (rc)
        return rc;
    return get(actual) == digest ? 0 : DK_FILE_E_HASH;
}

int32_t sb_links_revise(const struct sb_destination *from, const char *name, uint32_t revision,
                        uint32_t hash, const struct sb_destination *to, const char *target_name,
                        uint32_t *receipt, int copy)
{
    if (!from || !to || !to->project || !to->kit || to->pattern != from->pattern || !target_name ||
        !*target_name || !receipt)
        return DK_LIVE_E_STALE;
    int32_t rc = sb_links_load(&next, from, name);
    if (rc)
        return rc;
    if (next.hash != hash || next.revision != revision)
        return DK_LIVE_E_STALE;
    unsigned changed = next.project != to->project || next.kit != to->kit;
    for (unsigned i = 0, end = 0; i < sizeof next.name; ++i) {
        if (!end && !target_name[i])
            end = 1;
        uint8_t value = end ? 0 : (uint8_t)target_name[i];
        changed |= next.name[i] != value;
        next.name[i] = value;
    }
    if (!changed)
        return DK_LIVE_E_STALE;
    next.project = to->project;
    next.kit = to->kit;
    next.revision = 0;
    next.hash = *receipt;
    if (!copy)
        return unchanged(&next);
    if (!revision || *receipt)
        return DK_LIVE_E_STALE;
    /* Never replace an existing destination, even one created after the
     * preflight pass. A successful close is the only copy receipt. */
    rc = commit(&next, TRACKS, 0, next.high_water);
    if (!rc)
        *receipt = next.hash;
    return rc;
}

/* A whole-pattern paste is one SBL2 replacement. Reread and validate the
 * source captured on COPY. Never retarget its immutable audio paths or
 * roll back the destination's reservation counter. Worker only. */
int32_t sb_links_paste(struct sb_links *dst, uint32_t source, uint32_t revision, uint32_t hash)
{
    if (!dst || !dst->project || source >= 128 || source == dst->pattern || dst->pattern >= 128 ||
        (dst->kit & 255u) != dst->pattern + 1u)
        return DK_LIVE_E_STALE;
    struct sb_destination from = {dst->project, dst->kit - dst->pattern + source, source, 0};
    int32_t rc = sb_links_load(&next, &from, (const char *)dst->name);
    if (rc)
        return rc;
    if (next.hash != hash || next.revision != revision)
        return DK_LIVE_E_STALE;
    next.kit = dst->kit;
    next.pattern = dst->pattern;
    next.revision = dst->revision;
    next.hash = dst->hash;
    uint32_t high = next.high_water > dst->high_water ? next.high_water : dst->high_water;
    if (!high)
        return unchanged(dst);
    rc = commit(&next, TRACKS, 0, high);
    if (!rc)
        for (unsigned i = 0; i < sizeof next; ++i)
            ((volatile uint8_t *)dst)[i] = ((const uint8_t *)&next)[i];
    return rc;
}
#endif
