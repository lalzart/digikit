/* The directory has committed the last unlink. Simulate only the DSP
 * reply and scheduler latency. The new capture uses the production arena. */
static void unlink_full_table(void)
{
    /* Exhaust identities independently of RAM. After the restored files
     * and F1..16, model unavailable rows with unresolved DSP ownership. */
    pressure_boot((LV_GENERATIONS - RESIDENTS + 1u) * SECOND);
    struct lv_state *s = &live_state;
    for (unsigned i = RESIDENTS; i < LV_GENERATIONS; ++i) {
        pressure_hold(i, 48000);
        if (i >= SB_RESIDENT_TAKES + LV_SNAPSHOTS)
            s->takes[i].state = LV_QUARANTINED;
        else if (i >= SB_RESIDENT_TAKES)
            s->snapshots[s->snapshots_issued++].generation = i + 1;
    }
    const struct lv_settings settings = {.length = 3};
    assert(ex_floor == ex_high(NULL, NULL) + SECOND && EX_Q[12] == LV_GENERATIONS);
    assert(lv_prepare(0, &settings, tempo, 0) == DK_LIVE_E_IDENTITIES);
    uint32_t index = SB_RESIDENT_TAKES - 1;
    struct lv_take *a = &s->takes[index];
    uint32_t block = a->block_start, token = a->token;
    ex_unlink_resident(index, s->epoch, token);
    retire_tick();
    assert(retire_index == index + 1 && retirement[5] == (EX_UNLINK | index));
    assert(lv_prepare(0, &settings, tempo, 0) == DK_LIVE_E_IDENTITIES);
    uint32_t first[6];
    memcpy(first, retirement, sizeof first);
    drain_reply(retirement);
    retire_tick();
    assert(!retire_index && EX_Q[12] == LV_GENERATIONS - 1 && a->state == LV_UNUSED);
    capture_length(0, 3);
    assert(s->live[0] == index + 1 && a->token > token && a->block_start == block);
    assert(EX_Q[12] == LV_GENERATIONS && ex_floor == ex_high(NULL, NULL) + SECOND);
    for (unsigned i = 0; i < s->snapshots_issued; ++i)
        assert(s->snapshots[i].generation == SB_RESIDENT_TAKES + i + 1);
    for (unsigned i = SB_RESIDENT_TAKES + LV_SNAPSHOTS; i < LV_GENERATIONS; ++i)
        assert(s->takes[i].state == LV_QUARANTINED && s->takes[i].extent == SECOND);

    /* Publish the replacement in the same row, then unlink it too. Even
     * the epoch and both range endpoints match the replayed reply. */
    s->live[0] = 0;
    a->exported = 1;
    s->resident[index] = index + 1;
    s->project_row[index] = index + 1;
    ex_unlink_resident(index, s->epoch, a->token);
    retire_tick();
    assert(retire_index == index + 1 && retirement[0] > first[0]);
    assert(retirement[1] == first[1] && retirement[2] == a->token);
    assert(retirement[3] == first[3] && retirement[4] == first[4] && retirement[5] == first[5]);
    uint32_t held = EX_Q[13], releases = EX_Q[10];
    drain_reply(first);
    retire_tick();
    assert(retire_index == index + 1 && a->state == LV_READY && s->resident[index] == index + 1);
    assert(EX_Q[13] == held && EX_Q[10] == releases);
    drain_reply(retirement);
    retire_tick();
    assert(!retire_index && !s->resident[index] && a->state == LV_UNUSED);
    assert(EX_Q[13] == held - SECOND && EX_Q[10] == releases + 1);
    printf("last of %u restored takes reclaimed with %u identities full\n", SB_RESIDENT_TAKES,
           LV_GENERATIONS);
}

static void unlink_moved_take(void)
{
    /* A discarded capture can put the next saved take in a different
     * allocation from its DSP row. Releasing it must spare both neighbours. */
    pressure_boot(0);
    struct lv_state *s = &live_state;
    unsigned row = SB_RESIDENT_TAKES - 1u, i = RESIDENTS - 1u;
    uint32_t token = s->takes[i].token;
    s->resident[i] = 0;
    s->resident[row] = (uint16_t)(i + 1u);
    s->project_row[i] = (uint16_t)(row + 1u);
    ex_unlink_resident(row, s->epoch, token);
    s->live[0] = i + 1u;
    retire_tick();
    assert(!retire_index);
    ex_relink_resident(row);
    s->live[0] = 0;
    retire_tick();
    assert(!retire_index);
    ex_unlink_resident(row, s->epoch, token);
    retire_tick();
    assert(retire_index == i + 1u && retirement[5] == (EX_UNLINK | row));
    assert(s->resident[row] && s->project_row[i] && retirement[2] == token);
    drain_reply(retirement);
    retire_tick();
    assert(!s->resident[row] && !s->project_row[i] && s->takes[i].state == LV_UNUSED);
    assert(s->resident[i - 1u] == i && s->takes[i - 1u].state == LV_READY);
}

