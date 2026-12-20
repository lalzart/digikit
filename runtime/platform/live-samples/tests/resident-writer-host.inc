/* Writer boundary and post-load scenarios for resident-preload-host.c.
 * Storage completion updates the simulated sector and its revision. */
static void commit_map(struct sb_links *links)
{
    ++links->revision;
    links->hash += 2;
    disk[links->pattern] = *links;
}

int32_t sb_links_reserve(struct sb_links *links, uint32_t *id)
{
    /* Model legacy per-pattern reservations, including conflicting file
     * numbers. resident-create-host.c uses the real project allocator. */
    unsigned p = links->pattern;
    assert(worker && p < 2 && links->kit == A01 + p && links->high_water == 16 + p &&
           stamp == REVISION);
    *id = ++links->high_water;
    commit_map(links);
    return 0;
}

int32_t sb_links_remove(struct sb_links *links, const struct sb_destination *to)
{
    assert(worker && to->kit == A01 + links->pattern);
    if (to->track == 15) {
        assert(to->kit == A01 && links->files[15].id == 16 && !detached);
        if (++unlink_attempts == 1 && trial("unlink-retry"))
            return DK_FILE_E_WRITE;
    } else if (trial("write-busy-keep") && to->track == 14) {
        assert(to->kit == A01 + 1 && to->track == 14 && links->files[14].id == 15);
    } else if (to->track == 1) {
        if (trial("write-replaced"))
            assert(to->kit == A01 && links->files[1].id == 2 && !links_written);
        else
            assert((trial("write-collision") || trial("write-replaced-commit")) &&
                   links->files[1].hash == HASH);
    } else
        assert(to->kit == A01 && to->track == 8 && links->files[8].id == 9 && !writes);
    memset(&links->files[to->track], 0, sizeof links->files[to->track]);
    commit_map(links);
    return 0;
}

int32_t sb_links_put(struct sb_links *links, const struct sb_saved_link *link)
{
    if (links->pattern == 127) {
        assert(worker && trial("write-collision") && link->to.kit == A01 + 127 &&
               link->to.track == 1);
        assert(link->file.id == 18 && link->file.pattern == 1 && link->file.hash == HASH);
        assert(receipts == 2 && !links->files[1].id);
        links->files[1] = link->file;
        links->high_water = 18;
        commit_map(links);
        ++links_written;
        return 0;
    }
    if (links->pattern == 1) {
        /* The on-disk format rejects different paths with the same ID
         * within a single map. A01 and A02 already have different #17s. */
        assert(worker && link->to.kit == A01 + 1 && link->to.track == 1);
        assert(link->file.id == 18 && link->file.pattern == 1 && link->file.hash == HASH);
        assert(receipts == 2 && links->files[15].id == 17);
        links->files[1] = link->file;
        commit_map(links);
        ++links_written;
        return 0;
    }
    assert(worker && receipts == 1 && links->kit == A01 && links->files[1].id == 2);
    assert(link->to.track == 1 && link->to.pattern == 0 && link->to.kit == A01);
    assert(link->file.id == 17 && !link->file.pattern && link->file.hash == HASH);
    if (trial("write-replaced-map"))
        return DK_LIVE_E_STALE; /* Sector changed after the writer validated the owner. */
    if (++links_written == 1 && (trial("retry") || trial("interrupt-guard-retry")))
        return DK_FILE_E_WRITE;
    links->files[1] = link->file;
    commit_map(links);
    return 0;
}

int32_t lv_export_take(uint32_t gen, uint32_t token, uint32_t epoch, uint32_t row, const char *path)
{
    assert(gen == expected_count() && token == gen + 1 && epoch == EPOCH && row == LV_BUFFERS);
    if (writes)
        assert((trial("write-collision") || capacity_case()) && writes == 1 &&
               !strcmp(path, "Sketchbook/ECHO-A02-BUF1-00000012"));
    else
        assert(!strcmp(path, "Sketchbook/ECHO-A01-BUF1-00000011"));
    ++writes;
    if (trial("interrupt-export")) {
        export_pending = 1;
        ++live_state.takes[gen].export_leases;
    }
    return 1;
}

int32_t lv_export_cancel(void)
{
    if (export_pending)
        ++export_cancelled;
    return 0;
}
void lv_export_status(uint32_t *busy, int32_t *rc, uint32_t *bytes)
{
    *busy = export_pending;
    *rc = 0;
    *bytes = BYTES;
}

