/* Scan one saved project on the storage worker. Only the active writer
 * needs a full link sector. All other patterns keep a compact file index
 * and the revision information required to commit a later edit. */
#include "arena.h"
#include "resident-routes.h"
extern uint32_t dkrt_irq_mask(void);
extern void dkrt_irq_restore(uint32_t);
_Static_assert(SB_RESIDENT_TAKES <= LV_GENERATIONS, "one generation per project take");
_Static_assert(SB_RESIDENT_TAKES <= UINT16_MAX, "compact project file references");
struct resident_header {
    uint32_t high_water, revision, hash;
};
struct resident_refs {
    uint16_t tracks, pin; /* One-based session pin, zero for a restored file. */
    uint16_t token, row; /* Confirmed generation and one-based DSP row. */
};
static struct {
    struct sb_project_view view;
    struct sb_destination owner;
    char name[17];
    struct resident_header headers[SB_PROJECT_PATTERNS];
    struct sb_save_file files[SB_RESIDENT_TAKES];
    uint16_t sources[SB_PROJECT_PATTERNS][16];
    struct resident_refs refs[SB_RESIDENT_TAKES];
    int16_t file_error[SB_RESIDENT_TAKES]; /* Indexed by file, never by reused DSP row. */
    uint16_t pin_links[LV_SNAPSHOTS];
    uint16_t by_row[SB_RESIDENT_TAKES], selected[16];
    uint32_t handoff, destination, source_pin, source_token, source_version;
    /* loaded counts files visited, including skipped paths. Only confirmed
     * transfers receive a row and increment sb_project_probe[3]. */
    uint32_t epoch, kit, pattern, maps, unique, loaded, verify, writing_pin, writing_id;
    volatile int32_t io;
    volatile uint32_t closed;
} project_pool;

#include "resident-hold.inc"

/* Map loads, stream preparations, reader steps, successful commitments,
 * frame publication count and the three most recent job fields. */
volatile uint32_t sb_project_probe[8];

/* Zero means the sequencer and UI disagree temporarily. A change of
 * pattern alone does not discard a partially loaded project. */
static int preload_position(struct sb_project_view *now)
{
    if (project_pool.closed || !sb_available() || !project_pool.epoch ||
        project_pool.epoch != live_state.epoch)
        return -1;
    sb_project_observe(now);
    if (!now->cursor)
        return 0;
    unsigned p = (now->cursor & 255u) - 1u;
    if (p >= SB_PROJECT_PATTERNS || now->stamp != project_pool.view.stamp ||
        (now->cursor >> 8) != (project_pool.view.cursor >> 8))
        return -1;
    for (unsigned i = 0; i < 4; ++i)
        if (now->name[i] != project_pool.view.name[i])
            return -1;
    return *LV_ACTIVE_KIT == project_pool.kit + p * ROUTE_KIT_STRIDE &&
           *LV_ACTIVE_PATTERN == project_pool.pattern + p * ROUTE_PATTERN_STRIDE;
}

/* Only the worker may consult the saved listing. A split cursor after a
 * transfer leaves the project unpublished until a stable recheck. */
static int32_t preload_owner(void)
{
    struct sb_project_view view;
    int state = preload_position(&view);
    if (state < 0)
        return DK_LIVE_E_STALE;
    if (!state)
        return DK_IO_MORE;
    struct sb_destination now;
    char name[17];
    if (!sb_project_owner(&now, name)) {
        struct sb_project_view after;
        state = preload_position(&after);
        if (state >= 0 && (!state || after.cursor != view.cursor))
            return DK_IO_MORE;
        return !project_pool.maps && state > 0 ? DK_LIVE_E_CONTEXT : DK_LIVE_E_STALE;
    }
    if (now.kit != view.cursor || now.pattern != (view.cursor & 255u) - 1u)
        return DK_IO_MORE;
    if (!project_pool.maps) {
        int32_t rc = owner_allowed(now.kit, now.project);
        if (rc)
            return rc;
        project_pool.owner.project = now.project;
        project_pool.owner.kit = now.kit - now.pattern;
        for (unsigned i = 0; i < sizeof project_pool.name; ++i)
            project_pool.name[i] = name[i];
        return 0;
    }
    if (now.project != project_pool.owner.project)
        return DK_LIVE_E_STALE;
    for (unsigned i = 0; i < 16; ++i)
        if (name[i] != project_pool.name[i])
            return DK_LIVE_E_STALE;
    return 0;
}

