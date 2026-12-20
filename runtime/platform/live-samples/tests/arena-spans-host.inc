/* One native gap and two separate Sketchbook holes all look free. Only
 * the latter can be joined into a stereo recording, after a third ACK. */
enum { UPPER = SB_RESIDENT_TAKES - 3, BRIDGE, LOWER, NATIVE_GAP = 32, REMOVED = 16 };

static void fill_native_gap(void)
{
    /* A real sb_load admission owns the vector. Neither a capture nor an
     * already confirmed retirement may race it while the records move. */
    uint32_t count = EX_Q[12];
    retire_tick();
    assert(ex_loading && EX_Q[12] == count && retire_index == BRIDGE + 1);
    assert(arm(NONE) == DK_LIVE_E_RESERVED);
    uint32_t *r = stock[NATIVE_GAP], bytes = native_key[2] + 16;
    assert(r[6] >= bytes);
    memmove(stock[NATIVE_GAP + 1], r, (1024 - REMOVED - NATIVE_GAP) * sizeof stock[0]);
    memcpy(r, native_key, 4 * sizeof *r);
    r[4] -= r[6];
    r[5] = bytes;
    r[6] = 0;
    stock[NATIVE_GAP + 1][6] -= bytes;
    vector[1] += sizeof stock[0];
    native_admitted = NULL;
}

static void refuse_fragmented(void)
{
    struct lv_state *s = &live_state;
    const struct lv_settings settings = {.length = 7};
    uint32_t publication = s->publications;
    assert(lv_prepare(0, &settings, tempo, 0) > 0 && sb_arm(&s->operation) == DK_LIVE_E_RAM);
    assert(!sb_active() && s->phase == LV_IDLE && s->publications == publication);
    assert(s->live[0] == SB_RESIDENT_TAKES + 1 && s->snapshots[0].generation == s->live[0]);
    assert(EX_Q[EX_REQUEST_BYTES] == THIRTY && EX_Q[EX_FREE_BYTES] == 2 * SIXTEEN &&
           EX_Q[EX_LARGEST_GAP] == SIXTEEN);
}

static int spans_case(void)
{
    struct lv_state *s = &live_state;
    pressure_boot((SB_RESIDENT_TAKES - RESIDENTS - 1) * SECOND + 2 * SIXTEEN);
    uint32_t native = ex_high(NULL, NULL);
    uint32_t gap = stock[NATIVE_GAP + REMOVED][4] - stock[NATIVE_GAP][4];
    memmove(stock[NATIVE_GAP], stock[NATIVE_GAP + REMOVED],
            (1024 - REMOVED - NATIVE_GAP) * sizeof stock[0]);
    stock[NATIVE_GAP][6] = gap;
    vector[1] -= REMOVED * sizeof stock[0];
    assert(gap > THIRTY && ex_high(NULL, NULL) == native);
    for (unsigned i = RESIDENTS; i < SB_RESIDENT_TAKES; ++i)
        pressure_hold(i, i == UPPER || i == LOWER ? 768000 : 48000);
    capture_length(0, 3);
    freeze(0);
    struct lv_take before[SB_RESIDENT_TAKES + 1];
    memcpy(before, s->takes, sizeof before);
    assert(native == ex_floor && !EX_Q[EX_FREE_BYTES] && !EX_Q[EX_LARGEST_GAP]);
    assert(EX_Q[EX_REQUEST_BYTES] == SECOND);
    for (unsigned i = UPPER; i <= LOWER; i += 2) {
        ex_unlink_resident(i, s->epoch, s->takes[i].token);
        retire_tick();
        assert(retire_index == i + 1 && retirement[5] == (EX_UNLINK | i));
        drain_reply(retirement);
        retire_tick();
        assert(!retire_index && s->takes[i].state == LV_UNUSED);
    }
    tempo = 64 * 120;
    refuse_fragmented();
    deferred.hold = 1;
    ex_unlink_resident(BRIDGE, s->epoch, s->takes[BRIDGE].token);
    retire_tick();
    assert(retire_index == BRIDGE + 1 && deferred.done && retire_job);
    drain_reply(retirement);
    retire_tick();
    refuse_fragmented(); /* The worker still owns the submitted request. */
    deferred.hold = 0;
    deferred.done(deferred.ctx, deferred.result);

    uint32_t key[4] = {2001, 17, gap + PAGE - 16, 33};
    native_key = key;
    assert(sb_load(key, 1) < 0); /* Native growth cannot use either private hole. */
    key[2] = THIRTY - 16;
    native_admitted = fill_native_gap;
    assert(!sb_load(key, 1) && !native_admitted && ex_high(NULL, NULL) == native);
    assert(!memcmp(stock[NATIVE_GAP], key, sizeof key));
    native_key = NULL;
    retire_tick();
    assert(!retire_index && s->takes[BRIDGE].state == LV_UNUSED);
    capture_length(0, 7);
    const struct lv_take *a = &s->takes[s->live[0] - 1];
    assert(a->frames == 1440000 && a->extent == THIRTY);
    assert(a->block_start == before[UPPER].block_start + SIXTEEN - THIRTY);
    assert(a->token > before[SB_RESIDENT_TAKES].token && ex_floor == native);
    assert(EX_Q[EX_REQUEST_BYTES] == THIRTY &&
           EX_Q[EX_FREE_BYTES] == 2 * SIXTEEN + SECOND - THIRTY &&
           EX_Q[EX_LARGEST_GAP] == EX_Q[EX_FREE_BYTES]);
    assert(s->snapshots[0].generation == SB_RESIDENT_TAKES + 1);
    for (unsigned i = 0; i <= SB_RESIDENT_TAKES; ++i)
        if (i < UPPER || i > LOWER)
            assert(!memcmp(&before[i], &s->takes[i], sizeof *a));
    printf("native gap %u, private free %u, largest %u, joined %u, requested %u, left %u\n", gap,
           2 * SIXTEEN, SIXTEEN, 2 * SIXTEEN + SECOND, THIRTY, EX_Q[EX_LARGEST_GAP]);
    return 0;
}
