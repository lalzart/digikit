/* Placement changes update the shared session's per-track receipts and pins.
 * Keep these private to persistence.c so the worker sees the same revisions. */
static uint32_t pending_pins(void)
{
    uint32_t keep = 0;
    for (uint32_t t = 0; t < 16; ++t)
        if ((session.pending & (1u << t)) && session.receipt[t].take.pin < LV_SNAPSHOTS)
            keep |= 1u << session.receipt[t].take.pin;
    return keep;
}

/* The version protects an individual destination, including an A->B->A
 * change while its file is being written. Browsing never calls this. */
void sb_persist_changed(uint32_t track)
{
    if (session.attaching || track >= 16)
        return;
    session.edited = 1;
    if (!session.started || !current())
        return;
    ++session.versions[track];
#if SB_PROJECT_RESIDENCY
    /* A later edit supersedes an entire failed clipboard transaction. */
    if (sb_persist.phase == DK_LIVE_SAVE_RETRYABLE)
        pattern_write.clipboard = 0;
    project_pool.selected[track] = 0;
#endif
    uint32_t bit = 1u << track;
    uint32_t replaced = session.pending & bit;
    session.pending &= ~bit;
    if (replaced)
        sb_save_prune(&session.queue, pending_pins());
#if SB_PROJECT_RESIDENCY
    /* A rejected Keep can leave an unsaved RAM route over a good saved
     * link. A later explicit OFF must still remove that durable link. */
    int saved = project_pool.sources[session.owner.pattern][track] != 0;
#else
    int saved = replaced && session.links.files[track].id;
#endif
    if ((sb_persist.tracks & bit) || (sb_persist.stage == LINK && session.target == track) || saved) {
        session.remove |= bit;
        if (!session.scanning && sb_persist.phase != DK_LIVE_SAVE_FAILED &&
            sb_persist.phase != DK_LIVE_SAVE_RETRYABLE)
            sb_persist.phase = DK_LIVE_SAVING;
    }
    sb_persist.tracks &= ~bit;
    if (sb_persist.phase == DK_LIVE_SAVE_RETRYABLE && !session.pending && !session.remove &&
        !session.queue.count) {
        sb_persist.phase = DK_LIVE_SAVE_READY;
        sb_persist.error = 0;
    }
}

int32_t sb_persist_placed(uint32_t row, uint32_t track)
{
    if (!session.ready || !current() || session.scanning ||
        sb_persist.phase == DK_LIVE_SAVE_RETRYABLE || sb_persist.phase == DK_LIVE_SAVE_FAILED)
        return DK_LIVE_E_CONTEXT;
    if (row < LV_BUFFERS || row >= LV_BUFFERS + LV_SNAPSHOTS || track >= 16 ||
        sb_track_binding(track) != row + 1)
        return DK_LIVE_E_STALE;
#if SB_PROJECT_RESIDENCY
    /* The native edit first queues an unlink. Once it is a Keep, only a
     * verified LINK may replace the previous file, even if the pin or
     * receipt below proves stale before it can enter the queue. */
    session.remove &= ~(1u << track);
#endif
    uint32_t pin = row - LV_BUFFERS;
    uint32_t gen = live_state.snapshots[pin].generation;
    if (!gen || gen > LV_GENERATIONS)
        return DK_LIVE_E_STALE;
    const struct lv_take *a = &live_state.takes[gen - 1];
    if (a->state != LV_READY || a->epoch != session.epoch || a->slot)
        return DK_LIVE_E_STALE;
    struct sb_placement p = {
        {session.owner.project, session.owner.kit, session.owner.pattern, track},
        session.versions[track],
        {a->epoch, a->token, pin, a->origin, a->frames, !a->stereo}};
    /* Freezing a still-live BUF into another pattern reserves that pattern's
     * own ID. The originating map and immutable file remain intact. */
    struct sb_save_entry *e = &session.queue.entries[pin];
    if (e->file.pattern != session.owner.pattern &&
        (e->state == SB_VERIFIED || e->state == SB_RETRY)) {
        if (session.io || e->take.epoch != a->epoch || e->take.token != a->token ||
            (e->state == SB_VERIFIED && !resident(pin, e)))
            return DK_LIVE_E_STALE;
        if (!linked(&e->file))
            e->state = SB_SKIP;
#if SB_PROJECT_RESIDENCY
        /* SBL2 permits one path per numeric ID within a map. An inactive
         * kit can retain this pin while the destination uses its number
         * for another file. In that case reserve a fresh destination ID. */
        for (unsigned t = 0; t < 16 && e->state == SB_VERIFIED; ++t) {
            const struct sb_save_file *other = &session.links.files[t];
            if (other->id == e->file.id && !same_file(other, &e->file))
                e->state = SB_SKIP;
        }
#endif
    }
    int32_t rc = sb_save_place(&session.queue, SB_FREEZE_TO_TRACK, 0, &p, session.name,
                               &session.receipt[track]);
    if (rc == SB_RETRY)
        rc = sb_save_retry(&session.queue, &p.take);
    if (rc < 0)
        return rc;
    session.pending |= 1u << track;
    session.remove &= ~(1u << track);
    sb_persist.phase = DK_LIVE_SAVING;
    sb_persist.error = 0;
    return 0;
}