int32_t lv_export_receipt(uint32_t epoch, uint32_t token, uint32_t *bytes, uint32_t *a, uint32_t *b)
{
    assert(writes == receipts + 1 && epoch == EPOCH && token == expected_count() + 1);
    *bytes = BYTES;
    *a = *b = HASH;
    ++receipts;
    return 0;
}

static void select_pattern(unsigned p)
{
    unsigned before = jobs;
    native_pattern(p);
    sb_persist_tick();
    assert(routed && jobs == before);
    if (sb_persist_editable(host_kit))
        assert(!memcmp(&session.links, &disk[p], offsetof(struct sb_links, project_high)));
}

static void drain(void)
{
    for (unsigned i = 0; i < 20 && sb_persist.phase == DK_LIVE_SAVING; ++i) {
        sb_persist_tick();
        if (sb_persist.stage == LINK && trial("write-close")) {
            sb_persist_close();
            lv_invalidate();
            assert(!routed && !sb_persist_drained());
            /* Reuse the same project slot and local number for new audio
             * before the previous project's queued link has even started. */
            disk[0].project = ++stamp;
            disk[0].files[1].id = 17;
            disk[0].files[1].hash = 135;
            run_step();
            assert(!worker && sb_persist_drained() && !links_written);
            sb_persist_reset();
            sb_persist_tick();
            assert(!worker && !session.pending && !sb_persist.stage && !project_pool.epoch);
            assert(disk[0].files[1].id == 17 && disk[0].files[1].hash == 135);
            return;
        }
        if (sb_persist.stage == LINK && trial("write-torn") && cursor == A01) {
            /* A split kit/pattern is transient. The pending link resumes only
             * after a coherent owner is available, without exporting again. */
            cursor = 0;
            run_step();
            sb_persist_tick();
            assert(!worker && !links_written && disk[0].files[1].id == 2);
            assert(sb_persist.phase == DK_LIVE_SAVING && !sb_persist_editable(host_kit));
            native_pattern(1);
        }
        if ((sb_persist.stage == EXPORT && trial("write-switch")) ||
            (sb_persist.stage == RESERVE && trial("write-reserve")) ||
            (sb_persist.stage == LINK && trial("write-link"))) {
            native_pattern(1);
            assert(!sb_persist_editable(host_kit));
        }
        if (worker)
            run_step();
    }
    assert(!worker && sb_persist.phase != DK_LIVE_SAVING);
}

static void unlink_take(void)
{
    struct sb_links other = disk[1];
    sb_persist_changed(15);
    sb_persist_tick();
    assert(worker && sb_persist.stage == UNLINK && !detached && disk[0].files[15].id == 16);
    run_step();
    if (trial("unlink-retry")) {
        assert(!detached && disk[0].files[15].id == 16 && project_pool.unique == 17);
        assert(sb_persist.phase == DK_LIVE_SAVE_RETRYABLE && !sb_persist_retry());
    }
    drain();
    assert(!disk[0].files[15].id && project_pool.unique == 16 && !writes);
    assert(!memcmp(&other, &disk[1], sizeof other));
    if (trial("unlink-busy"))
        assert(!detached);
    else
        assert(detached == 1 && detach_index == 15);
}

static void place_next_capture(void)
{
    unsigned gen = expected_count();
    assert(live_state.next_generation == gen + 1);
    live_state.takes[gen] = (struct lv_take){.state = LV_READY,
                                             .token = live_state.next_generation++,
                                             .epoch = EPOCH,
                                             .frames = FRAMES,
                                             .stereo = 1};
    live_state.live[0] = gen + 1;
    live_state.snapshots_issued = 1;
    live_state.snapshots[0].generation = gen + 1;
    assert(sb_persist_accepts(LV_BUFFERS, 1));
    binding[0][1] = LV_BUFFERS + 1;
    sb_persist_changed(1);
    assert(!sb_persist_placed(LV_BUFFERS, 1));
}

