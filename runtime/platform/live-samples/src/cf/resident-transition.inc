/* The whole-pool hook may run on a different task from the UI. A native
 * clear invalidates ownership immediately, but is NOT permission to recycle
 * any PCM. Only the UI can consume the final worker and DSP replies. */
enum { OPEN_PROJECT, AWAIT_STOCK, AWAIT_READERS };
static volatile uint32_t post_clear_pending;

static void transition_begin(void)
{
    post_clear_pending = AWAIT_STOCK;
    sb_transition_probe[4] = AWAIT_STOCK;
    ++sb_transition_probe[0];
    sb_close();
    sb_persist_close();
    /* MAIN uses the private capture packet. A restoring, idle or already
     * draining project has no stock controller to discard. sb_close()
     * requests DROP and leaves the token live until its DSP reply. */
    lv_restore_settings();
    lv_invalidate();
    live_state.phase = LV_DRAINING;
}

static void transition_cleared(void)
{
    if (post_clear_pending != AWAIT_STOCK)
        return;
    ++sb_transition_probe[1];
    sb_transition_probe[4] = AWAIT_READERS;
    post_clear_pending = AWAIT_READERS;
}

static int transition_ready(void)
{
    if (post_clear_pending != AWAIT_READERS || sb_active() || live_state.operation.job ||
        live_state.operation.running || live_state.operation.slot_work || !sb_persist_drained())
        return 0;

    /* A worker exiting its I/O loop can still own the callback that
     * releases its lease. Keep that callback's source alive. */
    uint32_t exporting, previewing, bytes;
    int32_t rc;
    lv_export_status(&exporting, &rc, &bytes);
    lv_preview_status(&previewing, &rc);
    return !exporting && !previewing;
}

static void transition_finish(void)
{
    /* The caller has verified every stock lease is invalid. */
    uint32_t epoch = live_state.epoch;
    for (uint32_t i = 0; i < LV_GENERATIONS; ++i)
        live_state.takes[i].lease.token = 0;
    live_state.phase = LV_DRAINING;
    if (!ex_project_drain() || post_clear_pending != AWAIT_READERS || epoch != live_state.epoch)
        return;
    sb_persist_reset();
    sb_pin_reset();
    lv_release_session();
    /* A second native clear can preempt the cold metadata reset. Recheck
     * its fence with interrupts masked before reopening the frame path. */
    uint32_t mask = dkrt_irq_mask();
    if (post_clear_pending == AWAIT_READERS && epoch == live_state.epoch) {
        sb_reopen();
        ++sb_transition_probe[2];
        sb_transition_probe[5] = epoch;
        sb_transition_probe[4] = OPEN_PROJECT;
        post_clear_pending = OPEN_PROJECT;
    } else {
        live_state.phase = LV_DRAINING;
    }
    dkrt_irq_restore(mask);
}
