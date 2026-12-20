static void check_hold(void);
static void manage_trial(const char *scenario)
{
    create(0);
    create(1);
    struct entry original = files[0];
    unsigned retired = !strcmp(scenario, "manage-retired");
    if (retired)
        assert(!sb_links_hold(1, project[0]));
    if (!strcmp(scenario, "manage-fresh"))
        host_target = SB_SLOT_CLEARED;
    unsigned before = writes;
    if (!strcmp(scenario, "manage-blocked"))
        host_target = SB_SLOT_SAVED;
    if (!strcmp(scenario, "manage-mismatch"))
        host_bad_stamp = 1;
    if (strcmp(scenario, "manage-unarmed"))
        sb_native_manage_name(HOST_PROJECT, !strcmp(scenario, "manage-named"));
    if (!strcmp(scenario, "manage-timeout")) {
        for (unsigned i = 0; i < 1025; ++i)
            sb_persist_tick();
        assert(!managing);
    }
    unsigned ok = strcmp(scenario, "manage-failed") != 0;
    assert(sb_native_manage_save(HOST_PROJECT, 1, ok) == ok);
    assert(!managing && writes == before && !work);
    if (!ok || host_bad_stamp || !strcmp(scenario, "manage-unarmed") ||
        !strcmp(scenario, "manage-blocked") || !strcmp(scenario, "manage-timeout")) {
        assert(!sb_manage_probe[3] && !slot_save.destination && sb_persist.stage == IDLE);
        assert(!memcmp(files, &original, sizeof original));
        return;
    }
    assert(sb_manage_probe[3] == 1 && slot_save.destination && !sb_persist_editable(host_kit));
    sb_persist_tick();
    if (retired) {
        assert(finish_slot_save() == DK_LIVE_E_STALE);
        assert(!sb_slot_save_probe[4] && !sb_slot_save_probe[5] && count == 2 && writes == before);
        assert(!memcmp(files, &original, sizeof original) && !sb_persist_editable(host_kit));
        return;
    }
    assert(!finish_slot_save());
    assert(session.owner.kit == 0x201 && sb_src_binding(0) == 21 && sb_src_binding(1) == 22);
    assert(!memcmp(files, &original, sizeof original) && count == 2);
    assert(!memcmp(files[0].page + 64, files[1].page + 64, SECTOR - 64));
    struct entry second = files[1];
    uint32_t slot = 1;
    uint32_t *entry = &slot;
    host_rename_failed = 1;
    assert(sb_native_manage_rename((uintptr_t)&entry) == 1);
    assert(!managing && !slot_save.destination && sb_manage_probe[3] == 1);
    host_rename_failed = 0;
    assert(sb_native_manage_rename((uintptr_t)&entry) == 1);
    assert(sb_manage_probe[3] == 2);
    sb_persist_tick();
    assert(!finish_slot_save() && count == 3 && writes == before + 2);
    assert(!memcmp(session.name, "DUBS", 4) && !memcmp(session.links.name, "DUBS", 4));
    assert(!memcmp(files[1].page + 64, files[2].page + 64, SECTOR - 64));
    assert(sb_src_binding(1) == 22 && exports == 2 && project_pool.unique == 2);
    /* A fresh freeze must target the adopted queue and consume a new ID.
     * Keep both source revisions unchanged, including the first slot. */
    create(2);
    assert(session.queue.project == host_revision && session.links.files[2].id == 3);
    assert(count == 3 && exports == 3 && session.owner.kit == 0x201);
    sb_bind(host_kit, 1, 0);
    sb_persist_changed(1);
    sb_persist_tick();
    storage_step();
    sb_persist_tick();
    assert(!memcmp(files, &original, sizeof original) &&
           !memcmp(files + 1, &second, sizeof second));
    assert(!session.links.files[1].id && session.links.files[0].id == 1 && count == 3);
    if (!strcmp(scenario, "manage-vector")) {
        /* A successful return without a cleared listing, then a failed
         * write despite an apparent clear. Neither may close the session. */
        assert(sb_native_manage_write(HOST_PROJECT, 1, 0x20001u) == 0x20001u);
        assert(sb_native_manage_write(HOST_PROJECT, 1, 0x20000u) == 0x20000u);
        assert(!holds.queued && !sb_manage_probe[4] && sb_persist_editable(host_kit));
        assert(sb_native_manage_write(HOST_PROJECT, 1, 0x101u) == 0x101u);
    } else {
        assert(sb_native_manage_clear((uintptr_t)&entry) == 1);
    }
    assert(sb_manage_probe[4] == 1 && project_pool.closed && session.closed && !routes.ready);
    assert(!sb_src_binding(0) && !sb_persist_editable(host_kit));
    assert(!memcmp(files, &original, sizeof original) && count == 3 && exports == 3);
    check_hold();
}

/* A successful CLEAR keeps the slot's old stamp. Simulate a matching
 * rename, a busy store, a retry, a dismount and a cold boot. */
static void check_hold(void)
{
    assert(holds.queued == 1 && !work && !holds.io);
    uint32_t stamp = host_revision;
    assert(owner_allowed(0x201, stamp) == DK_LIVE_E_STALE);
    assert(!owner_allowed(0x101, stamp) && !owner_allowed(0x201, stamp + 1));
    fail_write = 1;
    sb_persist_tick();
    assert(work && holds.io);
    assert(work(argument) == DK_FILE_E_BUSY);
    work = 0;
    done(argument, DK_FILE_E_BUSY);
    assert(!writing && !holds.io && holds.queued && count == 3);
    assert(owner_allowed(0x201, stamp) == DK_LIVE_E_STALE);
    assert(!sb_links_allowed(1, stamp)); /* no success was claimed on disk */
    fail_write = 0;
    /* The recorder client can disappear before the retry. Only the
     * independent native CLEAR worker should need to run from here. */
    for (unsigned i = 0; !work && i < 132; ++i)
        sb_hold_tick();
    assert(work && holds.io && !sb_persist_drained());
    storage_step();
    assert(!holds.io && !holds.queued && count == 4 && files[3].size == 1 && files[3].page[0] == 1);
    assert(!strcmp((const char *)files[3].path, stamp == 9
                                                    ? "sketchbook/cleared/00000009-01.hold"
                                                    : "sketchbook/cleared/0000000A-01.hold"));
    memset(&holds, 0, sizeof holds);
    assert(owner_allowed(0x201, stamp) == DK_LIVE_E_STALE);
    assert(!owner_allowed(0x101, stamp) && !owner_allowed(0x201, stamp + 1));
    unsigned before = writes;
    assert(!sb_links_hold(1, stamp) && writes == before);
    /* Reconstruct the cold loader's verified owner checks with a new
     * live stamp and the same slot, name and previous listing stamp. */
    sb_persist_reset();
    routes.closed = 0;
    ++project[0];
    project_pool.epoch = live_state.epoch;
    project_pool.kit = KIT;
    project_pool.pattern = PATTERN;
    sb_project_observe(&project_pool.view);
    assert(preload_owner() == DK_LIVE_E_STALE && !project_pool.maps);
    ++host_revision;
    assert(!preload_owner() && project_pool.owner.project == host_revision);
}