static void fill_directory(void)
{
    place_next_capture();
    drain();
    assert(sb_persist.phase == DK_LIVE_SAVED && disk[127].files[1].id == 2 && !detached);
    assert(disk[0].files[1].id == 17 && project_pool.unique == SB_RESIDENT_TAKES);
    select_pattern(126);
    assert(sb_persist_accepts(LV_BUFFERS, 0)); /* no new path */
    select_pattern(1);
    /* Local #17 means something else here. The empty track cannot
     * accept an additional file. T2's sole old reference can be replaced. */
    assert(!sb_persist_accepts(LV_BUFFERS, 0));
    assert(sb_persist_accepts(LV_BUFFERS, 1));
    unsigned t = trial("capacity-forced") ? 0 : 1;
    binding[1][t] = LV_BUFFERS + 1;
    sb_persist_changed(t);
    assert(!sb_persist_placed(LV_BUFFERS, t));
    drain();
    if (!t) {
        assert(sb_persist.phase == DK_LIVE_SAVE_FAILED && sb_persist.error == DK_LIVE_E_IDENTITIES);
        assert(!disk[1].files[0].id && links_written == 1 && !detached);
    } else {
        assert(sb_persist.phase == DK_LIVE_SAVED && disk[1].files[1].id == 18);
        assert(links_written == 2 && detached == 1 && detach_index == 16);
        assert(project_pool.sources[1][1] == 17 && !project_pool.refs[16].token);
        select_pattern(127);
        select_pattern(1);
        select_pattern(0);
    }
    assert(project_pool.unique == SB_RESIDENT_TAKES);
    assert(disk[0].files[1].id == 17 && disk[1].files[15].id == 17 && disk[127].files[1].id == 2);
}

static void reach_stage(unsigned stage)
{
    for (unsigned i = 0; i < 8 && sb_persist.stage != stage; ++i) {
        sb_persist_tick();
        if (worker && sb_persist.stage != stage)
            run_step();
    }
    assert(sb_persist.stage == stage);
}

/* A new live assignment supersedes the queued freeze. A pattern change
 * must not lose that edit, redirect it to A02 or hide a storage conflict. */
static void replace_queued_link(void)
{
    reach_stage(LINK);
    assert(worker && session.pending == 2 && receipts == 1);
    struct sb_links original = disk[0], other = disk[1];
    int committed = trial("write-replaced-commit");
    int conflict = trial("write-replaced-map");
    int32_t result = 0;
    if (committed || conflict) {
        result = worker(argument); /* Pause before the UI completion. */
        worker = 0;
        assert(result == (conflict ? DK_LIVE_E_STALE : 0));
    }
    binding[0][1] = 1;
    sb_persist_changed(1);
    assert(!session.pending && session.remove == 2);
    if (trial("write-replaced-owner"))
        ++stamp; /* The saved revision changed, even with the same live kit. */
    else if (!conflict)
        native_pattern(1);
    if (worker)
        run_step();
    else
        finish(argument, result);
    assert(!worker && links_written == (unsigned)committed);
    if (!committed)
        assert(!memcmp(&original, &disk[0], sizeof original));
    else
        assert(disk[0].files[1].hash == HASH && project_pool.pin_links[0] == 1);
    if (trial("write-replaced-owner") || conflict) {
        assert(sb_persist.phase == DK_LIVE_SAVE_FAILED && sb_persist.error == DK_LIVE_E_STALE);
        assert(!sb_persist_editable(host_kit));
        return;
    }
    assert(sb_persist.phase == DK_LIVE_SAVING && !sb_persist.error);
    drain();
    assert(!session.remove && !disk[0].files[1].id && !detached);
    assert(!memcmp(&other, &disk[1], sizeof other));
    assert(session.owner.kit == A01 + 1 && sb_persist_editable(host_kit));
    assert(writes == 1 && receipts == 1 && links_written == (unsigned)committed);
    select_pattern(0);
    assert(!(sb_persist.tracks & 2) && sb_persist_releasable(0, TOKEN, 1));
}

