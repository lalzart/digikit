#ifndef SKETCHBOOK_SAVED_LINKS_H
#define SKETCHBOOK_SAVED_LINKS_H
#include "freeze-save.h"

/* One project, kit and pattern. Keep the context in owner storage. Access
 * it serially and call load, reserve, put and remove from an I/O step only.
 * Each mutation updates RAM only after the store commits its new sector. */
struct sb_links {
    uint32_t project, kit, pattern, high_water, revision, hash;
    uint8_t name[16];
    struct sb_save_file files[16];
#if SB_PROJECT_RESIDENCY
    /* Transient minimum for new IDs only. Does not change the SBL2 sector. */
    uint32_t project_high;
#endif
};

/* Missing document means a new, empty context. Errors invalidate it.
 * All I/O methods return zero on success and a negative status otherwise.
 * A stale writer must reload before making any further decisions. */
int32_t sb_links_load(struct sb_links *ctx, const struct sb_destination *to, const char *name);
int32_t sb_links_put(struct sb_links *ctx, const struct sb_saved_link *link);
int32_t sb_links_remove(struct sb_links *ctx, const struct sb_destination *to);
const struct sb_save_file *sb_links_find(const struct sb_links *ctx,
                                         const struct sb_destination *to);

#if SB_PROJECT_RESIDENCY
int32_t sb_links_allowed(uint32_t slot, uint32_t stamp);
int32_t sb_links_hold(uint32_t slot, uint32_t stamp);
int32_t sb_links_revise(const struct sb_destination *from, const char *name, uint32_t revision,
                        uint32_t hash, const struct sb_destination *to, const char *target_name,
                        uint32_t *receipt, int copy);
int32_t sb_links_paste(struct sb_links *dst, uint32_t source, uint32_t revision, uint32_t hash);
#endif

/* Consume one per-scope ID durably, even if no link is ever published.
 * The +Drive is shared across scopes. Always create audio exclusively and
 * reserve another ID on collision. Removing a link never deletes audio. */
int32_t sb_links_reserve(struct sb_links *ctx, uint32_t *id);
#endif
