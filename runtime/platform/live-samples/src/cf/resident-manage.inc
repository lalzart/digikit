/* Only the panel's Save As name setter may arm a transfer to another
 * slot. A MANAGE rename is a separate job, confined to the loaded slot.
 * During either operation the live header and listing change at different
 * points. Hold the UI writer until both have been observed coherently. */
enum { MANAGE_NAME = 1, MANAGE_ARMED, MANAGE_SAVE, MANAGE_RENAME };
static struct {
    uint32_t epoch, ticks;
    struct sb_project_view named;
} manage;
/* Armed names, recognized saves, active renames, accepted ownership
 * changes, verified clears, last slot, last observed live and saved stamps. */
volatile uint32_t sb_manage_probe[8];

static int manage_live(void)
{
    return managing && manage.epoch == session.epoch && manage.epoch == live_state.epoch &&
           !session.closed && !project_pool.closed && session.ready &&
           session.kit == *LV_ACTIVE_KIT && session.pattern == *LV_ACTIVE_PATTERN &&
           sb_persist.stage == IDLE && !session.io && !session.pending && !session.remove;
}

static int manage_wait(void)
{
    if (manage_live() && ++manage.ticks <= 1024)
        return 1;
    managing = 0;
    return 0;
}

static uint32_t manage_begin(uint32_t slot, uint32_t action)
{
    if (!slot_matches(slot, session.owner.project))
        return 0;
    manage.epoch = session.epoch;
    manage.ticks = 0;
    managing = action;
    pattern_clip.clipboard = 0;
    return manage.epoch;
}

uint32_t sb_manage_name_begin(void)
{
    return manage_begin((session.owner.kit >> 8) - 1u, MANAGE_NAME);
}

void sb_manage_name_end(uint32_t epoch)
{
    if (managing != MANAGE_NAME)
        return;
    sb_project_observe(&manage.named);
    if (epoch != manage.epoch || !manage_live() || manage.named.cursor != session.view.cursor ||
        !manage.named.stamp || manage.named.stamp == UINT32_MAX) {
        managing = 0;
        return;
    }
    ++sb_manage_probe[0];
    managing = MANAGE_ARMED;
}

static int same_named(const struct sb_project_view *view)
{
    if (view->stamp != manage.named.stamp)
        return 0;
    for (unsigned i = 0; i < 4; ++i)
        if (view->name[i] != manage.named.name[i])
            return 0;
    return 1;
}

uint32_t sb_manage_save_begin(uint32_t slot)
{
    if (managing != MANAGE_ARMED)
        return 0;
    struct sb_project_view view;
    sb_project_observe(&view);
    sb_manage_probe[5] = slot;
    uint32_t stamp = 0;
    enum sb_slot_state state = sb_project_slot_state(slot, &stamp);
    if (!manage_live() || view.cursor != session.view.cursor || !same_named(&view) || slot >= 128 ||
        (view.cursor >> 8) == slot + 1u ||
        (state != SB_SLOT_EMPTY && (state != SB_SLOT_CLEARED || !stamp || stamp == UINT32_MAX ||
                                    stamp == manage.named.stamp))) {
        managing = 0;
        return 0;
    }
    ++sb_manage_probe[1];
    managing = MANAGE_SAVE;
    return manage.epoch;
}

uint32_t sb_manage_rename_begin(uint32_t slot)
{
    uint32_t epoch = manage_begin(slot, MANAGE_RENAME);
    if (epoch) {
        ++sb_manage_probe[2];
        sb_manage_probe[5] = slot;
    }
    return epoch;
}

void sb_manage_end(uint32_t slot, uint32_t epoch, int success)
{
    if (!epoch || epoch != manage.epoch || (managing != MANAGE_SAVE && managing != MANAGE_RENAME))
        return;
    struct sb_destination to;
    struct sb_project_view view;
    char name[17];
    sb_project_observe(&view);
    sb_manage_probe[6] = view.stamp;
    if (success && manage_live() &&
        view.cursor == ((slot + 1u) << 8 | (session.view.cursor & 255u)) &&
        sb_project_owner(&to, name) && to.kit == view.cursor &&
        to.pattern == session.owner.pattern) {
        sb_manage_probe[7] = to.project;
        unsigned renamed = 0;
        for (unsigned i = 0; i < 16; ++i)
            renamed |= name[i] != session.name[i];
        /* Rename always returns one, including on a write failure. Require
         * a changed listing name matching the live bytes and retained stamp.
         * A new slot instead gets the exact live stamp and name just seen. */
        if ((managing == MANAGE_SAVE && to.project == view.stamp && same_named(&view)) ||
            (managing == MANAGE_RENAME && renamed && to.project == session.owner.project)) {
            if (slot_schedule(epoch, &view, &to, name))
                ++sb_manage_probe[3];
        }
    }
    managing = 0;
}

void sb_manage_cleared(uint32_t slot)
{
    uint32_t stamp = 0;
    if (slot >= 128 || sb_project_slot_state(slot, &stamp) != SB_SLOT_CLEARED)
        return;
    hold_request(slot, stamp);
    ++sb_manage_probe[4];
    if ((project_pool.view.cursor >> 8) == slot + 1u) {
        managing = 0;
        pattern_clip.clipboard = 0;
        sb_persist_close();
    }
}
