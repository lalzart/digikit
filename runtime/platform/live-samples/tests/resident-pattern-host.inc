/* Native clipboard boundaries on top of the real capture, routes, file
 * directory and SBL2 worker. The OS kit bytes are already copied at each
 * event. Check a populated destination and an unrelated foreground kit. */
static void pattern_at(unsigned p)
{
    select_pattern(p);
    sb_persist_tick();
    assert(session.owner.pattern == p && sb_persist_editable(host_kit));
}

static void pattern_check(unsigned p, unsigned mask)
{
    pattern_at(p);
    struct sb_links links;
    assert(!sb_links_load(&links, &session.owner, "ECHO"));
    assert(links.pattern == p && links.kit == 0x101 + p && sb_persist.tracks == mask);
    assert(!memcmp(&links, &session.links, offsetof(struct sb_links, project_high)));
    uint16_t frame[1025] = {0};
    uint32_t packet[6];
    sb_frame(0x802, frame, packet);
    for (unsigned t = 0; t < 16; ++t) {
        const struct sb_save_file *file = &links.files[t];
        unsigned selector = frame[0x70 + t * 0x30];
        if (!(mask & (1u << t))) {
            assert(!file->id);
            continue;
        }
        unsigned take = t % 2;
        assert(file->id == take + 1 && file->pattern == 0 && file->hash == audio[take].hash);
        assert(selector == 0x400 + sb_src_binding(t));
        routed_take(selector, take);
    }
}

