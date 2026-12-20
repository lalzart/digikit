/* Before changing a track, leave enough room even if every other
 * pending placement creates a distinct path. At capacity a single-owner
 * replacement or another reference to an existing file still fits. */
int sb_persist_accepts(uint32_t row, uint32_t track)
{
    if (row < LV_BUFFERS || row >= LV_BUFFERS + LV_SNAPSHOTS || track >= 16 || !session.ready ||
        !current())
        return 0;
    unsigned pin = row - LV_BUFFERS;
    const struct sb_save_entry *entry = &session.queue.entries[pin];
    /* Reusing a different pattern's filename requires a stable destination
     * sector. Refuse before changing the route, even with spare capacity. */
    if (session.io && entry->file.pattern != session.owner.pattern &&
        (entry->state == SB_VERIFIED || entry->state == SB_RETRY))
        return 0;
    unsigned outstanding = sb_persist.stage == LINK;
    for (unsigned pending = session.pending; pending; pending &= pending - 1u)
        ++outstanding;
    if (project_pool.unique + outstanding < SB_RESIDENT_TAKES)
        return 1;
    if (outstanding || session.io)
        return 0;
    unsigned old = project_pool.sources[session.owner.pattern][track];
    if (old && project_pool.refs[old - 1u].tracks == 1)
        return 1;
    if (entry->state != SB_VERIFIED)
        return 0;
    const struct sb_save_file *file = &entry->file;
    for (unsigned t = 0; t < 16; ++t) {
        const struct sb_save_file *other = &session.links.files[t];
        if (file->id == other->id && !same_file(file, other))
            return 0; /* This alias would need a fresh filename. */
    }
    return file_index(file, old) > 0;
}

enum { WRONG_PROJECT = -1, SWITCHING = 0, SAME_PROJECT = 1, DEFER_WRITE = -32001 };

/* Recheck capacity under the serialized worker before the link write.
 * The UI callback updates the compact directory only after commit. */
static int32_t resident_store(void)
{
    unsigned p = session.owner.pattern, t = session.target;
    if (sb_persist.stage == RESERVE) {
        /* SRC can share an existing file on any pattern. Allocate after
         * the entire project's durable high water so new IDs cannot clash
         * when those paths later appear together in a single SBL2 map. */
        uint32_t high = 0;
        for (unsigned i = 0; i < SB_PROJECT_PATTERNS; ++i)
            if (project_pool.headers[i].high_water > high)
                high = project_pool.headers[i].high_water;
        session.links.project_high = high;
        return sb_links_reserve(&session.links, &session.candidate);
    }
    if (t >= 16)
        return DK_LIVE_E_STALE;
    /* The owner was authorized before this check. A newer local edit
     * supersedes this request even if playback has moved to another kit.
     * Let the next tick process it against the same saved destination. */
    if (session.versions[t] != session.revision)
        return DEFER_WRITE;
    if (sb_persist.stage == UNLINK)
        return sb_links_remove(&session.links, &session.link.to);
    if (sb_persist.stage != LINK || project_pool.writing_pin > LV_SNAPSHOTS)
        return DK_LIVE_E_ARGUMENT;
    int32_t id = file_index(&session.link.file, project_pool.sources[p][t]);
    if (id <= 0)
        return id ? id : DK_LIVE_E_STALE;
    project_pool.writing_id = (uint32_t)id;
    return sb_links_put(&session.links, &session.link);
}

static void resident_committed(uint32_t stage)
{
    unsigned p = session.owner.pattern;
    resident_header_save(p);
    if (stage == LINK) {
        unsigned pin = project_pool.writing_pin;
        index_track(p, session.target, project_pool.writing_id,
                    pin < LV_SNAPSHOTS ? pin + 1u : 0);
        if (pin < LV_SNAPSHOTS && session.revision == session.versions[session.target]) {
            /* Hold the original map until this descriptor transfer has
             * finished. A pattern change never redirects the receipt. */
            project_pool.handoff = project_pool.writing_id;
            project_pool.destination = session.target;
            project_pool.source_version = session.revision;
            project_pool.source_pin = pin;
            project_pool.source_token = session.receipt[session.target].take.token;
        }
    } else if (stage == UNLINK)
        index_track(p, session.target, 0, 0);
}