#include "resident-directory.inc"

static int32_t preload_step(uint8_t *arg)
{
    (void)arg;
    if (!project_pool.io)
        return DK_IO_MORE;
    if (sb_persist.stage == RELOAD) {
        struct sb_project_view now;
        if (preload_position(&now) < 0)
            sb_restore_stop();
        ++sb_project_probe[2];
        int32_t rc = sb_restore_step(project_pool.io, &sb_persist.progress);
        /* Only errors from this reader can be skipped. A failed worker
         * post, map scan, owner check or DSP transfer remains fatal. */
        if (rc == DK_FILE_E_NOFILE || rc == DK_FILE_E_LENGTH || rc == DK_FILE_E_HASH ||
            rc == DK_LIVE_E_FORMAT) {
            project_pool.file_error[project_pool.loaded] = (int16_t)rc;
            project_pool.verify = 1;
        }
        if (rc)
            return rc;
    } else {
        /* One sector per worker turn. Yield to other jobs without waiting
         * for a separate UI callback on each of the 128 patterns. */
        int32_t rc = preload_owner();
        if (rc)
            return rc == DK_IO_MORE ? 0 : rc;
        project_pool.verify = 0;
        unsigned p = project_pool.maps;
        if (p == SB_PROJECT_PATTERNS)
            return 0;
        struct sb_destination target = {project_pool.owner.project, project_pool.owner.kit + p, p,
                                        0};
        ++sb_project_probe[0];
        rc = sb_links_load(&session.links, &target, project_pool.name);
        if (rc)
            return rc;
        resident_header_save(p);
        for (unsigned t = 0; t < 16; ++t) {
            int32_t id = file_index(&session.links.files[t], 0);
            if (id < 0)
                return id;
            index_track(p, t, (unsigned)id, 0);
        }
        if (++project_pool.maps < SB_PROJECT_PATTERNS)
            return DK_IO_MORE;
    }
    int32_t rc = preload_owner();
    project_pool.verify = rc == DK_IO_MORE;
    return project_pool.verify ? 0 : rc;
}

static void preload_close(void)
{
    if (project_pool.epoch && !project_pool.closed) {
        project_pool.closed = 1;
        sb_routes_clear();
        sb_persist.error = DK_LIVE_E_STALE;
        sb_persist.phase = DK_LIVE_SAVE_FAILED;
        if (sb_persist.stage == RELOAD)
            sb_restore_stop();
    }
}

static void preload_error(int32_t rc)
{
    sb_persist_close();
    sb_persist.error = rc;
    sb_persist.phase = DK_LIVE_SAVE_FAILED;
}

static int32_t preload_finish_file(int32_t rc, int state)
{
    struct sb_frozen take;
    int32_t result = sb_restore_complete(rc, &take);
    unsigned index = project_pool.loaded;
    if (index >= project_pool.unique || state < 0)
        return DK_LIVE_E_STALE;
    if (result) {
        /* Require the exact error observed by the reader. DISCOVER must
         * recheck ownership even if this was the last file in the bank. */
        if (!project_pool.verify || result != project_pool.file_error[index])
            return result;
        ++project_pool.loaded;
        return 0;
    }
    if (take.epoch != project_pool.epoch || take.pin != index || !take.token ||
        take.token >= 0xffffu || take.frames != project_pool.files[index].frames)
        return DK_LIVE_E_STALE;
    project_pool.refs[index].token = (uint16_t)take.token;
    project_pool.refs[index].row = project_pool.by_row[index] = (uint16_t)(index + 1u);
    live_state.resident[index] = live_state.project_row[index] = (uint16_t)(index + 1u);
    sb_persist.pin = index;
    sb_persist.token = take.token;
    sb_persist.id = ++project_pool.loaded;
    ++sb_project_probe[3];
    return 0;
}

static void preload_done(uint8_t *arg, int32_t rc)
{
    (void)arg;
    uint32_t stage = sb_persist.stage;
    project_pool.io = 0;
    sb_persist.stage = IDLE;
    struct sb_project_view now;
    int state = preload_position(&now);
    if (!rc && state < 0)
        rc = DK_LIVE_E_STALE;
    if (rc == DK_LIVE_E_CONTEXT && stage == DISCOVER && !project_pool.maps && state >= 0) {
        /* NEW PROJECT and an unconfirmed listing claim no resources.
         * Let automatic discovery try again after native SAVE PROJECT AS. */
        project_pool.epoch = 0;
        sb_persist.phase = DK_LIVE_SAVE_RAM_ONLY;
        sb_persist.error = rc;
        return;
    }
    if (stage == RELOAD)
        rc = preload_finish_file(rc, state);
    sb_project_probe[5] = stage;
    sb_project_probe[6] = (uint32_t)rc;
    sb_project_probe[7] = project_pool.unique;
    if (rc)
        preload_error(rc);
}