static void pattern_trial(const char *scenario)
{
    enum { CLIP = 0x1980 };
    create(0);
    create(1);
    unsigned row = live_state.project_row[1] - 1u;
    /* An extra reference on T16 exercises a noncontiguous saved map. */
    sb_bind(host_kit, 15, LV_BUFFERS + LV_SNAPSHOTS + row);
    assert(!sb_persist_selected(row, 2, 15));
    sb_persist_tick();
    storage_step();
    sb_persist_tick();
    pattern_check(0, 0x8003);
    struct entry original = files[0];
    assert(sb_pattern_copy(CLIP, host_pattern, ROUTE_PATTERN_STRIDE) == CLIP);
    assert(host_moves == 1 && !sb_pattern_probe[0]);
    assert(sb_pattern_copy(CLIP, host_kit, ROUTE_KIT_STRIDE) == CLIP && host_moves == 2);
    assert(sb_pattern_probe[0] == 1 && sb_pattern_probe[2] == 1);
    pattern_at(1);
    sb_bind(host_kit, 3, LV_BUFFERS + LV_SNAPSHOTS + row);
    assert(!sb_persist_selected(row, 2, 3));
    sb_persist_tick();
    storage_step();
    sb_persist_tick();
    pattern_check(1, 8);
    struct entry prior = files[1];
    unsigned before = writes;
    sb_pattern_apply(host_kit, CLIP + 4);
    assert(sb_pattern_probe[1] == 1 && !sb_pattern_probe[3] && !work && writes == before);
    assert(sb_pattern_paste(host_pattern, CLIP, ROUTE_PATTERN_STRIDE) == host_pattern);
    assert(host_moves == 3 && sb_pattern_probe[1] == 1);
    assert(sb_pattern_paste(host_kit, CLIP, ROUTE_KIT_STRIDE) == host_kit && host_moves == 4);
    assert(sb_pattern_probe[3] == 1 && !work && writes == before);
    assert(!sb_persist_editable(host_kit));
    sb_persist_tick();
    assert(work && sb_persist.stage == PASTE);
    if (strcmp(scenario, "copy")) {
        int32_t expected = DK_LIVE_E_STALE;
        if (!strcmp(scenario, "copy-failed") || !strcmp(scenario, "copy-retry-stale") ||
            !strcmp(scenario, "copy-replaced")) {
            fail_write = 1;
            expected = DK_FILE_E_BUSY;
        } else if (!strcmp(scenario, "copy-stale")) {
            /* Simulate another valid writer advancing the source sector. */
            struct sb_destination owner = {0x351171ee, 0x101, 0, 0};
            struct sb_links links;
            assert(!sb_links_load(&links, &owner, "ECHO"));
            assert(!sb_links_remove(&links, &owner));
            ++before;
        } else {
            assert(!strcmp(scenario, "copy-owner"));
            ++project[0];
        }
        int32_t rc = work(argument);
        assert(rc == expected);
        work = 0;
        done(argument, rc);
        assert(!writing && writes == before && !memcmp(&prior, &files[1], sizeof prior));
        assert(!sb_pattern_probe[4] && (int32_t)sb_pattern_probe[5] == expected);
        assert(sb_persist.tracks == 8);
        if (rc == DK_LIVE_E_STALE) {
            assert(sb_persist.phase == DK_LIVE_SAVE_FAILED && sb_persist_retry() < 0);
            return;
        }
        assert(sb_persist.phase == DK_LIVE_SAVE_RETRYABLE);
        fail_write = 0;
        if (!strcmp(scenario, "copy-replaced")) {
            /* A newer edit cancels the entire failed paste. Retry only
             * the new unlink, not any of the former clipboard tracks. */
            sb_bind(host_kit, 3, 0);
            sb_persist_changed(3);
            assert(!sb_persist_retry());
            sb_persist_tick();
            assert(sb_persist.stage == UNLINK);
            storage_step();
            sb_persist_tick();
            pattern_check(1, 0);
            assert(!sb_pattern_probe[4] && writes == before + 1 && exports == 2);
            return;
        }
        select_pattern(0);
        assert(sb_persist_retry() == DK_LIVE_E_CONTEXT);
        select_pattern(1);
        assert(!sb_persist_retry() && sb_persist.stage == PASTE);
        sb_persist_tick();
        assert(work);
        if (!strcmp(scenario, "copy-retry-stale")) {
            struct sb_destination owner = {0x351171ee, 0x102, 1, 3};
            struct sb_links links;
            assert(!sb_links_load(&links, &owner, "ECHO"));
            assert(!sb_links_remove(&links, &owner));
            struct entry newer = files[1];
            rc = work(argument);
            assert(rc == DK_LIVE_E_STALE);
            work = 0;
            done(argument, rc);
            assert(!memcmp(&newer, &files[1], sizeof newer) && writes == before + 1);
            assert(sb_persist.phase == DK_LIVE_SAVE_FAILED && !sb_pattern_probe[4]);
            return;
        }
    }
    select_pattern(127);
    storage_step();
    assert(writes == before + 1 && count == 2 && !memcmp(&original, &files[0], sizeof original));
    assert(sb_pattern_probe[4] == 1 && !sb_pattern_probe[5] && !work);
    assert(exports == 2 && receipts == 2 && project_pool.unique == 2 && EX_Q[12] == 2);
    assert(project_pool.refs[0].tracks == 2 && project_pool.refs[1].tracks == 4);
    assert(!sb_src_binding(0));
    pattern_check(0, 0x8003);
    pattern_check(1, 0x8003);
    assert(!sb_src_binding(3));
    /* Reassign A02 T1 to live BUF and ensure A01 still owns the file. */
    sb_bind(host_kit, 0, 0);
    sb_persist_changed(0);
    sb_persist_tick();
    storage_step();
    sb_persist_tick();
    pattern_check(1, 0x8002);
    assert(sb_src_binding(0) == 1 && !memcmp(&original, &files[0], sizeof original));
    pattern_check(0, 0x8003);
    assert(project_pool.refs[0].tracks == 1 && project_pool.refs[1].tracks == 4);
    /* A change to the source itself invalidates the clipboard. */
    sb_bind(host_kit, 1, 0);
    sb_persist_changed(1);
    sb_persist_tick();
    storage_step();
    sb_persist_tick();
    pattern_check(0, 0x8001);
    pattern_check(1, 0x8002);
    sb_pattern_apply(host_kit, CLIP);
    assert((int32_t)sb_pattern_probe[5] == DK_LIVE_E_STALE && sb_pattern_probe[3] == 1);
    assert(writes == before + 3 && !work && exports == 2 && receipts == 2);
}
