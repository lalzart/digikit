/* Included by arena-project-host.c. Only transport replies and the
 * scheduling of the first worker completion are simulated. */
static void drain_reply(const uint32_t *page)
{
    ++EX_Q[4];
    for (unsigned i = 0; i < 5; ++i)
        EX_Q[32 + i] = page[i];
    EX_Q[37] = page[0];
}

static void drain_guards(void)
{
    struct lv_take *a = &live_state.takes[retire_index - 1u];
    uint32_t count = EX_Q[12], bytes = EX_Q[13], floor = ex_floor;
    for (unsigned j = 0; j < 6; ++j) {
        drain_reply(retirement);
        --EX_Q[32 + j];
        assert(!ex_project_drain() && ex_floor == floor && EX_Q[12] == count);
    }
    drain_reply(retirement);
    EX_Q[4] = EX_Q[43]; /* Still the same control frame. */
    assert(!ex_project_drain() && EX_Q[13] == bytes);
    drain_reply(retirement);
    ++a->export_leases;
    assert(!ex_project_drain() && EX_Q[13] == bytes);
    --a->export_leases;
    ++a->preview_leases;
    assert(!ex_project_drain() && EX_Q[13] == bytes);
    --a->preview_leases;
    ++a->lease.token;
    assert(!ex_project_drain() && EX_Q[13] == bytes);
    --a->lease.token;
    ++a->token;
    assert(!ex_project_drain() && EX_Q[13] == bytes);
    --a->token;
    ++a->epoch;
    assert(!ex_project_drain() && EX_Q[13] == bytes);
    --a->epoch;
    a->extent -= PAGE;
    assert(!ex_project_drain() && EX_Q[13] == bytes);
    a->extent += PAGE;
    ex_loading = 1;
    assert(!ex_project_drain() && EX_Q[13] == bytes);
    ex_loading = 0;
    ex_reserving = 1;
    assert(!ex_project_drain() && EX_Q[13] == bytes);
    ex_reserving = 0;
    assert(ex_floor == floor && EX_Q[12] == count);
}

/* An old ordinary request must never be mistaken for whole-project
 * release, even when it completes between invalidation and the first poll. */
static int drain_case(void)
{
    pressure_boot(3 * EIGHT);
    capture_length(0, 6);
    protect_frozen();
    capture_length(0, 6);
    capture_length(0, 6);
    uint32_t native = ex_high(NULL, NULL);
    assert(ex_floor == native && EX_Q[12] == RESIDENTS + 3);
    deferred.hold = 1;
    retire_tick();
    uint32_t old[6];
    memcpy(old, retirement, sizeof old);
    assert(retire_job && deferred.done && !old[5] && old[2] == RESIDENTS + 2);
    clear_project();
    assert(!ex_project_drain() && !memcmp(retire_page, old, sizeof old));
    deferred.hold = 0;
    deferred.done(deferred.ctx, deferred.result);
    assert(!retire_job);
    drain_reply(old);
    live_state.operation.job = 1;
    assert(!ex_project_drain() && retire_index == RESIDENTS + 2);
    live_state.operation.job = 0;
    assert(!ex_project_drain() && retirement[0] > old[0] && retirement[5] == EX_CLOSE);
    assert(retirement[2] == RESIDENTS + 3 && ex_floor == native);
    drain_guards();
    uint32_t serial = old[0];
    for (unsigned n = RESIDENTS + 3; n; --n) {
        assert(EX_Q[12] == n && retire_index == n && retirement[0] > serial);
        assert(retirement[5] == EX_CLOSE && retirement[1] == live_state.epoch - 1);
        serial = retirement[0];
        drain_reply(old);
        assert(!ex_project_drain() && EX_Q[12] == n);
        drain_reply(retirement);
        assert(ex_project_drain() == (n == 1));
        native += n > RESIDENTS ? EIGHT : SECOND;
        assert(ex_floor == native && EX_Q[15] == native && EX_Q[13] == EX_BYTES - native);
    }
    assert(ex_floor == EX_BYTES && !retire_index && !retire_job && !EX_Q[40]);

    /* Same and different project slots can both reuse the original
     * addresses. Each reload must have distinct tokens and epochs. */
    for (unsigned n = 0; n < 32; ++n) {
        sb_project_slot_byte = (n / 2) % 2;
        lv_release_session();
        sb_pin_reset();
        sb_reopen();
        uint32_t epoch = live_state.epoch;
        capture();
        assert(live_state.live[0] == 1 && live_state.takes[0].token == RESIDENTS + 4 + 2 * n);
        assert(live_state.takes[0].block_start == EX_BYTES - 3 * PAGE + 1024);
        capture();
        retire_tick();
        assert(!retirement[5] && retirement[0] > serial && retirement[1] == epoch);
        drain_reply(retirement);
        retire_tick();
        assert(!retire_index && EX_Q[12] == 1);
        clear_project();
        assert(!ex_project_drain() && retirement[5] == EX_CLOSE && retirement[1] == epoch);
        serial = retirement[0];
        drain_reply(retirement);
        assert(ex_project_drain() && live_state.epoch == epoch + 1);
    }
    puts("20 drained extents, 32 project reloads with ordinary and closing proofs");
    return 0;
}
