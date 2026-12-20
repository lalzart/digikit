/* Check the full saved bank against the DSP routes and the on-disk maps. */
static void verify_pattern(unsigned first)
{
    unsigned p = pattern_for(first);
    select_pattern(p);
    sb_persist_tick();
    assert(sb_persist_editable(host_kit));
    struct sb_links links;
    struct sb_destination owner = {0x351171ee, 0x101u + p, p, 0};
    assert(!sb_links_load(&links, &owner, "ECHO"));
    assert(links.high_water == first + TRACKS &&
           !memcmp(&links, &session.links, offsetof(struct sb_links, project_high)));
    uint16_t frame[1025] = {0};
    uint32_t packet[6];
    reply(emit(frame, packet), packet);
    for (unsigned t = 0; t < 16; ++t) {
        unsigned selector = frame[0x70 + 0x30 * t];
        if (t >= TRACKS) {
            assert(!links.files[t].id);
            if (t != 15 || !protect_anchor)
                assert(!selector);
            continue;
        }
        unsigned n = first + t;
        const struct sb_save_file *f = &links.files[t];
        char path[64];
        assert(f->pattern == p && f->id == n + 1 && f->frames == FRAMES);
        assert(sb_save_path(f, path) && !strcmp(path, audio[n].path) && f->hash == audio[n].hash);
        unsigned row = live_state.project_row[n];
        assert(live_state.takes[n].exported && live_state.takes[n].state == LV_READY);
        assert(sb_src_binding(t) == selector - 0x400u);
        if (lose_ack && !n)
            assert(!row && selector == 0x401 + LV_BUFFERS && sb_pin_held(0));
        else {
            assert(row && row <= TAKES && live_state.resident[row - 1] == n + 1);
            assert(selector == 0x400 + LV_BUFFERS + LV_SNAPSHOTS + row);
            char label[16], expected[16];
            assert(sb_persist_resident_token(row - 1) == n + 1);
            assert(sb_persist_resident_label(row - 1, n + 1, label, sizeof label));
            assert(snprintf(expected, sizeof expected, "%c%02u-B1-%08X", 'A' + p / 16, 1 + p % 16,
                            n + 1) == 15);
            assert(!strcmp(label, expected) && sb_persist_selectable(row - 1, n + 1));
            assert(!sb_persist_selectable(row - 1, n + 2));
            assert(!sb_persist_resident_label(row - 1, n + 2, label, sizeof label));
        }
        const struct descriptor *d = routed_take(selector, n);
        for (unsigned ch = 0; ch < 2; ++ch) {
            const uint16_t *x = plane(ch ? d->right : d->left);
            for (unsigned i = 0; i < FRAMES; ++i)
                assert(x[i] == sample(n, ch, i));
        }
    }
}

/* Re-freezing the current BUF and selecting a saved SRC choice should
 * both work at capacity. Each new link costs just one sector write. */
static void verify_reuse(unsigned p, const struct sb_save_file *file, unsigned track)
{
    unsigned before = writes;
    for (unsigned i = 0; i < 12; ++i)
        advance();
    assert(!work && sb_persist.phase == DK_LIVE_SAVED && writes == before + 1);
    assert(exports == TAKES && receipts == TAKES && EX_Q[12] == TAKES &&
           project_pool.unique == TAKES);
    struct sb_links links;
    struct sb_destination owner = {0x351171ee, 0x101u + p, p, 0};
    assert(!sb_links_load(&links, &owner, "ECHO"));
    assert(links.high_water == TAKES && links.files[track].hash == audio[TAKES - 1].hash);
    assert(!memcmp(file, &links.files[track], sizeof *file));
    assert(!memcmp(&links, &session.links, offsetof(struct sb_links, project_high)));
}

static void reuse_final_take(void)
{
    unsigned p = pattern_for(TAKES - 1);
    unsigned row = live_state.project_row[TAKES - 1] - 1;
    select_pattern(p);
    sb_persist_tick();
    struct sb_save_file file = session.links.files[TRACKS - 1];
    assert(file.id == TAKES && file.pattern == p);
    /* H16 T8 remains on the current BUF. Freeze it again on H16 T10. */
    assert(sb_pin_start(0) > 0 && live_state.operation.complete);
    unsigned frozen = LV_BUFFERS + live_state.operation.snapshot.index;
    assert(sb_persist_accepts(frozen, TRACKS + 1));
    sb_bind(host_kit, TRACKS + 1, frozen);
    sb_persist_changed(TRACKS + 1);
    assert(!sb_persist_placed(frozen, TRACKS + 1));
    refrozen = 1;
    verify_reuse(p, &file, TRACKS + 1);

    /* A01 T8 and H16 T8 used to collide at local ID 8. Assign saved H16
     * T8 to A01 T9 and verify both maps after switching back and forth. */
    select_pattern(0);
    sb_persist_tick();
    assert(session.links.files[TRACKS - 1].id == TRACKS);
    assert(sb_persist_selectable(row, TAKES));
    sb_bind(host_kit, TRACKS, LV_BUFFERS + LV_SNAPSHOTS + row);
    assert(!sb_persist_selected(row, TAKES, TRACKS));
    reused = 1;
    verify_reuse(0, &file, TRACKS);
    select_pattern(p);
    advance();
    assert(!sb_src_binding(TRACKS));
    assert(sb_src_binding(TRACKS + 1) == LV_BUFFERS + LV_SNAPSHOTS + row + 1);
    select_pattern(0);
    advance();
    assert(sb_src_binding(TRACKS) == LV_BUFFERS + LV_SNAPSHOTS + row + 1);
    assert(!sb_src_binding(TRACKS + 1));
    assert(!memcmp(&file, &session.links.files[TRACKS], sizeof file));
}

/* Replace A01 T9's H16 recording with A01 T8's only saved link, then
 * change T8 to live BUF before the worker runs. The new link must land
 * first, otherwise the unlink drops the only saved owner of that row. */
static void move_last_link(void)
{
    unsigned row = live_state.project_row[TRACKS - 1] - 1;
    unsigned before = writes;
    assert(session.links.files[TRACKS].id == TAKES && sb_persist_selectable(row, TRACKS));
    sb_bind(host_kit, TRACKS, LV_BUFFERS + LV_SNAPSHOTS + row);
    assert(!sb_persist_selected(row, TRACKS, TRACKS));
    sb_bind(host_kit, TRACKS - 1, 0);
    sb_persist_changed(TRACKS - 1);
    moved = 1;
    for (unsigned i = 0; i < 12; ++i) {
        advance();
        assert(sb_persist_resident_token(row) == TRACKS);
    }
    assert(!work && sb_persist.phase == DK_LIVE_SAVED && writes == before + 2);
    assert(sb_persist.token == TRACKS && sb_persist.pin == row && sb_persist.progress == FRAMES);
    assert(exports == TAKES && project_pool.unique == TAKES && EX_Q[12] == TAKES);
    struct sb_links links;
    struct sb_destination owner = {0x351171ee, 0x101u, 0, 0};
    assert(!sb_links_load(&links, &owner, "ECHO"));
    assert(!links.files[TRACKS - 1].id && links.files[TRACKS].id == TRACKS);
    assert(links.files[TRACKS].hash == audio[TRACKS - 1].hash);
    assert(!memcmp(&links, &session.links, offsetof(struct sb_links, project_high)));
}
