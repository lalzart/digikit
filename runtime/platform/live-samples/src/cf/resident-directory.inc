/* Directory ownership is independent of the worker's I/O state. A file
 * may be referenced by several patterns even when its audio was unavailable.
 * Drop its warning only after the last committed reference is removed. */
/* File IDs can repeat on another pattern. Keep one descriptor for each
 * exact path and reject disagreements about that path's contents. */
static int32_t file_index(const struct sb_save_file *file, unsigned replacing)
{
    if (!file->id)
        return 0;
    unsigned free_id = 0;
    for (unsigned i = 0; i < SB_RESIDENT_TAKES; ++i) {
        if (!project_pool.refs[i].tracks) {
            if (!free_id)
                free_id = i + 1u;
            continue;
        }
        const struct sb_save_file *f = &project_pool.files[i];
        if (f->id != file->id || f->pattern != file->pattern || f->origin != file->origin)
            continue;
        for (unsigned j = 0; j < sizeof f->prefix; ++j) {
            if (f->prefix[j] != file->prefix[j])
                break;
            if (!f->prefix[j])
                return f->hash == file->hash && f->frames == file->frames ? (int32_t)i + 1
                                                                          : DK_LIVE_E_STALE;
        }
    }
    if (free_id)
        return (int32_t)free_id;
    if (replacing && project_pool.refs[replacing - 1u].tracks == 1)
        return (int32_t)replacing;
    return DK_LIVE_E_IDENTITIES;
}

/* The directory mirrors committed links. Directory entries, DSP rows
 * and allocations may all be recycled at different times. */
static void index_track(unsigned p, unsigned t, unsigned id, unsigned pin)
{
    unsigned old = project_pool.sources[p][t];
    if (old && old == id && same_file(&project_pool.files[id - 1u], &session.links.files[t]))
        return;
    if (old) {
        struct resident_refs *r = &project_pool.refs[old - 1u];
        if (r->pin)
            --project_pool.pin_links[r->pin - 1u];
        if (!--r->tracks) {
            project_pool.file_error[old - 1u] = 0;
            --project_pool.unique;
            if (r->token && r->row) {
                unsigned row = r->row - 1u;
                /* A per-pattern filename collision may have required
                 * another file for the same immutable generation. */
                if (project_pool.by_row[row] == old) {
                    project_pool.by_row[row] = 0;
                    for (unsigned i = 0; i < SB_RESIDENT_TAKES; ++i)
                        if (project_pool.refs[i].tracks && project_pool.refs[i].row == r->row) {
                            project_pool.by_row[row] = (uint16_t)(i + 1u);
                            break;
                        }
                }
                if (!project_pool.by_row[row]) {
                    uint32_t mask = dkrt_irq_mask();
                    if (!sb_routes_resident_busy(row))
                        ex_unlink_resident(row, project_pool.epoch, r->token);
                    dkrt_irq_restore(mask);
                }
            }
            r->row = r->token = r->pin = 0;
        }
    }
    project_pool.sources[p][t] = (uint16_t)id;
    if (!id)
        return;
    struct resident_refs *r = &project_pool.refs[id - 1u];
    if (!r->tracks++) {
        ++project_pool.unique;
        r->pin = (uint16_t)pin;
        volatile uint8_t *out = (volatile uint8_t *)&project_pool.files[id - 1u];
        for (unsigned i = 0; i < sizeof *project_pool.files; ++i)
            out[i] = ((const uint8_t *)&session.links.files[t])[i];
    }
    if (r->pin)
        ++project_pool.pin_links[r->pin - 1u];
}

static void resident_header_save(unsigned p)
{
    struct resident_header *h = &project_pool.headers[p];
    h->high_water = session.links.high_water;
    h->revision = session.links.revision;
    h->hash = session.links.hash;
}
