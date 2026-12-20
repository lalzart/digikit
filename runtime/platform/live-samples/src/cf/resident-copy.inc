/* Whole-pattern clipboard. Retain identities, never native pointers to
 * dereference later. Changes to the source map invalidate its snapshot.
 * A subsequent COPY may replace the clipboard while PASTE is writing. */
struct pattern_receipt {
    uint32_t clipboard, epoch, source, revision, hash;
};
static struct pattern_receipt pattern_clip, pattern_write;
static uint16_t pattern_rows[16];

/* Native copies and pastes, accepted copies and pastes, published maps,
 * last status and the last source and destination kit addresses. */
volatile uint32_t sb_pattern_probe[8];

static int pattern_idle(uint32_t kit)
{
    return sb_persist_editable(kit) && !session.io && sb_persist.stage == IDLE &&
           !session.pending && !session.remove && !session.queue.count && !session.queue.active &&
           !project_pool.handoff && !session.attaching && !session.scanning;
}

void sb_pattern_snapshot(uint32_t clipboard, uint32_t kit)
{
    ++sb_pattern_probe[0];
    sb_pattern_probe[6] = kit;
    sb_pattern_probe[5] = DK_LIVE_E_CONTEXT;
    pattern_clip.clipboard = 0;
    if (!clipboard || !pattern_idle(kit))
        return;
    /* Never promote a hidden/stale saved link or an unverified session pin
     * into a copied assignment. A volatile BUF has no persisted file. */
    unsigned p = session.owner.pattern;
    for (unsigned t = 0; t < 16; ++t) {
        unsigned id = project_pool.sources[p][t];
        if (!id)
            continue;
        const struct resident_refs *r = &project_pool.refs[id - 1u];
        if (!r->row || !r->token || sb_persist_resident_token(r->row - 1u) != r->token ||
            sb_src_binding(t) != LV_BUFFERS + LV_SNAPSHOTS + r->row)
            return;
    }
    pattern_clip.source = p;
    pattern_clip.epoch = session.epoch;
    pattern_clip.revision = session.links.revision;
    pattern_clip.hash = session.links.hash;
    pattern_clip.clipboard = clipboard;
    ++sb_pattern_probe[2];
    sb_pattern_probe[5] = 0;
}

void sb_pattern_apply(uint32_t kit, uint32_t clipboard)
{
    ++sb_pattern_probe[1];
    sb_pattern_probe[7] = kit;
    sb_pattern_probe[5] = DK_LIVE_E_CONTEXT;
    if (!clipboard || !pattern_idle(kit))
        return;
    sb_pattern_probe[5] = DK_LIVE_E_STALE;
    unsigned p = pattern_clip.source;
    const struct resident_header *h = &project_pool.headers[p];
    if (clipboard != pattern_clip.clipboard || pattern_clip.epoch != session.epoch ||
        p == session.owner.pattern || h->revision != pattern_clip.revision ||
        h->hash != pattern_clip.hash)
        return;
    for (unsigned t = 0; t < 16; ++t) {
        unsigned id = project_pool.sources[p][t];
        pattern_rows[t] = 0;
        if (!id)
            continue;
        const struct resident_refs *r = &project_pool.refs[id - 1u];
        const volatile uint8_t *s = sb_sound(kit, t);
        if (!r->row || !r->token || sb_persist_resident_token(r->row - 1u) != r->token ||
            !sb_sample_code(LV_SOUND_MACHINE(s)) || LV_SOUND_SLOT(s))
            return;
        pattern_rows[t] = r->row;
    }
    /* Do not post work or touch storage from inside stock clipboard code.
     * The regular tick owns this destination until its callback. */
    copy_fields(&pattern_write, &pattern_clip, sizeof pattern_write);
    sb_persist.stage = PASTE;
    sb_persist.phase = DK_LIVE_SAVING;
    sb_persist.error = sb_pattern_probe[5] = 0;
    ++sb_pattern_probe[3];
}

static int32_t pattern_store(void)
{
    return sb_links_paste(&session.links, pattern_write.source, pattern_write.revision,
                          pattern_write.hash);
}

static void pattern_completed(int32_t rc)
{
    if (rc == DEFER_WRITE) {
        sb_persist.stage = PASTE;
        return;
    }
    unsigned p = session.owner.pattern;
    if (!rc && !sb_routes_paste(session.epoch, p, pattern_rows))
        rc = DK_LIVE_E_STALE;
    sb_pattern_probe[5] = rc;
    if (rc && !session.closed) {
        save_error(rc);
        if (sb_persist.phase == DK_LIVE_SAVE_RETRYABLE)
            return; /* Retain the original receipt, not the current clipboard. */
    }
    pattern_write.clipboard = 0;
    if (rc)
        return;
    resident_header_save(p);
    sb_persist.tracks = 0;
    for (unsigned t = 0; t < 16; ++t) {
        unsigned id = project_pool.sources[pattern_write.source][t];
        index_track(p, t, id, 0);
        if (id)
            sb_persist.tracks |= 1u << t;
        ++session.versions[t];
        project_pool.selected[t] = 0;
    }
    changed();
    sb_persist.phase = DK_LIVE_SAVED;
    ++sb_pattern_probe[4];
}