static void preload_tick(void)
{
    if (project_pool.io && sb_persist.stage == RELOAD)
        sb_restore_resume();
    if (project_pool.io || project_pool.closed || sb_persist.phase != DK_LIVE_RESTORING)
        return;
    struct sb_project_view now;
    int state = preload_position(&now);
    if (state < 0) {
        preload_error(DK_LIVE_E_STALE);
        return;
    }
    if (!state || live_state.phase != LV_IDLE)
        return;
    if (project_pool.maps < SB_PROJECT_PATTERNS || project_pool.verify)
        sb_persist.stage = DISCOVER;
    else if (project_pool.loaded < project_pool.unique) {
        unsigned index = project_pool.loaded;
        ++sb_project_probe[1];
        int32_t rc = sb_restore_resident(&project_pool.files[index], index);
        if (rc) {
            preload_error(rc);
            return;
        }
        sb_persist.progress = 0;
        sb_persist.stage = RELOAD;
    } else {
        project_pool.view.cursor = now.cursor;
        int published =
            sb_routes_publish(project_pool.epoch, project_pool.kit, project_pool.pattern,
                              project_pool.sources, &project_pool.view);
        state = preload_position(&now);
        if (!published && state >= 0 && (!state || now.cursor != project_pool.view.cursor))
            return; /* The sequencer moved while route publication was being prepared. */
        if (!published || state < 0) {
            sb_routes_clear();
            preload_error(DK_LIVE_E_STALE);
            return;
        }
        ++sb_project_probe[4];
        sb_persist.phase = project_pool.loaded ? DK_LIVE_RESTORED : DK_LIVE_SAVE_READY;
        resident_start();
        return;
    }
    int32_t job =
        dkrt_io_post((uintptr_t)preload_step, (uintptr_t)preload_done, (uint8_t *)&project_pool);
    if (job > 0)
        project_pool.io = job;
    else
        preload_done(0, job ? job : DK_LIVE_E_LOAD);
}

static void preload_open(void)
{
    if (project_pool.epoch || project_pool.closed || session.closed || !sb_available() ||
        live_state.phase != LV_IDLE || !live_state.epoch || live_state.snapshots_issued)
        return;
    /* A switch between the cursor and the two pointer reads would derive
     * a wrong A01 base and make every future view appear split. */
    struct sb_project_view view, check;
    uint32_t epoch = live_state.epoch;
    sb_project_observe(&view);
    unsigned p = (view.cursor & 255u) - 1u;
    uint32_t kit = *LV_ACTIVE_KIT, pattern = *LV_ACTIVE_PATTERN;
    sb_project_observe(&check);
    if (p >= SB_PROJECT_PATTERNS || kit <= p * ROUTE_KIT_STRIDE ||
        pattern <= p * ROUTE_PATTERN_STRIDE || view.cursor != check.cursor ||
        view.stamp != check.stamp || kit != *LV_ACTIVE_KIT || pattern != *LV_ACTIVE_PATTERN ||
        epoch != live_state.epoch || !sb_available())
        return;
    for (unsigned i = 0; i < 4; ++i)
        if (view.name[i] != check.name[i])
            return;
    for (unsigned i = 0; i < LV_BUFFERS; ++i)
        if (live_state.live[i])
            return;
    for (unsigned i = 0; i < 8; ++i)
        sb_project_probe[i] = 0;
    project_pool.kit = kit - p * ROUTE_KIT_STRIDE;
    project_pool.pattern = pattern - p * ROUTE_PATTERN_STRIDE;
    project_pool.view.cursor = view.cursor;
    project_pool.view.stamp = view.stamp;
    for (unsigned i = 0; i < 4; ++i)
        project_pool.view.name[i] = view.name[i];
    project_pool.epoch = epoch;
    sb_routes_snapshot(epoch, project_pool.kit);
    sb_persist.error = 0;
    sb_persist.phase = DK_LIVE_RESTORING;
}
