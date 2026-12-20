/* The native machine chooser's commit, not a preview or a sound lock.
 * The setter can notify observers. Leave it unmasked and only retarget
 * the still-current assignment after checking the resulting kit. */
#include "main-capture.h"
#include "port.h"
#include "sb-machine.h"
#include "dk_fw_machine.h"
#include "dk_fw_project.h"

extern uint32_t dkrt_irq_mask(void);
extern void dkrt_irq_restore(uint32_t);

int32_t sb_choose_machine(uint32_t active, int32_t track, int32_t type, int32_t a, int32_t b)
{
    uint32_t kit = 0, revision = 0;
    if ((uint32_t)track < 16 && sb_sample_code(type) && active && a == 1 && b == 1 &&
        active == dk_fw_project_active_kit(dk_fw_project_singleton())) {
        uint32_t mask = dkrt_irq_mask();
        kit = *LV_ACTIVE_KIT;
        revision = sb_binding_revision(kit, track, 0);
        dkrt_irq_restore(mask);
    }
    int32_t result = dk_fw_machine_set_kit(active, track, type, a, b);
    if (revision && active == dk_fw_project_active_kit(dk_fw_project_singleton()))
        sb_machine_changed(kit, track, type, revision);
    return result;
}
