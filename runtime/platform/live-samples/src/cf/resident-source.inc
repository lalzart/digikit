/* SRC reads the published project bank. A descriptor or filename alone
 * cannot authorize a new assignment after a reload or a row reuse. */
uint32_t sb_persist_resident_token(uint32_t index)
{
    if (index >= SB_RESIDENT_TAKES || !session.ready || !current())
        return 0;
    unsigned id = project_pool.by_row[index], gen = live_state.resident[index];
    if (!id || !gen || gen > LV_GENERATIONS || live_state.project_row[gen - 1u] != index + 1u)
        return 0;
    const struct resident_refs *r = &project_pool.refs[id - 1u];
    const struct lv_take *a = &live_state.takes[gen - 1u];
    return r->tracks && r->row == index + 1u && r->token == a->token &&
                   a->epoch == session.epoch && a->state == LV_READY && a->exported
               ? r->token
               : 0;
}

int sb_persist_resident_label(uint32_t index, uint32_t token, char *out, uint32_t size)
{
    if (!token || sb_persist_resident_token(index) != token)
        return 0;
    return file_label(&project_pool.files[project_pool.by_row[index] - 1u], out, size);
}

/* A saved choice adds a link only. Never export or reserve a new file.
 * Check SBL2's numeric-ID constraint before touching any native control. */
int sb_persist_selectable(uint32_t index, uint32_t token)
{
    if (!token || !sb_persist_editable(*LV_ACTIVE_KIT) || session.io || session.pending ||
        session.remove || project_pool.handoff || sb_persist.stage != IDLE ||
        sb_persist_resident_token(index) != token)
        return 0;
    const struct sb_save_file *f = &project_pool.files[project_pool.by_row[index] - 1u];
    for (unsigned i = 0; i < 16; ++i)
        if (session.links.files[i].id == f->id && !same_file(f, &session.links.files[i]))
            return 0;
    return 1;
}

int32_t sb_persist_selected(uint32_t index, uint32_t token, uint32_t track)
{
    if (track >= 16 || !token || sb_persist_resident_token(index) != token ||
        sb_src_binding(track) != LV_BUFFERS + LV_SNAPSHOTS + index + 1u)
        return DK_LIVE_E_STALE;
    sb_persist_changed(track);
    project_pool.selected[track] = (uint16_t)(index + 1u);
    session.receipt[track].take.token = token;
    session.receipt[track].take.pin = LV_SNAPSHOTS;
    session.receipt[track].revision = session.versions[track];
    session.remove &= ~(1u << track);
    session.pending |= 1u << track;
    sb_persist.phase = DK_LIVE_SAVING;
    sb_persist.error = 0;
    return DK_LIVE_OK;
}
