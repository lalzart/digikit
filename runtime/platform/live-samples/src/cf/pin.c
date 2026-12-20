/* One immutable descriptor command can be in flight, issued at recorder idle.
 * Capture cannot replace its source between admission and DSP acceptance. */
#include "pin.h"
#include "main-capture.h"
#include "persistence.h"
extern uint32_t dkrt_irq_mask(void);
extern void dkrt_irq_restore(uint32_t);
enum { PIN_CMD = 0x53440000u, UNPIN_CMD = 0x53470000u, UNPIN_ACK = 0x40000000u, PIN_LIMIT = 512u };
#if SB_PROJECT_RESIDENCY
enum { HANDOFF_CMD = 0x53480000u, HANDOFF_ACK = 0x20000000u };
#endif
static struct {
    volatile uint32_t token, count, confirmed;
    uint32_t epoch, index, origin, left, right, frames, generation, releasing;
#if SB_PROJECT_RESIDENCY
    uint32_t row;
#endif
} pending;
/* Zero generation alone is not proof of a free DSP row. Failed pins,
 * timeouts and interrupted restores can all leave a row unavailable. */
#if SB_PROJECT_CAPACITY
static uint32_t uncertain[(LV_GENERATIONS + 31u) / 32u], reusable, lost;
#define HOLD_WORD(g) uncertain[(g) >> 5]
#define HOLD_BIT(g) (1u << ((g) & 31u))
#else
_Static_assert(LV_GENERATIONS <= 32u, "generation hold mask");
static uint32_t uncertain, reusable, lost;
#define HOLD_WORD(g) uncertain
#define HOLD_BIT(g) (1u << (g))
#endif

#if SB_PROJECT_RESIDENCY
/* Only a completed project drain can release a timed-out pin. Keep this
 * separate from invalidation, which can race a final DSP acknowledgement. */
void sb_pin_reset(void)
{
    pending.token = pending.count = pending.confirmed = 0;
    reusable = lost = 0;
    for (unsigned i = 0; i < SB_RESIDENT_TAKES; ++i)
        live_state.resident[i] = 0;
    for (unsigned i = 0; i < LV_GENERATIONS; ++i)
        live_state.project_row[i] = 0;
#if SB_PROJECT_CAPACITY
    for (unsigned i = 0; i < sizeof uncertain / sizeof uncertain[0]; ++i)
        uncertain[i] = 0;
#else
    uncertain = 0;
#endif
}
#endif

int sb_pin_releasing(void)
{
    return pending.token && pending.releasing;
}

/* A hidden destination may still be draining or unavailable. Only report
 * EMPTY after the DSP has actually acknowledged the release. */
int32_t sb_pin_empty(uint32_t i)
{
    if (i >= LV_SNAPSHOTS)
        return DK_LIVE_E_ARGUMENT;
    if (pending.token && pending.index == i)
        return DK_LIVE_E_DRAINING;
    return (lost & (1u << i)) ? DK_LIVE_E_LOAD : DK_LIVE_E_EMPTY;
}

int sb_pin_held(uint32_t generation)
{
    return generation < LV_GENERATIONS &&
           ((HOLD_WORD(generation) & HOLD_BIT(generation)) ||
            (sb_pin_releasing() && pending.generation == generation + 1u));
}

static int valid_private(const struct lv_take *a, uint32_t origin)
{
    return !a->slot && a->token && a->token < 0xffffu && origin < LV_BUFFERS &&
           a->origin == origin && sb_private_geometry(a) && !lv_validate_take(a);
}

static void issue(uint32_t i, uint32_t gen, const struct lv_take *a, uint32_t releasing)
{
    pending.epoch = live_state.epoch;
    pending.generation = gen;
    pending.origin = a->origin;
    pending.index = i;
    pending.left = a->block_start - 1024u + 32u;
    /* Word six is allocation metadata. Bit zero marks one physical plane.
     * Keeping the midpoint lets an early finish retain its full extent. */
    pending.right = (pending.left + a->extent / 2u) | !a->stereo;
    pending.frames = a->frames;
    pending.count = pending.confirmed = 0;
    pending.releasing = releasing;
#if SB_PROJECT_RESIDENCY
    pending.row = 0;
#endif
    live_state.phase = LV_COMMITTING;
    __asm__ volatile("" ::: "memory");
    pending.token = a->token;
}

#if SB_PROJECT_RESIDENCY
/* The DSP publishes another descriptor for the SAME planes. No copy,
 * gain change, operation completion or voice restart. Keep the original
 * F valid even if every acknowledgement is lost. */