/* Poll on the UI tick, never in the frame ISR. A failed or unsupported
 * transfer leaves a verified file and its original F route intact. */
static int resident_handoff(void)
{
    unsigned id = project_pool.handoff;
    if (!id)
        return 0;
    if (live_state.phase != LV_IDLE)
        return 1;
    unsigned pin = project_pool.source_pin, token = project_pool.source_token;
    unsigned gen = live_state.snapshots[pin].generation;
    unsigned t = project_pool.destination, p = session.owner.pattern;
    struct resident_refs *r = &project_pool.refs[id - 1u];
    if (!gen || gen > LV_GENERATIONS || live_state.takes[gen - 1u].token != token ||
        project_pool.sources[p][t] != id || (r->pin && r->pin != pin + 1u))
        goto fallback;
    unsigned row = live_state.project_row[gen - 1u];
    if (!row) {
        for (unsigned i = 0; i < SB_RESIDENT_TAKES; ++i)
            if (!live_state.resident[i]) {
                if (sb_pin_handoff(pin, i, token) >= 0)
                    return 1;
                break;
            }
        goto fallback;
    }
    if (row > SB_RESIDENT_TAKES || live_state.resident[row - 1u] != gen ||
        (r->row && (r->row != row || r->token != token)))
        goto fallback;
    uint32_t mask = dkrt_irq_mask();
    if (!project_pool.closed && session.epoch == live_state.epoch && !session.closed) {
        ex_relink_resident(row - 1u);
        if (r->pin)
            project_pool.pin_links[pin] -= r->tracks;
        r->pin = 0;
        r->token = (uint16_t)token;
        r->row = (uint16_t)row;
        if (!project_pool.by_row[row - 1u])
            project_pool.by_row[row - 1u] = (uint16_t)id;
        if (session.versions[t] == project_pool.source_version)
            sb_routes_promote(p, t, pin, row - 1u);
        /* route_edit advances the SRC binding revision. Keep the session
         * revision stable so handoff won't cancel a held SONG or clipboard. */
    }
    dkrt_irq_restore(mask);
fallback:
    project_pool.handoff = 0;
    return 0;
}

/* Reconstitute only the foreground sector. No lookup or disk read on
 * the audio thread, or any storage job during a pattern change. */
static void resident_select(unsigned p, uint32_t kit, uint32_t pattern,
                            const struct sb_project_view *view)
{
    session.kit = kit;
    session.pattern = pattern;
    session.owner.kit = view->cursor;
    session.owner.pattern = p;
    copy_fields(&session.view, view, sizeof *view);
    const struct resident_header *h = &project_pool.headers[p];
    session.links.project = session.owner.project;
    session.links.kit = session.owner.kit;
    session.links.pattern = p;
    session.links.high_water = h->high_water;
    session.links.revision = h->revision;
    session.links.hash = h->hash;
    /* All sectors are loaded with the same canonical project name. */
    session.queue.last_id = 0;
    session.candidate = session.attempts = 0;
    sb_persist.tracks = 0;
    for (unsigned t = 0; t < 16; ++t) {
        struct sb_save_file *file = &session.links.files[t];
        unsigned id = project_pool.sources[p][t];
        if (id) {
            copy_fields(file, &project_pool.files[id - 1u], sizeof *file);
            sb_persist.tracks |= 1u << t;
        } else {
            for (unsigned i = 0; i < sizeof *file; ++i)
                ((volatile uint8_t *)file)[i] = 0;
        }
    }
    changed();
    sb_routes_recall(session.epoch, kit);
}

/* Derive warnings from committed identities, not the current DSP occupants.
 * Keep in-progress saves, retry prompts and session errors authoritative. */
static void resident_report_missing(dk_live_save_context *out)
{
    if (!session.ready || (out->phase != DK_LIVE_RESTORED && out->phase != DK_LIVE_SAVED &&
                           out->phase != DK_LIVE_SAVE_READY))
        return;
    uint32_t skipped = 0;
    for (unsigned t = 0; t < 16; ++t) {
        unsigned id = project_pool.sources[session.owner.pattern][t];
        if (!id || !project_pool.file_error[id - 1u])
            continue;
        if (!skipped)
            out->error = project_pool.file_error[id - 1u];
        skipped |= 1u << t;
    }
    if (skipped) {
        out->tracks &= ~skipped;
        out->phase = DK_LIVE_SAVE_PARTIAL;
        out->frames = skipped;
    }
}

