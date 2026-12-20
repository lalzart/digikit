/* Diagnostic counters survive a close. Each project gets fresh map and
 * playback counters. The discovery candidate never authorizes disk I/O. */
volatile uint32_t sb_transition_probe[8];
static struct {
    struct sb_project_view view;
    uint32_t kit, pattern, retry;
} discovery;

int sb_persist_drained(void)
{
    return !session.io && !project_pool.io && !holds.io && !sb_restore_running();
}

void sb_persist_reset(void)
{
    /* Closed, callbacks delivered, no published route and no writer.
     * Preserve the revision counter so stale SRC confirmations fail. */
    clear_fields(&session, sizeof session);
    clear_fields(&project_pool, sizeof project_pool);
    clear_fields(&sb_persist, sizeof sb_persist);
    clear_fields(&discovery, sizeof discovery);
    pattern_clip.clipboard = pattern_write.clipboard = 0;
    clear_fields(&slot_save, sizeof slot_save);
    managing = 0;
    for (unsigned i = 0; i < 8; ++i)
        sb_project_probe[i] = 0;
    changed();
}

void sb_persist_auto(void)
{
    if (holds.io || session.started || project_pool.epoch || project_pool.io || !sb_available() ||
        live_state.phase != LV_IDLE || !live_state.epoch || live_state.snapshots_issued)
        return;
    struct sb_project_view now;
    sb_project_observe(&now);
    uint32_t kit = *LV_ACTIVE_KIT, pattern = *LV_ACTIVE_PATTERN;
    if (!now.cursor || !kit || !pattern) {
        discovery.kit = 0;
        return;
    }
    /* During a load the project header, selected index and playback
     * pointers change separately. Observe twice, then require the worker
     * to validate the saved name, slot and revision before scanning maps. */
    int match = kit == discovery.kit && pattern == discovery.pattern &&
                now.cursor == discovery.view.cursor && now.stamp == discovery.view.stamp;
    for (unsigned i = 0; i < 4; ++i)
        if (now.name[i] != discovery.view.name[i])
            match = 0;
    if (!match) {
        discovery.kit = kit;
        discovery.pattern = pattern;
        discovery.retry = 0;
        copy_fields(&discovery.view, &now, sizeof now);
        return;
    }
    /* Avoid repeatedly posting jobs at UI rate on a transient unsaved
     * project. A different observed owner bypasses the backoff. */
    if (discovery.retry) {
        --discovery.retry;
        return;
    }
    preload_open();
    if (project_pool.epoch) {
        ++sb_transition_probe[3];
        discovery.retry = 64;
    }
}
