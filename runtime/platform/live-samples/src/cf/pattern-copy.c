/* OS1.17 uses one mover for both halves of a native pattern clipboard
 * transfer. Observe only a completed kit copy at those two call sites.
 * The stock transfer always runs, including on RAM-only builds. */
#include "persistence.h"
#if SB_PROJECT_RESIDENCY
#include "resident-routes.h"
#endif
#include "dk_fw_project.h"

uint32_t sb_pattern_copy(uint32_t dst, uint32_t src, uint32_t bytes)
{
    uint32_t result = dk_fw_project_live_pattern_move(dst, src, bytes);
#if SB_PROJECT_RESIDENCY
    if (bytes == ROUTE_KIT_STRIDE)
        sb_pattern_snapshot(dst, src);
#endif
    return result;
}

uint32_t sb_pattern_paste(uint32_t dst, uint32_t src, uint32_t bytes)
{
    uint32_t result = dk_fw_project_live_pattern_move(dst, src, bytes);
#if SB_PROJECT_RESIDENCY
    if (bytes == ROUTE_KIT_STRIDE)
        sb_pattern_apply(dst, src);
#endif
    return result;
}

/* The checked-range wrapper tail-calls the stock saver. Its own callers
 * also use 0x80 for a mirror. Only a successful real-slot save can carry
 * the active project to its previously observed live stamp. */
extern uint32_t original_slot_save(uint32_t project, uint32_t slot, uint32_t progress);
uint32_t sb_native_slot_save(uint32_t project, uint32_t slot, uint32_t progress)
{
#if SB_PROJECT_RESIDENCY
    uint32_t epoch =
        slot < 128 && project == dk_fw_project_singleton() ? sb_slot_save_begin(slot) : 0;
#endif
    uint32_t result = original_slot_save(project, slot, progress);
#if SB_PROJECT_RESIDENCY
    if (epoch && (result & 255u) && project == dk_fw_project_singleton())
        sb_slot_save_end(slot, epoch);
#endif
    return result;
}

/* SAVE PROJECT AS first changes the live name in the UI, then dispatches
 * a worker which changes the slot before writing it. Observe exactly that
 * sequence. A failed write, mirror save or CREATE NEW cannot stand in. */
void sb_native_manage_name(uint32_t project, uint32_t name)
{
#if SB_PROJECT_RESIDENCY
    uint32_t epoch = project == dk_fw_project_singleton() ? sb_manage_name_begin() : 0;
#endif
    dk_fw_project_live_manage_name(project, name);
#if SB_PROJECT_RESIDENCY
    if (epoch)
        sb_manage_name_end(project == dk_fw_project_singleton() ? epoch : 0);
#endif
}

uint32_t sb_native_manage_save(uint32_t project, uint32_t slot, uint32_t progress)
{
#if SB_PROJECT_RESIDENCY
    uint32_t epoch = project == dk_fw_project_singleton() ? sb_manage_save_begin(slot) : 0;
#endif
    uint32_t result = dk_fw_project_live_manage_save(project, slot, progress);
#if SB_PROJECT_RESIDENCY
    if (epoch)
        sb_manage_end(slot, epoch, (result & 255u) && project == dk_fw_project_singleton());
#endif
    return result;
}

#if SB_PROJECT_RESIDENCY
static uint32_t managed_slot(uintptr_t job)
{
    const volatile uint32_t *entry = *(const volatile uint32_t *const volatile *)job;
    return *entry;
}
#endif

uint32_t sb_native_manage_rename(uintptr_t job)
{
#if SB_PROJECT_RESIDENCY
    uint32_t slot = managed_slot(job);
    uint32_t epoch = sb_manage_rename_begin(slot);
#endif
    uint32_t result = dk_fw_project_live_manage_rename((uint32_t)job);
#if SB_PROJECT_RESIDENCY
    if (epoch)
        sb_manage_end(slot, epoch, result & 255u);
#endif
    return result;
}

uint32_t sb_native_manage_clear(uintptr_t job)
{
#if SB_PROJECT_RESIDENCY
    uint32_t slot = managed_slot(job);
#endif
    uint32_t result = dk_fw_project_live_manage_clear((uint32_t)job);
#if SB_PROJECT_RESIDENCY
    if (result & 255u)
        sb_manage_cleared(slot);
#endif
    return result;
}

/* The MANAGE menu also uses a vector job for a single selected slot.
 * Its refresh completes inside each stock write before the next slot.
 * Preserve the per-slot return and ignore failed or non-cleared entries. */
uint32_t sb_native_manage_write(uint32_t cache, uint32_t slot, uint32_t progress)
{
    uint32_t result = dk_fw_project_live_manage_write(cache, slot, progress);
#if SB_PROJECT_RESIDENCY
    if (result & 255u)
        sb_manage_cleared(slot);
#endif
    return result;
}
