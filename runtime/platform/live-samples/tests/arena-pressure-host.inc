/* Included by arena-project-host.c. Synthetic native records and project
 * holds use the same layout as a successful restore. MAIN capture, freeze,
 * reservation and retirement run the production code with host replies. */
#if SB_PROJECT_RESIDENCY
#include "no-native-defaults.inc"
volatile uint8_t sb_project_slot_byte;
void sb_project_observe(struct sb_project_view *out)
{
    (void)out;
    assert(0); /* No project reads on the reservation path. */
}
_Static_assert(SB_RESIDENT_TAKES >= 17, "pressure fixture needs the 17-take preload");
#endif

enum {
    PAGE = 8192,
    RESIDENTS = 17,
    SECOND = PAGE * 24,
    EIGHT = PAGE * 188,
    SIXTEEN = PAGE * 376,
    THIRTY = PAGE * 704
};
static struct lv_take protected[RESIDENTS + 1];
static uint32_t stock[1024][13];

static void pressure_hold(unsigned i, uint32_t frames)
{
    struct lv_take *a = &live_state.takes[i];
    *a = (struct lv_take){.state = LV_STAGING,
                          .epoch = live_state.epoch,
                          .token = live_state.next_generation++,
                          .stereo = 1,
                          .frames = frames,
                          .bytes = frames * 4 + 80};
    assert(!ex_grab(a, (a->bytes + 8207u) & ~8191u));
    a->exported = 1;
#if SB_PROJECT_RESIDENCY
    if (i < SB_RESIDENT_TAKES)
        live_state.resident[i] = live_state.project_row[i] = (uint16_t)(i + 1u);
#endif
    a->state = LV_READY;
}

/* Fill all 1024 native records. The last one owns exactly one page, so a
 * later change to the native vector can express a precise one-page release. */
static void pressure_boot(uint32_t available)
{
    boot();
    uint32_t native = EX_BYTES - available - RESIDENTS * SECOND;
    uint32_t left = native / PAGE - 1, lo = 0;
    for (unsigned i = 0; i < 1024; ++i) {
        uint32_t pages = i == 1023 ? 1 : left / (1023 - i);
        assert(pages);
        stock[i][0] = i + 1;
        stock[i][2] = pages * PAGE - 16;
        stock[i][4] = lo + 1024;
        stock[i][5] = pages * PAGE;
        lo += stock[i][5];
        if (i < 1023)
            left -= pages;
    }
    vector[0] = (uintptr_t)stock;
    vector[1] = vector[0] + sizeof(stock);
    assert(lo == native && ex_high(NULL, NULL) == native);
    for (unsigned i = 0; i < RESIDENTS; ++i)
        pressure_hold(i, 48000);
    assert(ex_floor == native + available && !live_state.snapshots_issued);
}

static void protect_frozen(void)
{
    assert(live_state.live[0] == RESIDENTS + 1);
    uint32_t used = EX_Q[13];
    freeze(0);
    assert(EX_Q[13] == used);
    memcpy(protected, live_state.takes, sizeof protected);
}

static void check_frozen(void)
{
    assert(live_state.snapshots[0].generation == RESIDENTS + 1);
    assert(!memcmp(protected, live_state.takes, sizeof protected));
}

static void refuse(uint32_t length, int32_t reason)
{
    struct lv_state *s = &live_state;
    struct lv_take keep = s->takes[s->live[0] - 1];
    uint32_t publication = s->publications, gen = s->live[0], count = EX_Q[12], bytes = EX_Q[13];
    uint32_t floor = ex_floor;
    const struct lv_settings settings = {.length = length};
    int32_t result = lv_prepare(0, &settings, tempo, 0);
    if (reason == DK_LIVE_E_RAM) {
        assert(result > 0);
        result = sb_arm(&s->operation);
        assert(s->takes[s->operation.generation].state == LV_UNUSED);
    }
    assert(result == reason && !sb_active() && !ex_reserving && s->phase == LV_IDLE);
    assert(gen == s->live[0] && !memcmp(&keep, &s->takes[gen - 1], sizeof keep));
    assert(publication == s->publications && count == EX_Q[12] && bytes == EX_Q[13]);
    assert(floor == ex_floor);
    check_frozen();
}

