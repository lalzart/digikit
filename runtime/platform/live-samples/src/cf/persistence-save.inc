/* Export and retry share the pending receipts and active job in persistence.c.
 * The tick selects work and the I/O callbacks advance posted stages. */
static void finish_audio(int32_t rc)
{
    struct sb_save_job *job = &session.job;
    uint32_t bytes = 0, a = 0, b = 0;
    if (!rc)
        rc = lv_export_receipt(job->take.epoch, job->take.token, &bytes, &a, &b);
    sb_persist.stage = IDLE;
    int32_t state = sb_save_finish(&session.queue, job, rc, bytes, a, b);
    uint32_t keep = pending_pins();
    if (!(keep & (1u << job->take.pin))) {
        sb_save_prune(&session.queue, keep);
        session.attempts = 0;
        return;
    }
    if (state == SB_QUEUED && ++session.attempts <= 16)
        return;
    session.attempts = 0;
    if (state != SB_VERIFIED) {
        if (state == SB_RETRY)
            rc = session.queue.entries[job->take.pin].error;
        save_error(rc ? rc : DK_LIVE_E_READBACK);
        /* A bad audio receipt cannot publish. The immutable pin can be
         * written under a fresh exclusive name. A map hash failure still
         * requires reloading the owner and is never retried this way. */
        if (state == SB_RETRY && (rc == DK_FILE_E_HASH || rc == DK_FILE_E_LENGTH))
            sb_persist.phase = DK_LIVE_SAVE_RETRYABLE;
    }
}

static void save_next(void)
{
    if (!session.candidate) {
        post(RESERVE);
        return;
    }
    struct sb_save_job *job = &session.job;
    int32_t rc = sb_save_next(&session.queue, session.candidate, job);
    session.candidate = 0;
    if (rc != SB_WRITING) {
        error(rc < 0 ? rc : DK_LIVE_E_CONTEXT);
        return;
    }
    uint32_t gen = live_state.snapshots[job->take.pin].generation;
    if (!gen || gen > LV_GENERATIONS) {
        finish_audio(DK_LIVE_E_STALE);
        return;
    }
    rc = lv_export_take(gen - 1u, job->take.token, job->take.epoch, LV_BUFFERS + job->take.pin,
                        job->path);
    if (rc <= 0)
        finish_audio(rc ? rc : DK_LIVE_E_CONTEXT);
    else {
        sb_persist.stage = EXPORT;
        sb_persist.token = job->take.token;
        sb_persist.pin = job->take.pin;
        sb_persist.progress = 0;
    }
}

/* A retry only uses retained placements. A verified file needs just
 * its link written again. An incomplete writer needs a new exclusive ID. */
int32_t sb_persist_retry(void)
{
    if (!session.ready || !current() || session.io || sb_persist.stage != IDLE ||
        sb_persist.phase != DK_LIVE_SAVE_RETRYABLE)
        return DK_LIVE_E_CONTEXT;
#if SB_PROJECT_RESIDENCY
    if (slot_save.destination) {
        if (slot_save.epoch != session.epoch || session.pending || session.remove)
            return DK_LIVE_E_STALE;
        slot_save.step = 0;
        sb_persist.stage = REVISE;
        sb_persist.phase = DK_LIVE_SAVING;
        sb_persist.error = 0;
        return 0;
    }
    if (pattern_write.clipboard) {
        /* resident_follow retains the original destination during retry.
         * The worker reauthorizes both SBL2 revisions and the saved owner. */
        if (pattern_write.epoch != session.epoch || session.pending || session.remove)
            return DK_LIVE_E_STALE;
        sb_persist.stage = PASTE;
        sb_persist.phase = DK_LIVE_SAVING;
        sb_persist.error = 0;
        return 0;
    }
#endif
    for (uint32_t t = 0; t < 16; ++t) {
        if (!(session.pending & (1u << t)))
            continue;
        const struct sb_placement *p = &session.receipt[t];
        uint32_t pin = p->take.pin;
#if SB_PROJECT_RESIDENCY
        if (project_pool.selected[t]) {
            unsigned row = project_pool.selected[t] - 1u;
            if (session.versions[t] != p->revision ||
                sb_persist_resident_token(row) != p->take.token ||
                sb_src_binding(t) != LV_BUFFERS + LV_SNAPSHOTS + row + 1u)
                return DK_LIVE_E_STALE;
            continue;
        }
#endif
        if (session.versions[t] != p->revision || pin >= LV_SNAPSHOTS ||
            sb_track_binding(t) != LV_BUFFERS + pin + 1u)
            return DK_LIVE_E_STALE;
        if (session.queue.entries[pin].state == SB_RETRY) {
            int32_t rc = sb_save_retry(&session.queue, &p->take);
            if (rc < 0)
                return rc;
        }
    }
    sb_persist.phase = DK_LIVE_SAVING;
    sb_persist.error = 0;
    return 0;
}
