/* A native LOAD can replace the live stamp while the directory continues
 * to identify the previous save. Only carry links across the exact native
 * save of that open owner. Never infer a relationship on discovery. */
static struct {
    uint32_t epoch, destination, kit, step;
    char name[17];
    uint32_t committed[SB_PROJECT_PATTERNS];
} slot_save;

/* Real save entries, matched starts, successful native saves, checked
 * destinations, copied sectors, publications, last result and new stamp. */
volatile uint32_t sb_slot_save_probe[8];

static int slot_matches(uint32_t slot, uint32_t revision)
{
    struct sb_destination now;
    char name[17];
    if (slot >= 128 || !pattern_idle(*LV_ACTIVE_KIT) || (session.owner.kit >> 8) != slot + 1u ||
        !revision || revision == UINT32_MAX || !sb_project_owner(&now, name) ||
        now.project != revision || now.kit != session.owner.kit ||
        now.pattern != session.owner.pattern)
        return 0;
    for (unsigned i = 0; i < 16; ++i)
        if (name[i] != session.name[i])
            return 0;
    return current();
}

uint32_t sb_slot_save_begin(uint32_t slot)
{
    ++sb_slot_save_probe[0];
    if (session.view.stamp == session.owner.project || !slot_matches(slot, session.owner.project))
        return 0;
    ++sb_slot_save_probe[1];
    return session.epoch;
}

static int slot_schedule(uint32_t epoch, const struct sb_project_view *view,
                         const struct sb_destination *to, const char *name)
{
    int ok = 0;
    /* The firmware may be on its background task. Pass only a receipt to
     * the UI. A simultaneous clear invalidates it before any file opens. */
    uint32_t irq = dkrt_irq_mask();
    if (epoch == live_state.epoch && !session.closed && !project_pool.closed &&
        sb_persist.stage == IDLE && !session.io && !session.pending && !session.remove) {
        slot_save.epoch = epoch;
        slot_save.destination = to->project;
        slot_save.kit = to->kit;
        copy_fields(slot_save.name, name, sizeof slot_save.name);
        copy_fields(&session.view, view, sizeof *view);
        copy_fields(&project_pool.view, view, sizeof *view);
        slot_save.step = 0;
        sb_slot_save_probe[7] = slot_save.destination;
        ++sb_slot_save_probe[2];
        sb_persist.error = 0;
        sb_persist.phase = DK_LIVE_SAVING;
        sb_persist.stage = REVISE;
        ok = 1;
    }
    dkrt_irq_restore(irq);
    return ok;
}

void sb_slot_save_end(uint32_t slot, uint32_t epoch)
{
    if (!epoch || epoch != session.epoch || session.view.stamp == session.owner.project ||
        !slot_matches(slot, session.view.stamp))
        return;
    struct sb_destination to = {session.view.stamp, session.owner.kit, session.owner.pattern, 0};
    slot_schedule(epoch, &session.view, &to, session.name);
}

#include "resident-manage.inc"

/* Pass one checks every target, even empty patterns. Pass two creates
 * only occupied sectors, including their ID high-water marks. The original
 * sectors and audio files are immutable throughout. On retry, recheck every
 * sector already created under this particular in-memory receipt. */
static int32_t slot_save_step(void)
{
    if (slot_save.epoch != session.epoch || !slot_save.destination || !slot_save.kit)
        return DK_LIVE_E_STALE;
    if (!slot_save.step) {
        int32_t rc = owner_allowed(slot_save.kit, slot_save.destination);
        if (rc)
            return rc;
    }
    unsigned p = slot_save.step % SB_PROJECT_PATTERNS;
    int copy = slot_save.step >= SB_PROJECT_PATTERNS;
    const struct resident_header *h = &project_pool.headers[p];
    struct sb_destination from = {session.owner.project, project_pool.owner.kit + p, p, 0};
    struct sb_destination to = {slot_save.destination, slot_save.kit - session.owner.pattern + p, p,
                                0};
    uint32_t *receipt = &slot_save.committed[p];
    if (!copy || (h->revision && !*receipt)) {
        int32_t rc = sb_links_revise(&from, session.name, h->revision, h->hash, &to, slot_save.name,
                                     receipt, copy);
        if (rc)
            return rc;
        ++sb_slot_save_probe[copy ? 4 : 3];
    }
    return ++slot_save.step == 2u * SB_PROJECT_PATTERNS ? 0 : DK_IO_MORE;
}

static void slot_save_completed(int32_t rc)
{
    if (rc == DEFER_WRITE) {
        sb_persist.stage = REVISE;
        return;
    }
    if (!rc && !sb_routes_adopt(session.epoch, &session.view))
        rc = DK_LIVE_E_STALE;
    sb_slot_save_probe[6] = rc;
    if (rc) {
        if (!session.closed)
            save_error(rc);
        return;
    }
    session.owner.project = session.links.project = project_pool.owner.project =
        slot_save.destination;
    session.queue.project = slot_save.destination;
    session.owner.kit = session.links.kit = slot_save.kit;
    project_pool.owner.kit = slot_save.kit - session.owner.pattern;
    copy_fields(session.name, slot_save.name, sizeof session.name);
    copy_fields(project_pool.name, slot_save.name, sizeof project_pool.name);
    for (unsigned i = 0, end = 0; i < sizeof session.links.name; ++i) {
        if (!slot_save.name[i])
            end = 1;
        session.links.name[i] = end ? 0 : (uint8_t)slot_save.name[i];
    }
    for (unsigned p = 0; p < SB_PROJECT_PATTERNS; ++p) {
        struct resident_header *h = &project_pool.headers[p];
        if (h->revision) {
            h->hash = slot_save.committed[p];
            h->revision = 1;
            slot_save.committed[p] = 0;
        }
    }
    const struct resident_header *h = &project_pool.headers[session.owner.pattern];
    session.links.hash = h->hash;
    session.links.revision = h->revision;
    pattern_clip.clipboard = 0;
    slot_save.destination = 0;
    changed();
    sb_persist.phase = DK_LIVE_SAVED;
    ++sb_slot_save_probe[5];
}