/* Advance one retirement even if the tick immediately posts the next. */
static void release_old(uint32_t gen)
{
    retire_tick();
    assert(retire_index == gen && retirement[2] == live_state.takes[gen - 1].token);
    ++EX_Q[4];
    for (unsigned i = 0; i < 5; ++i)
        EX_Q[32 + i] = retirement[i];
    EX_Q[37] = retirement[0];
    retire_tick();
    assert(live_state.takes[gen - 1].state == LV_UNUSED);
    check_frozen();
}

static void fragmented(void)
{
    pressure_boot(6 * EIGHT);
    struct lv_state *s = &live_state;
    capture_length(0, 6);
    protect_frozen();
    capture_length(0, 6);
    uint32_t first = s->live[0], first_addr = s->takes[first - 1].block_start;
    capture_length(1, 6);
    uint32_t middle = s->live[1];
    capture_length(2, 6);
    uint32_t last = s->live[2], last_addr = s->takes[last - 1].block_start;
    capture_length(0, 6);
    capture_length(2, 6);
    uint32_t native = ex_high(NULL, NULL);
    assert(native == ex_floor && EX_Q[12] == RESIDENTS + 6);
    retire_tick();
    refuse(6, DK_LIVE_E_RAM); /* The first old voice has not replied yet. */
    release_old(first);
    release_old(last);
    assert(EX_BYTES - native - EX_Q[13] == SIXTEEN);
    refuse(7, DK_LIVE_E_RAM); /* Two nonadjacent 8 s holes cannot fit 16 s. */
    capture_length(1, 6);
    assert(s->takes[s->live[1] - 1].block_start == first_addr);
    release_old(middle);
    assert(EX_BYTES - native - EX_Q[13] == SIXTEEN);
    capture_length(0, 7);
    struct lv_take *a = &s->takes[s->live[0] - 1];
    assert(a->block_start == last_addr && a->frames == 768000 && a->extent == SIXTEEN);
    assert(EX_Q[13] + native == EX_BYTES && ex_floor == native);
    check_frozen();
    printf("%u stock bytes, 17 project takes, two 8-second holes, 16-second retry\n", native);
}

static void maximum(void)
{
    tempo = 64 * 120;
    pressure_boot(2 * THIRTY - PAGE);
    assert(lv_duration(7, tempo) == 1440000);
    assert(lv_duration(7, tempo - 1) == DK_LIVE_E_TOO_LONG);
    capture_length(0, 7);
    protect_frozen();
    uint32_t native = ex_high(NULL, NULL);
    assert(ex_floor - native == THIRTY - PAGE);
    refuse(7, DK_LIVE_E_RAM);
    vector[1] -= sizeof stock[0];
    assert(ex_high(NULL, NULL) == native - PAGE);
    capture_length(0, 7);
    const struct lv_take *a = &live_state.takes[live_state.live[0] - 1];
    assert(a->extent == THIRTY && a->block_start == native - PAGE + 1024);
    assert(a->frames == 1440000 && !a->slot && EX_Q[13] + native - PAGE == EX_BYTES);
    retire_tick();
    assert(!retire_index);
    check_frozen();
    printf("%u native bytes, 17 project holds and two %u-byte 30-second blocks\n", native - PAGE,
           a->extent);
}

static void identities(void)
{
    pressure_boot(16 * THIRTY);
    capture();
    protect_frozen();
    for (unsigned i = 1; i < LV_GENERATIONS - RESIDENTS - LV_BUFFERS; ++i) {
        capture();
        freeze(i);
    }
    for (unsigned b = 0; b < LV_BUFFERS; ++b)
        capture_into(b);
    assert(EX_Q[12] == LV_GENERATIONS && ex_floor - ex_high(NULL, NULL) > THIRTY);
    retire_tick();
    assert(!retire_index);
    refuse(7, DK_LIVE_E_IDENTITIES);
    printf("%u resident, %u frozen, %u live, %u bytes free\n", RESIDENTS,
           live_state.snapshots_issued, LV_BUFFERS, ex_floor - ex_high(NULL, NULL));
}

static int pressure_case(const char *name)
{
    if (!strcmp(name, "fragmented"))
        fragmented();
    else if (!strcmp(name, "maximum"))
        maximum();
    else if (!strcmp(name, "identities"))
        identities();
    else
        return 1;
    return 0;
}