int sb_pin_handoff(uint32_t pin, uint32_t row, uint32_t token)
{
    struct lv_state *s = &live_state;
    if (pin >= LV_SNAPSHOTS || row >= SB_RESIDENT_TAKES || !token)
        return -1;
    uint32_t mask = dkrt_irq_mask();
    uint32_t gen = s->snapshots[pin].generation;
    int rc = -1;
    if (s->phase != LV_IDLE || pending.token || sb_active())
        rc = 0;
    else if (sb_available() && gen && gen <= LV_GENERATIONS && !s->resident[row] &&
             !s->project_row[gen - 1u] && !sb_pin_held(gen - 1u)) {
        const struct lv_take *a = &s->takes[gen - 1u];
        if (a->token == token && a->epoch == s->epoch && a->exported &&
            valid_private(a, s->snapshots[pin].origin)) {
            issue(pin, gen, a, 1);
            pending.row = row + 1u;
            rc = 1;
        }
    }
    dkrt_irq_restore(mask);
    return rc;
}
#endif

static int unreferenced(uint32_t i, uint32_t gen)
{
    if (sb_pin_busy(i))
        return 0;
    for (unsigned n = 0; n < LV_BUFFERS; ++n)
        if (live_state.live[n] == gen)
            return 0;
    for (unsigned n = 0; n < LV_SNAPSHOTS; ++n)
        if (n != i && live_state.snapshots[n].generation == gen)
            return 0;
    const struct lv_take *a = &live_state.takes[gen - 1u];
    return !a->preview_leases && !a->export_leases;
}

int32_t sb_pin_release(uint32_t i, uint32_t token, int automatic)
{
    struct lv_state *s = &live_state;
    if (i >= LV_SNAPSHOTS || !token)
        return DK_LIVE_E_ARGUMENT;
    if (!sb_persist_releasable(i, token, automatic))
        return DK_LIVE_E_RESERVED;
    uint32_t mask = dkrt_irq_mask();
    uint32_t gen = s->snapshots[i].generation;
    int32_t rc = DK_LIVE_E_STALE;
    if (!sb_available() || !s->epoch)
        rc = DK_LIVE_E_CONTEXT;
    else if (s->phase != LV_IDLE || pending.token || sb_active())
        rc = DK_LIVE_E_DRAINING;
    else if (i < s->snapshots_issued && gen && gen <= LV_GENERATIONS) {
        const struct lv_take *a = &s->takes[gen - 1u];
        if (a->token == token && valid_private(a, s->snapshots[i].origin)) {
            if (sb_pin_held(gen - 1u) || !unreferenced(i, gen))
                rc = DK_LIVE_E_RESERVED;
            else {
                /* Close the row to assignment before submitting UNPIN.
                 * The pending hold still excludes its PCM from retirement. */
                s->snapshots[i].generation = 0;
                issue(i, gen, a, 1);
                rc = DK_LIVE_OK;
            }
        }
    }
    dkrt_irq_restore(mask);
    return rc;
}

uint32_t sb_pin_next(void)
{
    uint32_t high = live_state.snapshots_issued;
    if (high > LV_SNAPSHOTS)
        return LV_SNAPSHOTS;
    for (uint32_t i = 0; i < high; ++i)
        if ((reusable & (1u << i)) && !live_state.snapshots[i].generation)
            return i;
    return high;
}

int sb_pin_claim(uint32_t index, int failed)
{
    if (index >= LV_SNAPSHOTS || sb_pin_next() != index || live_state.snapshots[index].generation)
        return 0;
    if (index == live_state.snapshots_issued)
        ++live_state.snapshots_issued;
    reusable &= ~(1u << index);
    if (failed)
        lost |= 1u << index;
    return 1;
}

