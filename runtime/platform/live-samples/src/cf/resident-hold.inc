/* The stock CLEAR keeps its old stamp. A subsequent rename
 * can recreate the exact former SBL2 key. Preserve the old documents and
 * refuse that slot and stamp, regardless of name. A fresh stamp or any
 * other slot remains eligible. RAM refusals survive project transitions
 * until a serial worker has made this observation durable. */
static struct {
    volatile uint32_t pending[128];
    volatile unsigned queued, io;
    uint32_t slot, stamp, backoff;
} holds;
/* Observations, completed markers, last result, outstanding count. */
volatile uint32_t sb_hold_probe[4];

static int32_t owner_allowed(uint32_t kit, uint32_t stamp)
{
    uint32_t slot = (kit >> 8) - 1u;
    if (slot >= 128 || !stamp || stamp == UINT32_MAX || holds.pending[slot] == stamp)
        return DK_LIVE_E_STALE;
    return sb_links_allowed(slot, stamp);
}

static void hold_request(uint32_t slot, uint32_t stamp)
{
    if (slot >= 128 || !stamp || stamp == UINT32_MAX)
        return;
    uint32_t irq = dkrt_irq_mask();
    if (!holds.pending[slot])
        ++holds.queued;
    holds.pending[slot] = stamp;
    ++sb_hold_probe[0];
    sb_hold_probe[3] = holds.queued;
    dkrt_irq_restore(irq);
}

static int32_t hold_step(uint8_t *arg)
{
    (void)arg;
    return sb_links_hold(holds.slot, holds.stamp);
}

static void hold_done(uint8_t *arg, int32_t result)
{
    (void)arg;
    sb_hold_probe[2] = result;
    uint32_t irq = dkrt_irq_mask();
    if (!result) {
        ++sb_hold_probe[1];
        if (holds.pending[holds.slot] == holds.stamp) {
            holds.pending[holds.slot] = 0;
            --holds.queued;
        }
        sb_hold_probe[3] = holds.queued;
    } else {
        holds.backoff = 128;
    }
    holds.io = 0;
    dkrt_irq_restore(irq);
}

void sb_hold_tick(void)
{
    if (!holds.queued || holds.io || session.io || project_pool.io)
        return;
    if (holds.backoff) {
        --holds.backoff;
        return;
    }
    for (unsigned i = 0; i < 128; ++i) {
        holds.slot = (holds.slot + 1u) & 127u;
        holds.stamp = holds.pending[holds.slot];
        if (!holds.stamp)
            continue;
        holds.io = 1;
        int32_t id = dkrt_io_post((uintptr_t)hold_step, (uintptr_t)hold_done, 0);
        if (id <= 0)
            hold_done(0, id ? id : DK_FILE_E_STATE);
        return;
    }
}
