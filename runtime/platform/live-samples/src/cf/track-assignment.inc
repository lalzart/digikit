/* Track assignment and rollback. Every yielding setter can change the
 * active project. Recheck the originating owner before the next edit. */
/* The OS 1.17 parameter setter returns the current value via vtable +0x28.
   A sample selector and a trig default can have different parameter objects. */
static uint32_t parameter_value(uint32_t object, uint32_t code)
{
    typedef uint32_t (*getter)(uint32_t, uint32_t);
    const getter *methods = *(const getter *const *)(uintptr_t)object;
    return methods[0x28u / sizeof(getter)](object, code);
}

static uint32_t set_track_default(uint32_t object, uint32_t code, uint32_t value)
{
    /* Notify and redraw. A Sketch assignment should never record a step lock. */
    return lv_fw_parameter_set(object, code, value, -1, 1, 0, 1);
}

#if SB_PROJECT_RESIDENCY
static int32_t sb_assign_choice(uint32_t row, uint32_t track, uint32_t token);
#endif
int32_t lv_assign(uint32_t row, uint32_t track)
{
#if SB_PROJECT_RESIDENCY
    if (row >= LV_BUFFERS + LV_SNAPSHOTS)
        return DK_LIVE_E_ARGUMENT;
    return sb_assign_choice(row, track, 0);
}

int32_t sb_assign_resident(uint32_t index, uint32_t token, uint32_t track)
{
    if (index >= SB_RESIDENT_TAKES || track >= 16 || !sb_persist_selectable(index, token))
        return DK_LIVE_E_RESERVED;
    return sb_assign_choice(LV_BUFFERS + LV_SNAPSHOTS + index, track, token);
}

static int32_t sb_assign_choice(uint32_t row, uint32_t track, uint32_t token)
{
    uint32_t keep = track & DK_LIVE_KEEP_TRACK;
    track &= ~DK_LIVE_KEEP_TRACK;
    uint32_t original_kit = *LV_ACTIVE_KIT, epoch = live_state.epoch;
    if (!sb_persist_editable(original_kit))
        return DK_LIVE_E_RESERVED;
    if (track >= 16u)
#else
    if (track >= 16u || row >= LV_BUFFERS + LV_SNAPSHOTS)
#endif
        return DK_LIVE_E_ARGUMENT;
    uint32_t frozen = row >= LV_BUFFERS;
    uint32_t index = frozen ? row - LV_BUFFERS : row;
    uint32_t generation;
#if SB_PROJECT_RESIDENCY
    if (token)
        generation = live_state.resident[index - LV_SNAPSHOTS];
    else
#endif
        generation = frozen ? live_state.snapshots[index].generation : live_state.live[index];
    if (!frozen) {
        int32_t result = lv_reserve_row(index);
        if (result < 0)
            return result;
    } else if (!generation || generation > LV_GENERATIONS)
        return DK_LIVE_E_EMPTY;
    if (generation && frozen && lv_validate_take(&live_state.takes[generation - 1u]))
        return DK_LIVE_E_STALE;
    uint32_t kit = *LV_ACTIVE_KIT;
#if SB_PROJECT_RESIDENCY
    if (kit != original_kit || epoch != live_state.epoch)
        return DK_LIVE_E_STALE;
    if (keep && !sb_persist_accepts(row, track))
        return DK_LIVE_E_IDENTITIES;
#endif
    uint32_t machine = kit ? LV_SOUND_MACHINE(sb_sound(kit, track)) : UINT32_MAX;
    uint32_t sample_code = sb_sample_code(machine);
    if (!sample_code)
        return DK_LIVE_E_FORMAT;
    enum { TRIG_LENGTH = 0x16u };
    uint32_t active_project = project();
    uint32_t sample = lv_fw_sample_parameter(active_project, sample_code, track);
    if (!sample)
        return DK_LIVE_E_CONTEXT;
    if (!sb_available()) return DK_LIVE_E_CONTEXT;
    if (frozen && live_state.takes[generation - 1u].slot) return DK_LIVE_E_FORMAT;
    uint32_t slot = 0;
    uint32_t old_slot = parameter_value(sample, sample_code);
    uint32_t length = 0, old_length = 0;
    /* Freezing the sound already on this track is a change of ownership.
     * The player may have shortened the gate since assigning the live BUF. */
    uint32_t binding = frozen ? sb_track_binding(track) : 0;
    int in_place = binding && binding <= LV_BUFFERS && live_state.live[binding - 1u] == generation;
    if (generation && machine == 0u && !in_place) {
        length = lv_fw_sample_parameter(active_project, TRIG_LENGTH, track);
        if (!length)
            return DK_LIVE_E_CONTEXT;
        old_length = parameter_value(length, TRIG_LENGTH);
        uint32_t wanted = live_state.takes[generation - 1u].trig_length;
#if SB_PROJECT_RESIDENCY
        if (epoch != live_state.epoch || !sb_persist_editable(kit))
            return DK_LIVE_E_STALE;
#endif
        if (set_track_default(length, TRIG_LENGTH, wanted) != wanted) {
#if SB_PROJECT_RESIDENCY
            if (epoch != live_state.epoch || !sb_persist_editable(kit))
                return DK_LIVE_E_STALE;
#endif
            set_track_default(length, TRIG_LENGTH, old_length);
            return DK_LIVE_E_LOAD;
        }
    }
#if SB_PROJECT_RESIDENCY
    if (epoch != live_state.epoch || !sb_persist_editable(kit))
        return DK_LIVE_E_STALE;
#endif
    if ((in_place && old_slot == slot) || set_track_default(sample, sample_code, slot) == slot) {
#if SB_PROJECT_RESIDENCY
        /* The setters may yield. Keep the binding, version and save receipt
         * on a single map. File operations run later on the worker. */
        uint32_t mask = dkrt_irq_mask();
        if (epoch == live_state.epoch && sb_persist_editable(kit) &&
            (!token || sb_persist_selectable(index - LV_SNAPSHOTS, token))) {
            sb_bind(kit, track, row);
            if (token) {
                int32_t rc = sb_persist_selected(index - LV_SNAPSHOTS, token, track);
                dkrt_irq_restore(mask);
                return rc;
            }
            if (sb_track_binding(track) == row + 1u) {
                sb_persist_changed(track);
                int32_t rc = keep ? sb_persist_placed(row, track) : DK_LIVE_OK;
                dkrt_irq_restore(mask);
                return rc;
            }
        }
        dkrt_irq_restore(mask);
#else
        sb_bind(kit, track, row);
        sb_persist_changed(track);
        return DK_LIVE_OK;
#endif
    }
#if SB_PROJECT_RESIDENCY
    /* A reloaded project may have identical native pointers. Never write
     * a rollback value through an old project's parameter handle. */
    if (epoch != live_state.epoch || !sb_persist_editable(kit))
        return DK_LIVE_E_STALE;
#endif
    set_track_default(sample, sample_code, old_slot);
#if SB_PROJECT_RESIDENCY
    if (epoch != live_state.epoch || !sb_persist_editable(kit))
        return DK_LIVE_E_STALE;
#endif
    if (length)
        set_track_default(length, TRIG_LENGTH, old_length);
    return DK_LIVE_E_LOAD;
}