static int unlink_case(void)
{
    pressure_boot(0);
    struct lv_state *s = &live_state;
    enum { index = RESIDENTS - 1 };
    struct lv_take *a = &s->takes[index];
    uint32_t token = a->token, block = a->block_start, held = EX_Q[13], floor = ex_floor;
    memcpy(protected, s->takes, sizeof protected);
    assert(arm(NONE) == DK_LIVE_E_RAM && floor == ex_high(NULL, NULL));
    ex_unlink_resident(SB_RESIDENT_TAKES, s->epoch, token);
    ex_unlink_resident(index, s->epoch + 1u, token);
    ex_unlink_resident(index, s->epoch, token - 1u);
    retire_tick();
    assert(!retire_index);

    a->preview_leases = 1;
    ex_unlink_resident(index, s->epoch, token);
    retire_tick();
    assert(!retire_index);
    a->preview_leases = 0;
    a->export_leases = 1;
    retire_tick();
    assert(!retire_index);
    a->export_leases = 0;
    s->snapshots[15].generation = index + 1;
    retire_tick();
    assert(!retire_index);
    s->snapshots[15].generation = 0;
    s->live[3] = index + 1;
    retire_tick();
    assert(!retire_index);
    s->live[3] = 0;
    deferred.hold = 1;
    retire_tick();
    assert(retire_job && deferred.done && retire_index == index + 1u);
    assert(retirement[5] == (EX_UNLINK | index) && retirement[2] == token);
    drain_reply(retirement);
    retire_tick();
    assert(held == EX_Q[13] && a->state == LV_READY && ex_floor == floor);
    deferred.hold = 0;
    deferred.done(deferred.ctx, deferred.result);
    for (unsigned j = 0; j < 6; ++j) {
        drain_reply(retirement);
        --EX_Q[32 + j];
        retire_tick();
        assert(held == EX_Q[13] && a->state == LV_READY && ex_floor == floor);
    }
    assert(arm(NONE) == DK_LIVE_E_RAM);
    drain_reply(retirement);
    a->export_leases = 1;
    retire_tick();
    assert(held == EX_Q[13] && ex_floor == floor);
    a->export_leases = 0;
    retire_tick();
    assert(!retire_index && a->state == LV_UNUSED && held - SECOND == EX_Q[13]);
    assert(EX_Q[12] == index && ex_floor == floor + SECOND && EX_Q[41] == token);

    capture_length(0, 3);
    assert(s->live[0] == index + 1 && a->token > token && a->block_start == block);
    assert(ex_floor == floor && EX_Q[13] == held && EX_Q[12] == RESIDENTS);
    assert(!memcmp(protected, s->takes, index * sizeof *a));
    /* The old identity must not authorize release of a new exported take
     * using the same generation and both of the same sample planes. */
    a->exported = 1;
    s->live[0] = 0;
    ex_unlink_resident(index, s->epoch, token);
    retire_tick();
    assert(!retire_index && a->state == LV_READY);

    /* A project change supersedes even a lost unlink acknowledgement. */
    ex_unlink_resident(0, s->epoch, s->takes[0].token);
    retire_tick();
    uint32_t old[6];
    memcpy(old, retirement, sizeof old);
    assert(retire_index == 1 && old[5] == EX_UNLINK);
    clear_project();
    assert(!ex_project_drain() && retirement[5] == EX_CLOSE && retirement[0] > old[0]);
    drain_reply(old);
    assert(!ex_project_drain() && EX_Q[13] == held);
    for (unsigned n = RESIDENTS; n; --n) {
        assert(retire_index == n && retirement[5] == EX_CLOSE);
        drain_reply(retirement);
        assert(ex_project_drain() == (n == 1));
    }
    puts("one of 17 restored takes reclaimed and reused under full RAM pressure");
    unlink_full_table();
    unlink_moved_take();
    return 0;
}
