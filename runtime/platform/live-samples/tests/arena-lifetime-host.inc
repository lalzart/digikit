/* Hold 128 project rows, F1..F16, the other three BUFs and eleven
 * quarantined allocations. Recycle the final two identities through the
 * production MAIN and retirement paths. Only transport replies are mocked. */
static int lifetime_case(void)
{
    enum { fixed = LV_GENERATIONS - 2, first = fixed + 1, last = LV_GENERATIONS };
    struct lv_state *s = &live_state;
    pressure_boot((fixed - RESIDENTS) * SECOND + 2 * THIRTY);
    uint32_t native = ex_high(NULL, NULL);
    for (unsigned i = RESIDENTS; i < SB_RESIDENT_TAKES; ++i)
        pressure_hold(i, 48000);
    for (unsigned i = 0; i < LV_SNAPSHOTS; ++i) {
        capture_length(0, 3);
        freeze(i);
        assert(s->snapshots[i].generation == SB_RESIDENT_TAKES + i + 1);
    }
    for (unsigned i = 1; i < LV_BUFFERS; ++i)
        capture_length(i, 3);
    for (unsigned i = EX_Q[12]; i < fixed; ++i) {
        pressure_hold(i, 48000);
        s->takes[i].state = LV_QUARANTINED;
    }
    struct lv_take held[fixed];
    memcpy(held, s->takes, sizeof held);
    tempo = 64 * 120;
    capture_length(0, 7);
    capture_length(0, 7);
    assert(EX_Q[12] == last && EX_Q[13] == EX_BYTES - native && ex_floor == native);
    assert(s->live[0] == last && s->next_generation == last + 1);
    const struct lv_settings settings = {.length = 7};
    uint32_t previous[2][6] = {{0}};
    for (unsigned token = last + 1; token < 0xffffu; ++token) {
        unsigned slot = (token - last - 1) & 1u, gen = first + slot;
        struct lv_take *a = &s->takes[gen - 1];
        uint32_t addr = a->block_start;
        assert(lv_prepare(0, &settings, tempo, 0) == DK_LIVE_E_IDENTITIES);
        retire_tick();
        assert(retire_index == gen && !retirement[5] && retirement[2] == token - 2);
        if (previous[slot][0]) {
            /* Same project, generation, physical interval and stereo planes. */
            assert(previous[slot][3] == retirement[3] && previous[slot][4] == retirement[4]);
            drain_reply(previous[slot]);
            retire_tick();
            assert(retire_index == gen && a->state == LV_READY && EX_Q[12] == last);
        }
        memcpy(previous[slot], retirement, sizeof retirement);
        drain_reply(retirement);
        retire_tick();
        assert(!retire_index && a->state == LV_UNUSED && EX_Q[12] == last - 1);
        capture_length(0, 7);
        assert(s->live[0] == gen && a->token == token && a->block_start == addr);
        assert(a->extent == THIRTY && a->frames == LV_MAX_FRAMES);
        assert(EX_Q[12] == last && EX_Q[13] == EX_BYTES - native && ex_floor == native);
        assert(!EX_Q[EX_FREE_BYTES] && !EX_Q[EX_LARGEST_GAP] && EX_Q[EX_REQUEST_BYTES] == THIRTY);
    }
    assert(!memcmp(held, s->takes, sizeof held));
    for (unsigned i = 0; i < LV_SNAPSHOTS; ++i)
        assert(s->snapshots[i].generation == SB_RESIDENT_TAKES + i + 1);
    for (unsigned i = 1; i < LV_BUFFERS; ++i)
        assert(s->live[i] == SB_RESIDENT_TAKES + LV_SNAPSHOTS + i);

    /* An empty arena after a full project drain does not reset the
     * boot-wide transport token. Never issue zero or the reserved 0xffff. */
    clear_project();
    assert(!ex_project_drain());
    for (unsigned n = last; n; --n) {
        assert(retire_index == n && retirement[5] == EX_CLOSE && EX_Q[12] == n);
        drain_reply(retirement);
        assert(ex_project_drain() == (n == 1));
    }
    lv_release_session();
    sb_pin_reset();
    sb_reopen();
    assert(!EX_Q[12] && !EX_Q[13] && ex_floor == EX_BYTES && sb_available());
    assert(s->next_generation == 0xffffu &&
           lv_prepare(0, &settings, tempo, 0) == DK_LIVE_E_IDENTITIES);
    printf("%u maximum-length replacements, %u drained identities, final token %u\n",
           0xfffeu - last, last, s->next_generation - 1);
    return 0;
}
