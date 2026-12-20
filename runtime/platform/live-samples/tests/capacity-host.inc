/* Fill the project and keep subsequent captures resident until a matching
 * DSP retirement proves them idle. Generation numbers start at one. */
static int capacity_case(void)
{
    enum { frozen = SB_RESIDENT_TAKES + 1u, replacement = frozen + 1u, last = LV_GENERATIONS };
    struct lv_state *s = &live_state;
    pressure_boot(16 * THIRTY);
    for (unsigned i = RESIDENTS; i < SB_RESIDENT_TAKES; ++i)
        pressure_hold(i, 48000);
    struct lv_take before[SB_RESIDENT_TAKES];
    memcpy(before, s->takes, sizeof before);
    capture();
    freeze(0);
    assert(s->snapshots[0].generation == frozen && !s->takes[frozen - 1].slot);
    for (unsigned i = replacement; i <= last; ++i) {
        capture();
        assert(s->live[0] == i && !s->takes[i - 1].slot);
    }
    assert(EX_Q[12] == last && !memcmp(before, s->takes, sizeof before));
    const struct lv_settings settings = {0};
    assert(lv_prepare(0, &settings, tempo, 0) == DK_LIVE_E_IDENTITIES);
    assert(s->live[0] == last && s->snapshots[0].generation == frozen);

    /* A missing echo for the final generation must not hold the same
     * bit in any earlier word of the pin quarantine mask. */
    assert(sb_pin_start(0) > 0);
    uint32_t packet[6];
    for (unsigned i = 0; i < 512; ++i)
        assert(sb_pin_frame(packet));
    assert(sb_pin_tick() && s->last == DK_LIVE_E_LOAD);
    assert(sb_pin_held(last - 1) && !sb_pin_held(last));
    for (unsigned i = 31; i < last - 1; i += 32)
        assert(!sb_pin_held(i));

    /* Retire the first unpinned replacement, including a wrong echo. */
    struct lv_take *old = &s->takes[replacement - 1];
    uint32_t addr = old->block_start, token = old->token;
    retire_tick();
    assert(retire_index == replacement && retirement[2] == token);
    ++EX_Q[4];
    for (unsigned i = 0; i < 5; ++i)
        EX_Q[32 + i] = retirement[i];
    EX_Q[37] = retirement[0];
    --EX_Q[34];
    retire_tick();
    assert(old->state == LV_READY && EX_Q[12] == last);
    ++EX_Q[34];
    retire_tick();
    assert(old->state == LV_UNUSED && EX_Q[12] == last - 1);
    capture();
    assert(s->live[0] == replacement && old->token != token && old->block_start == addr);
    assert(!memcmp(before, s->takes, sizeof before) && s->snapshots[0].generation == frozen);
    sb_pin_invalidate();
    assert(sb_pin_held(last - 1));
    sb_pin_reset();
    assert(!sb_pin_held(last - 1));
    return 0;
}
