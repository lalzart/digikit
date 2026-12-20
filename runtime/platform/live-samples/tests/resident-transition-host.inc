/* Included by arena-project-host.c. Real capture, cancellation, pool
 * ownership, pin reset and DSP retirement. Drive the native pool callbacks
 * and the separate preview, export and storage completion boundaries. */
#include "../src/cf/preview.h"
#include "../src/cf/resident-transition.inc"

volatile uint32_t sb_transition_probe[8];
static unsigned callbacks, previewing, exporting, resets;
void lv_restore_settings(void)
{
    assert(!live_state.operation.capture.borrowed);
}
void sb_persist_close(void)
{
    sb_routes_clear();
}
int sb_persist_drained(void)
{
    return !callbacks;
}
void sb_persist_reset(void)
{
    assert(!sb_available() && !callbacks && !exporting && !previewing && !EX_Q[12]);
    ++resets;
}
void lv_preview_status(uint32_t *busy, int32_t *rc)
{
    *busy = previewing;
    *rc = 0;
}
void lv_export_status(uint32_t *busy, int32_t *rc, uint32_t *bytes)
{
    *busy = exporting;
    *rc = *bytes = 0;
}

static int transition_case(void)
{
    boot();
    vector[0] = vector[1] = (uintptr_t)stock;
    assert(arm(NONE) > 0);
    uint16_t frame[1025] = {0};
    uint32_t packet[6] = {0};
    uint32_t token = sb.token, epoch = live_state.epoch, floor = ex_floor;
    assert(sb_frame(0x802u, frame, packet) == (SB_RUN | token));
    transition_begin();
    assert(!transition_ready() && !sb_available());
    assert(sb_frame(0x802u, frame, packet) == (SB_DROP | token));

    transition_cleared();
    assert(!transition_ready() && ex_floor == floor);
    uint32_t ack[5] = {token, epoch + 1, 4, 0, 0};
    sb_receive(ack);
    sb_tick(0, 0);
    assert(!transition_ready() && sb_active());
    callbacks = exporting = previewing = 1;
    ack[1] = epoch;
    sb_receive(ack);
    sb_tick(0, 0);
    assert(!sb_active() && !transition_ready());
    callbacks = 0;
    assert(!transition_ready());
    previewing = 0;
    assert(!transition_ready());
    exporting = 0;
    assert(transition_ready());
    transition_finish();
    assert(retire_index && !resets && !sb_available() && ex_floor == floor);
    assert(retirement[1] == epoch && retirement[2] == token && retirement[5] == EX_CLOSE);

    /* Native LOAD can be requested again before the tail has finished. */
    transition_begin();
    drain_reply(retirement);
    assert(!transition_ready() && !sb_available() && ex_floor == floor);
    transition_cleared();
    assert(transition_ready());
    transition_finish();
    assert(sb_available() && resets == 1 && live_state.phase == LV_IDLE);
    assert(ex_floor == EX_BYTES && live_state.epoch == epoch + 2 && !EX_Q[12]);
    assert(!live_state.snapshots_issued && !routes.ready && !routes.closed);

    /* The next project may reuse the same address. A delayed capture
     * reply from the earlier epoch cannot publish it. */
    assert(arm(NONE) > 0 && sb.token > token && ex_floor == floor);
    ack[2] = 3;
    ack[3] = 6000;
    sb_receive(ack);
    sb_tick(0, 0);
    assert(sb_active() && !live_state.live[0] && !live_state.publications);
    return 0;
}
