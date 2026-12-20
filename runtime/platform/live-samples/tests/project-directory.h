/* Host-only prototype. The input is a validated SBL2 sector. Build in an
 * unpublished directory and discard the entire scan if any map is rejected.
 * Project IDs are 1-based and never recycled inside this directory. */
#ifndef SKETCHBOOK_PROJECT_DIRECTORY_MODEL_H
#define SKETCHBOOK_PROJECT_DIRECTORY_MODEL_H
#include <string.h>
#include "../src/cf/saved-links.h"

enum { PROJECT_TAKES = 1024, PROJECT_PATTERNS = 128, PROJECT_TRACKS = 16 };
struct project_routes {
    uint16_t take[PROJECT_TRACKS];
};
struct project_directory {
    uint32_t epoch, revision, slot;
    uint8_t name[16];
    struct project_routes routes[PROJECT_PATTERNS];
    uint8_t indexed[PROJECT_PATTERNS];
    struct sb_save_file files[PROJECT_TAKES];
    uint16_t links[PROJECT_TAKES], token[PROJECT_TAKES], size;
};

static void project_start(struct project_directory *d, uint32_t epoch, const struct sb_links *map)
{
    memset(d, 0, sizeof *d);
    d->epoch = epoch;
    d->revision = map->project;
    d->slot = map->kit >> 8;
    memcpy(d->name, map->name, sizeof d->name);
}

/* Intern only during preload. Compare the entire path key, then verify
 * content metadata. A numeric ID is unique only within its original map. */
static int project_intern(struct project_directory *d, const struct sb_save_file *file)
{
    if (!file->id)
        return 0;
    for (unsigned i = 0; i < d->size; ++i) {
        const struct sb_save_file *f = &d->files[i];
        if (f->id == file->id && f->pattern == file->pattern && f->origin == file->origin &&
            !strncmp(f->prefix, file->prefix, sizeof f->prefix)) {
            if (f->frames != file->frames || f->hash != file->hash)
                return DK_LIVE_E_STALE;
            return (int)i + 1;
        }
    }
    if (d->size >= PROJECT_TAKES)
        return DK_LIVE_E_IDENTITIES;
    d->files[d->size] = *file;
    return ++d->size;
}

static int project_index(struct project_directory *d, const struct sb_links *map)
{
    unsigned p = map->pattern;
    if (!d->epoch || !d->revision || !d->slot || d->slot > 128 || map->project != d->revision ||
        p >= PROJECT_PATTERNS || d->indexed[p] || map->kit != (d->slot << 8) + p + 1 ||
        memcmp(map->name, d->name, sizeof d->name))
        return DK_LIVE_E_STALE;
    struct project_routes next;
    unsigned before = d->size;
    for (unsigned t = 0; t < PROJECT_TRACKS; ++t) {
        int id = project_intern(d, &map->files[t]);
        if (id < 0) {
            d->size = before;
            return id;
        }
        next.take[t] = (uint16_t)id;
    }
    for (unsigned t = 0; t < PROJECT_TRACKS; ++t)
        if (next.take[t])
            ++d->links[next.take[t] - 1];
    d->routes[p] = next;
    d->indexed[p] = 1;
    return 0;
}

/* The caller must validate the native owner and publish a complete route
 * set at the audio boundary. This only prepares it. A missing descriptor
 * cannot publish a partly updated kit. Zero means keep the native source. */
static int project_prepare(const struct project_directory *d, uint32_t epoch, unsigned p,
                           uint16_t native_mask, struct project_routes *out)
{
    if (!epoch || epoch != d->epoch || p >= PROJECT_PATTERNS || !d->indexed[p])
        return DK_LIVE_E_STALE;
    struct project_routes next = d->routes[p];
    for (unsigned t = 0; t < PROJECT_TRACKS; ++t) {
        if (native_mask & (1u << t))
            next.take[t] = 0;
        unsigned id = next.take[t];
        if (id && (id > d->size || !d->token[id - 1]))
            return DK_LIVE_E_EMPTY;
    }
    *out = next;
    return 0;
}
#endif
