/* A stock LOAD keeps the saved listing stamp until a successful SAVE.
 * Exercise the real writer against the two SBL2 namespaces on either side
 * of that save. A late or failed worker never redirects the active map. */
static void existing_destination(unsigned p)
{
    struct sb_destination owner = {project[0], 0x101u + p, p, 0};
    struct sb_links links;
    uint32_t id;
    assert(!sb_links_load(&links, &owner, "ECHO") && !links.revision);
    assert(!sb_links_reserve(&links, &id) && id == 1);
}

static int32_t finish_slot_save(void)
{
    assert(work && sb_persist.stage == REVISE);
    for (unsigned step = 0; step < 3 * SB_PROJECT_PATTERNS; ++step) {
        int32_t rc = work(argument);
        if (rc == DK_IO_MORE)
            continue;
        assert(rc <= 0);
        work = 0;
        done(argument, rc);
        return rc;
    }
    assert(0);
    return -1;
}

static void save_trial(const char *scenario)
{
    enum { CLIP = 0x1600 };
    unsigned full = !strcmp(scenario, "save-all");
    create(0);
    create(1);
    pattern_check(0, 3);
    sb_pattern_snapshot(CLIP, host_kit);
    for (unsigned p = 1; p < SB_PROJECT_PATTERNS; ++p) {
        if (!full && p != 1 && p != 127)
            continue;
        pattern_at(p);
        sb_pattern_apply(host_kit, CLIP);
        sb_persist_tick();
        storage_step();
        pattern_check(p, 3);
    }
    pattern_at(0);
    unsigned before = writes, old = count, stamp = host_revision;
    static struct entry originals[SB_PROJECT_PATTERNS];
    assert(old == (full ? 128 : 3));
    memcpy(originals, files, old * sizeof *files);
    assert(!sb_slot_save_begin(128) && !sb_slot_save_begin(1));
    uint32_t epoch = sb_slot_save_begin(0);
    assert(epoch && epoch == live_state.epoch && epoch == session.epoch);
    /* No receipt, a different slot or name, a listing that didn't move
     * exactly to the known live stamp, or another epoch must all fail. */
    sb_slot_save_end(0, epoch);
    host_revision = project[0] + 1;
    sb_slot_save_end(0, epoch);
    host_revision = project[0];
    sb_slot_save_end(1, epoch);
    sb_slot_save_end(0, epoch + 1);
    ++project[4];
    sb_slot_save_end(0, epoch);
    --project[4];
    assert(!sb_slot_save_probe[2] && !work && !slot_save.destination && writes == before);
    if (!strcmp(scenario, "save-conflict"))
        existing_destination(126); /* even an otherwise empty pattern */
    host_revision = stamp;
    assert(sb_native_slot_save(HOST_PROJECT, 128, 1) == 1);
    assert(sb_native_slot_save(HOST_PROJECT + 4, 0, 1) == 1);
    host_revision = stamp;
    assert(sb_native_slot_save(HOST_PROJECT, 0, 0x100u) == 0x100u);
    assert(host_saves == 3 && !sb_slot_save_probe[2] && !slot_save.destination && !work);
    host_revision = stamp;
    assert(sb_native_slot_save(HOST_PROJECT, 0, 0x1201u) == 0x1201u && host_saves == 4);
    assert(sb_slot_save_probe[2] == 1 && sb_persist.stage == REVISE && !work);
    assert(!sb_persist_editable(host_kit));
    sb_persist_tick();
    assert(work && !sb_slot_save_probe[4] && session.owner.project == stamp);
    if (full) {
        /* A pattern boundary during migration must neither move the source
         * map under the worker nor interrupt playback of the new pattern. */
        for (unsigned p = 0; p <= SB_PROJECT_PATTERNS; ++p)
            storage_step();
        select_pattern(127);
        sb_persist_tick();
        assert(session.owner.pattern == 0 && !sb_persist_editable(host_kit));
        uint16_t frame[1025] = {0};
        uint32_t packet[6];
        sb_frame(0x802, frame, packet);
        routed_take(frame[0x70], 0);
        routed_take(frame[0xa0], 1);
    }
    if (!strcmp(scenario, "save-conflict") || !strcmp(scenario, "save-collision")) {
        if (!strcmp(scenario, "save-collision")) {
            for (unsigned p = 0; p < SB_PROJECT_PATTERNS; ++p)
                storage_step();
            existing_destination(0); /* appears after destination preflight */
        }
        struct entry conflict = files[old];
        assert(finish_slot_save() == DK_LIVE_E_STALE && sb_persist.phase == DK_LIVE_SAVE_FAILED);
        assert(count == old + 1 && writes == before + 1 && !sb_slot_save_probe[4]);
        assert(!memcmp(originals, files, old * sizeof *files));
        assert(!memcmp(&conflict, &files[old], sizeof conflict));
        assert(session.owner.project == stamp && !writing && !leased);
        return;
    }
    if (!full && strcmp(scenario, "save-clean")) {
        for (unsigned p = 0; p <= SB_PROJECT_PATTERNS; ++p)
            storage_step();
        assert(count == old + 1 && writes == before + 1 && sb_slot_save_probe[4] == 1);
        if (!strcmp(scenario, "save-switch")) {
            ++host_revision;
            assert(finish_slot_save() == DK_LIVE_E_STALE);
            assert(count == old + 1 && session.owner.project == stamp && !sb_slot_save_probe[5]);
            assert(!memcmp(originals, files, old * sizeof *files));
            return;
        }
        fail_write = 1;
        assert(finish_slot_save() == DK_FILE_E_BUSY);
        assert(sb_persist.phase == DK_LIVE_SAVE_RETRYABLE && session.owner.project == stamp);
        assert(!memcmp(originals, files, old * sizeof *files) && count == old + 1 && !writing);
        fail_write = 0;
        if (!strcmp(scenario, "save-retry-conflict")) {
            struct sb_destination owner = {host_revision, 0x101, 0, 0};
            struct sb_links links;
            assert(!sb_links_load(&links, &owner, "ECHO"));
            assert(!sb_links_remove(&links, &owner));
            struct entry edited = files[old];
            assert(!sb_persist_retry());
            sb_persist_tick();
            assert(finish_slot_save() == DK_LIVE_E_STALE);
            assert(!memcmp(&edited, &files[old], sizeof edited) && !sb_slot_save_probe[5]);
            assert(!memcmp(originals, files, old * sizeof *files) && count == old + 1);
            return;
        }
        assert(!strcmp(scenario, "save-retry") && !sb_persist_retry());
        sb_persist_tick();
    }
    assert(!finish_slot_save() && sb_persist.phase == DK_LIVE_SAVED);
    assert(!pattern_clip.clipboard && session.queue.project == host_revision);
    assert(session.owner.project == host_revision && project_pool.owner.project == host_revision);
    assert(count == 2 * old && writes == before + old && sb_slot_save_probe[4] == old &&
           sb_slot_save_probe[5] == 1 && !sb_slot_save_probe[6]);
    assert(!memcmp(originals, files, old * sizeof *files));
    assert(exports == 2 && receipts == 2 && EX_Q[12] == 2 && project_pool.unique == 2);
    for (unsigned p = 0; p < SB_PROJECT_PATTERNS; ++p) {
        pattern_check(p, full || p == 0 || p == 1 || p == 127 ? 3 : 0);
        if (sb_persist.tracks)
            assert(session.links.revision == 1 && session.links.high_water == 2);
    }
    assert(!sb_slot_save_begin(0)); /* a same-stamp SAVE requires no new sector */
    pattern_at(0);
    sb_bind(host_kit, 0, 0);
    sb_persist_changed(0);
    sb_persist_tick();
    storage_step();
    sb_persist_tick();
    pattern_check(0, 2);
    pattern_check(127, 3);
    assert(!memcmp(originals, files, old * sizeof *files) && exports == 2 && !leased && !writing);
}