static void write_take(void)
{
    struct sb_links other = disk[1];
    assert(sb_persist_editable(host_kit));
    /* Simulate capture in the next generation and assign BUF1 to T9. */
    assert(live_state.next_generation == TOKEN);
    live_state.takes[17] = (struct lv_take){.state = LV_READY,
                                            .token = live_state.next_generation++,
                                            .epoch = EPOCH,
                                            .frames = FRAMES,
                                            .stereo = 1};
    live_state.live[0] = 18;
    binding[0][8] = 1;
    sb_persist_changed(8);
    drain();
    assert(!disk[0].files[8].id && !writes && disk[0].high_water == 16);
    assert(!detached); /* A02 still owns T9. */
    /* Freeze to T2 must not unlink its old file before the new file validates. */
    live_state.snapshots_issued = 1;
    live_state.snapshots[0].generation = 18;
    binding[0][1] = LV_BUFFERS + 1;
    sb_persist_changed(1);
    assert(!sb_persist_placed(LV_BUFFERS, 1));
    if (!strncmp(scenario, "write-replaced", 14)) {
        replace_queued_link();
        return;
    }
    if (trial("write-owner"))
        ++stamp;
    if (trial("write-before"))
        native_pattern(1);
    drain();
    if (trial("write-close"))
        return;
    if (trial("write-owner")) {
        assert(sb_persist.phase == DK_LIVE_SAVE_FAILED && sb_persist.error == DK_LIVE_E_STALE);
        assert(!writes && disk[0].files[1].id == 2 && !sb_persist_editable(host_kit));
        return;
    }
    if (trial("retry")) {
        assert(sb_persist.phase == DK_LIVE_SAVE_RETRYABLE && disk[0].files[1].id == 2);
        assert(sb_persist_retry() >= 0);
        drain();
    }
    if (trial("write") || trial("retry") || trial("write-collision") || trial("write-busy-keep"))
        assert(cursor == A01 && sb_persist.phase == DK_LIVE_SAVED);
    else
        assert(cursor == A01 + 1 && sb_persist.phase == DK_LIVE_RESTORED);
    assert(disk[0].files[1].id == 17);
    assert(writes == 1 && receipts == 1 && links_written == 1u + trial("retry"));
    assert(!memcmp(&other, &disk[1], sizeof other));
    assert(!detached); /* A02 still owns T2. */
    select_pattern(1);
    assert(sb_persist.tracks == 0xffff && sb_persist_editable(host_kit));
    assert(!sb_persist_releasable(0, TOKEN, 1));
    if (trial("write-busy-keep")) {
        /* T15's edit is writing A02. Keep on T2 would reuse A01's file.
         * Admission must fail before the native assignment changes. Also
         * simulate a stale receipt reaching the second check after admission. */
        assert(sb_persist_accepts(LV_BUFFERS, 1));
        binding[1][14] = 0;
        sb_persist_changed(14);
        sb_persist_tick();
        assert(session.io && worker && sb_persist.stage == UNLINK);
        assert(!sb_persist_accepts(LV_BUFFERS, 1));
        assert(disk[1].files[1].id == 2);
        binding[1][1] = LV_BUFFERS + 1;
        sb_persist_changed(1);
        assert(sb_persist_placed(LV_BUFFERS, 1) == DK_LIVE_E_STALE);
        assert(!(session.remove & 2));
        drain();
        assert(!disk[1].files[14].id && disk[1].files[1].id == 2);
        assert(!memcmp(&disk[1].files[1], &other.files[1], sizeof other.files[1]));
        assert(sb_persist_accepts(LV_BUFFERS, 1) && writes == 1);
        return;
    }
    if (trial("write-collision")) {
        /* A legacy map can have a different local #17. The SRC picker
         * must refuse the collision before replacing an existing route. */
        select_pattern(0);
        assert(!sb_persist_selectable(16, live_state.takes[16].token));
        select_pattern(1);
        binding[1][1] = LV_BUFFERS + 1;
        sb_persist_changed(1);
        assert(!sb_persist_placed(LV_BUFFERS, 1));
        drain();
        assert(sb_persist.phase == DK_LIVE_SAVED && writes == 2);
        assert(detached == 1 && detach_index == 1);
        assert(disk[0].files[1].id == 17 && disk[1].files[1].id == 18);
        assert(!memcmp(&disk[1].files[15], &other.files[15], sizeof other.files[15]));
    }
    select_pattern(0);
    assert(sb_persist.tracks == 0xfeff && sb_persist_editable(host_kit));
    assert(session.links.files[1].id == 17 && !session.links.files[8].id);
    assert(opens == 17 && maps == SB_PROJECT_PATTERNS && published == 1);
    if (trial("write-collision")) {
        /* H16 reuses the verified A02 name, with no third file. Removing
         * the A02 and H16 links must still leave the original A01 link. */
        select_pattern(127);
        assert(!sb_persist.tracks);
        binding[127][1] = LV_BUFFERS + 1;
        sb_persist_changed(1);
        assert(!sb_persist_placed(LV_BUFFERS, 1));
        drain();
        assert(sb_persist.phase == DK_LIVE_SAVED && writes == 2 && links_written == 3);
        for (unsigned i = 0; i < 3; ++i) {
            unsigned p = i == 0 ? 1 : i == 1 ? 127 : 0;
            select_pattern(p);
            assert(!sb_persist_releasable(0, TOKEN, 0));
            binding[p][1] = 0;
            sb_persist_changed(1);
            drain();
            assert(!disk[p].files[1].id);
            assert(sb_persist_releasable(0, TOKEN, 1) == (i == 2));
        }
        select_pattern(127);
        assert(!sb_persist.tracks && session.links.high_water == 18);
        assert(detached == 1); /* Session aliases never detach a restored row. */
    }
}