static int32_t start(uint32_t target)
{
    struct lv_state *s = &live_state;
    if (target >= LV_BUFFERS)
        return DK_LIVE_E_ARGUMENT;
    if (!sb_available() || !s->epoch)
        return DK_LIVE_E_CONTEXT;
    if (s->phase != LV_IDLE || pending.token || sb_active())
        return DK_LIVE_E_RECORDING;
    uint32_t gen = s->live[target];
    if (!gen || gen > LV_GENERATIONS)
        return DK_LIVE_E_EMPTY;
    const struct lv_take *a = s->takes + gen - 1;
    if (!valid_private(a, target) || s->snapshots_issued > LV_SNAPSHOTS)
        return DK_LIVE_E_STALE;
    if (s->next_operation >= 0x7ffffffeu || s->epoch >= 0x7ffffffeu)
        return DK_LIVE_E_IDENTITIES;
    uint32_t i;
    for (i = 0; i < s->snapshots_issued; ++i)
        if (s->snapshots[i].generation == gen)
            break;
    uint32_t existing = i < s->snapshots_issued;
    if (!existing) {
        i = sb_pin_next();
        if (!sb_pin_claim(i, 0))
            return DK_LIVE_E_SNAPSHOTS;
    }

    struct lv_operation *op = &s->operation;
    op->id = s->next_operation++;
    op->kind = LV_FREEZE;
    op->epoch = s->epoch;
    op->target = target;
    op->snapshot.index = i;
    op->generation = gen - 1u;
    op->cancel = op->running = op->job = op->commit_started = 0;
    op->complete = existing;
    if (op->complete) {
        s->last = op->result = DK_LIVE_DONE;
        return (int32_t)op->id;
    }
    s->last = op->result = DK_LIVE_OK;
    op->commit_started = 1;
    issue(i, gen, a, 0);
    return (int32_t)op->id;
}
int32_t sb_pin_start(uint32_t target)
{
    uint32_t mask = dkrt_irq_mask();
    int32_t rc = start(target);
    dkrt_irq_restore(mask);
    return rc;
}
uint32_t sb_pin_frame(uint32_t *packet)
{
    if (!pending.token || pending.confirmed || pending.count >= PIN_LIMIT)
        return 0;
    ++pending.count;
    packet[1] = pending.epoch;
    packet[2] = pending.left;
    packet[3] = pending.right;
    packet[4] = pending.frames;
#if SB_PROJECT_RESIDENCY
    if (pending.row) {
        packet[5] = ((pending.row - 1u) << 4) | pending.index;
        return HANDOFF_CMD | pending.token;
    }
#endif
    packet[5] = (pending.index << 8) | pending.origin;
    return (pending.releasing ? UNPIN_CMD : PIN_CMD) | pending.token;
}
void sb_pin_reply(uint32_t epoch, uint32_t identity)
{
#if SB_PROJECT_RESIDENCY
    if (pending.row) {
        uint32_t tag = ((pending.row - 1u) << 4) | pending.index;
        if (pending.token && pending.count && epoch == pending.epoch &&
            identity == (HANDOFF_ACK | (tag << 16) | pending.token))
            pending.confirmed = 1;
        return;
    }
#endif
    if (pending.token && pending.count && epoch == pending.epoch &&
        identity == ((pending.releasing ? UNPIN_ACK : 0) | (pending.index << 24) |
                     (pending.origin << 16) | pending.token))
        pending.confirmed = 1;
}
void sb_pin_invalidate(void)
{
    if (sb_pin_releasing()) {
        HOLD_WORD(pending.generation - 1u) |= HOLD_BIT(pending.generation - 1u);
        live_state.phase = LV_IDLE;
    }
    pending.token = reusable = lost = 0;
}

static int matches(const struct lv_take *a)
{
    return pending.confirmed && pending.epoch == live_state.epoch && a->token == pending.token &&
           a->epoch == pending.epoch && a->state == LV_READY && a->origin == pending.origin &&
           !a->slot && a->frames == pending.frames && a->block_start == pending.left + 992u &&
           sb_private_geometry(a) &&
           pending.right == ((pending.left + a->extent / 2u) | !a->stereo);
}
int sb_pin_tick(void)
{
    if (!pending.token)
        return 0;
    if (!pending.confirmed && pending.count < PIN_LIMIT)
        return 1;
    uint32_t mask = dkrt_irq_mask();
    struct lv_state *s = &live_state;
    struct lv_operation *op = &s->operation;
    if (sb_pin_releasing()) {
        uint32_t i = pending.index, gen = pending.generation;
        struct lv_take *a = &s->takes[gen - 1u];
#if SB_PROJECT_RESIDENCY
        if (pending.row) {
            uint32_t row = pending.row - 1u;
            if (matches(a) && s->snapshots[i].generation == gen &&
                !s->resident[row] && !s->project_row[gen - 1u]) {
                s->resident[row] = (uint16_t)gen;
                s->project_row[gen - 1u] = (uint16_t)pending.row;
            } else {
                s->resident[row] = UINT16_MAX;
                HOLD_WORD(gen - 1u) |= HOLD_BIT(gen - 1u);
            }
            pending.row = 0;
        } else
#endif
        if (matches(a) && !s->snapshots[i].generation && unreferenced(i, gen)) {
            sb_persist_released(i, pending.token);
            /* The separate voice retirement handshake still owns the PCM. */
#if SB_PROJECT_RESIDENCY
            if (!s->project_row[gen - 1u])
#endif
                a->exported = 0;
            reusable |= 1u << i;
        } else {
            lost |= 1u << i;
            HOLD_WORD(gen - 1u) |= HOLD_BIT(gen - 1u);
            s->last = DK_LIVE_E_LOAD;
        }
        pending.token = 0;
        s->phase = LV_IDLE;
    } else if (pending.token && pending.epoch == s->epoch && op->epoch == s->epoch &&
               op->kind == LV_FREEZE && op->commit_started) {
        const struct lv_take *a = &s->takes[pending.generation - 1u];
        if (matches(a) && s->live[pending.origin] == pending.generation) {
            s->snapshots[pending.index].origin = pending.origin;
            s->snapshots[pending.index].generation = pending.generation;
            op->complete = 1;
            s->last = op->result = DK_LIVE_DONE;
        } else {
            lost |= 1u << pending.index;
            HOLD_WORD(pending.generation - 1u) |= HOLD_BIT(pending.generation - 1u);
            s->last = op->result = DK_LIVE_E_LOAD;
        }
        pending.token = 0;
        op->commit_started = 0;
        s->phase = LV_IDLE;
    }
    dkrt_irq_restore(mask);
    return 1;
}