static void resident_start(void)
{
    session.epoch = project_pool.epoch;
    session.owner.project = project_pool.owner.project;
    copy_fields(session.name, project_pool.name, sizeof session.name);
    sb_save_init(&session.queue, session.epoch);
    unsigned p = (project_pool.view.cursor & 255u) - 1u;
    resident_select(p, project_pool.kit + p * ROUTE_KIT_STRIDE,
                    project_pool.pattern + p * ROUTE_PATTERN_STRIDE, &project_pool.view);
    session.ready = session.started = 1;
}

int sb_persist_editable(uint32_t kit)
{
    return !managing && session.ready && kit == session.kit && current() && sb_routes_editable(kit) &&
           sb_persist.stage != PASTE && sb_persist.stage != REVISE &&
           sb_persist.phase != DK_LIVE_SAVE_FAILED && sb_persist.phase != DK_LIVE_SAVE_RETRYABLE;
}

/* A split view is transient. Do not redirect an outstanding write or
 * consume its receipt until the sequencer exposes a coherent owner. */
static int resident_view(struct sb_project_view *view)
{
    if (!sb_available() || session.closed || session.epoch != live_state.epoch ||
        project_pool.closed)
        return WRONG_PROJECT;
    sb_project_observe(view);
    if (!view->cursor)
        return SWITCHING;
    if (view->stamp != project_pool.view.stamp ||
        (view->cursor >> 8) != (project_pool.view.cursor >> 8))
        return WRONG_PROJECT;
    for (unsigned i = 0; i < 4; ++i)
        if (view->name[i] != project_pool.view.name[i])
            return WRONG_PROJECT;
    return (view->cursor & 255u) - 1u < SB_PROJECT_PATTERNS ? SAME_PROJECT : SWITCHING;
}

/* The saved revision belongs to the whole project. The link write still
 * uses the ORIGINAL map and target, even if the transport has moved on. */
static int32_t resident_authorize(uint32_t expected, uint32_t kit, const char *expected_name)
{
    struct sb_project_view view;
    int state = resident_view(&view);
    if (state != SAME_PROJECT)
        return state == SWITCHING ? DEFER_WRITE : DK_LIVE_E_STALE;
    struct sb_destination owner;
    char name[17];
    if (!sb_project_owner(&owner, name)) {
        struct sb_project_view after;
        if (resident_view(&after) != WRONG_PROJECT && after.cursor != view.cursor)
            return DEFER_WRITE;
        return DK_LIVE_E_STALE;
    }
    if (owner.project != expected || (owner.kit >> 8) != (kit >> 8))
        return DK_LIVE_E_STALE;
    for (unsigned i = 0; i < 16; ++i)
        if (name[i] != expected_name[i])
            return DK_LIVE_E_STALE;
    if (owner.kit != view.cursor)
        return DEFER_WRITE;
    return 0;
}

static int resident_follow(void)
{
    struct sb_project_view view;
    int state = resident_view(&view);
    if (state != SAME_PROJECT)
        return state;
    unsigned p = (view.cursor & 255u) - 1u;
    uint32_t kit = *LV_ACTIVE_KIT;
    if (!sb_routes_editable(kit))
        return SWITCHING;
    if (session.io || project_pool.handoff || session.pending || session.remove || session.queue.count ||
        session.queue.active || sb_persist.stage != IDLE ||
        sb_persist.phase == DK_LIVE_SAVE_FAILED || sb_persist.phase == DK_LIVE_SAVE_RETRYABLE ||
        p == session.owner.pattern)
        return SAME_PROJECT;
    resident_select(p, kit, *LV_ACTIVE_PATTERN, &view);
    sb_persist.phase = sb_persist.tracks ? DK_LIVE_RESTORED : DK_LIVE_SAVE_READY;
    return SAME_PROJECT;
}
