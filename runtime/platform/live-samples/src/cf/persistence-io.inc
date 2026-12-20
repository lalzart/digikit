/* The persistence.c session owns one I/O job at a time. Keep submission,
 * step and completion together, including synchronous post failures. */
static int32_t io_step(uint8_t *unused)
{
    (void)unused;
    if (!session.io)
        return DK_IO_MORE;
#if SB_PROJECT_RESIDENCY
    int32_t status = sb_persist.stage == REVISE ?
        resident_authorize(slot_save.destination, slot_save.kit, slot_save.name) :
        resident_authorize(session.owner.project, session.owner.kit, session.name);
    if (status)
        return status;
    if (sb_persist.stage == REVISE)
        return slot_save_step();
    return sb_persist.stage == PASTE ? pattern_store() : resident_store();
#else
    if (sb_persist.stage == RELOAD) {
        if (!current())
            sb_restore_stop();
        int32_t rc = sb_restore_step(session.io, &sb_persist.progress);
        return !rc && !owner_matches() ? DK_LIVE_E_STALE : rc;
    }
    if (!current())
        return DK_LIVE_E_STALE;
    if (sb_persist.stage == DISCOVER) {
        if (!identify(&session.owner, session.name))
            return session.expected ? DK_LIVE_E_STALE : DK_LIVE_E_CONTEXT;
        if (session.expected && (session.owner.project != session.expected ||
                                 session.owner.kit != session.view.cursor ||
                                 session.owner.pattern + 1u != (session.view.cursor & 255u)))
            return DK_LIVE_E_STALE;
        int32_t rc = sb_links_load(&session.links, &session.owner, session.name);
        return !rc && !owner_matches() ? DK_LIVE_E_STALE : rc;
    }
    if (!owner_matches())
        return DK_LIVE_E_STALE;
    if (sb_persist.stage == RESERVE)
        return sb_links_reserve(&session.links, &session.candidate);
    if (session.versions[session.target] != session.revision)
        return DK_LIVE_E_STALE;
    if (sb_persist.stage == UNLINK)
        return sb_links_remove(&session.links, &session.link.to);
    if (sb_persist.stage == LINK)
        return sb_links_put(&session.links, &session.link);
    return DK_LIVE_E_ARGUMENT;
#endif
}

#if !SB_PROJECT_RESIDENCY
/* Let the panel's normal idle reclaim protect its clipboard. Only old,
 * verified, unlinked rows may be released while a restore is waiting.
 * Give a protected pin a bounded grace period, then report a partial load. */
static int wait_for_space(int32_t rc)
{
    if (rc != DK_LIVE_E_RAM && rc != DK_LIVE_E_SNAPSHOTS && rc != DK_LIVE_E_IDENTITIES)
        return 0;
    if (!session.scanning || !current())
        return 0;
    for (unsigned pin = 0; pin < LV_SNAPSHOTS; ++pin) {
        const struct sb_save_entry *e = &session.queue.entries[pin];
        if (resident(pin, e) && !linked(&e->file)) {
            session.pressure = rc;
            session.waiting = 128;
            return 1;
        }
    }
    skip_track(rc);
    return 1;
}
#endif

static void completed(uint8_t *unused, int32_t rc)
{
    (void)unused;
    uint32_t stage = sb_persist.stage;
    session.io = 0;
    sb_persist.stage = IDLE;
    /* The UI can change owners between a successful worker and its callback. */
#if SB_PROJECT_RESIDENCY
    struct sb_project_view view;
    if (!rc && resident_view(&view) == WRONG_PROJECT)
        rc = DK_LIVE_E_STALE;
    if (stage == REVISE) {
        slot_save_completed(rc);
        return;
    }
    if (stage == PASTE) {
        pattern_completed(rc);
        return;
    }
    if (rc == DEFER_WRITE)
        return;
    if (!rc)
        resident_committed(stage);
#else
    if (!rc && !current())
        rc = DK_LIVE_E_STALE;
    if (stage == RELOAD) {
        struct sb_frozen take;
        rc = sb_restore_complete(rc, &take);
        if (rc && wait_for_space(rc))
            return;
        if (!rc) {
            const struct sb_save_file *file = &session.links.files[session.restore_track];
            struct sb_save_entry *e = &session.queue.entries[take.pin];
            copy_fields(&e->take, &take, sizeof take);
            copy_fields(&e->file, file, sizeof *file);
            e->state = SB_VERIFIED;
            rc = attach(&take, file);
            if (rc == DK_LIVE_E_STALE && current()) {
                skip_track(rc);
                return;
            }
        }
        if (!session.closed && current() &&
            (rc == DK_FILE_E_NOFILE || rc == DK_FILE_E_LENGTH || rc == DK_FILE_E_HASH ||
             rc == DK_LIVE_E_FORMAT || rc == DK_E_READ)) {
            skip_track(rc);
            return;
        }
        ++session.restore_track;
    }
#endif

    if (session.closed)
        return;
#if !SB_PROJECT_RESIDENCY
    /* Only the single-kit worker uses STALE for a superseded edit.
     * The resident worker defers that case before touching the sector,
     * so its owner and revision conflicts must remain visible. */
    if (rc == DK_LIVE_E_STALE && (stage == LINK || stage == UNLINK) &&
        session.revision != session.versions[session.target] && current())
        return;
#endif
    if (rc < 0) {
        if (stage == DISCOVER && rc == DK_LIVE_E_CONTEXT) {
            sb_persist.phase = DK_LIVE_SAVE_RAM_ONLY;
            sb_persist.error = rc;
        } else if (stage == RESERVE || stage == LINK || stage == UNLINK)
            save_error(rc);
        else
            error(rc);
        return;
    }
    if (stage == DISCOVER) {
        session.ready = session.scanning = 1;
        if (!session.expected)
            sb_save_init(&session.queue, session.epoch);
        else
            session.queue.last_id = 0;
    } else if (stage == LINK && session.revision == session.versions[session.target]) {
        session.pending &= ~(1u << session.target);
        sb_persist.tracks |= 1u << session.target;
        sb_persist.id = session.link.file.id;
#if SB_PROJECT_RESIDENCY
        /* Reusing an existing file has no new EXPORT stage. Report the
         * take just linked, even when the previous export was longer. */
        sb_persist.token = session.receipt[session.target].take.token;
        sb_persist.pin = project_pool.selected[session.target]
                             ? project_pool.selected[session.target] - 1u
                             : project_pool.writing_pin;
        sb_persist.progress = session.link.file.frames;
#endif
        sb_save_path(&session.link.file, sb_persist.path);
    } else if (stage == UNLINK && session.revision == session.versions[session.target]) {
        session.remove &= ~(1u << session.target);
    }
}

static void post(uint32_t stage)
{
#if SB_PROJECT_RESIDENCY
    if (stage == LINK)
        project_pool.writing_pin = session.receipt[session.target].take.pin;
#endif
    sb_persist.stage = stage;
    int32_t job = dkrt_io_post((uintptr_t)io_step, (uintptr_t)completed, (uint8_t *)&session);
    if (job > 0)
        session.io = job;
    else
        completed(0, job);
}
