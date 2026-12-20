/* Public service boundary. Recorder and readback ownership stay in the adapter;
 * clients see references, immutable identities and asynchronous status only. */
#include <dk/platform/live_samples.h>
#include "live.h"
#include "dkrt.h"
#include "preview.h"
#include "persistence.h"
#include "pin.h"
#include "main-capture.h"

#if SB_PROJECT_RESIDENCY
#include "../../../input/src/cf/key_subscribers.h"
#include "dk_fw_view.h"
#include "dk_fw_input.h"
#include <dk_ui_core.h>
#include "project-guard.h"

static struct sb_guard guard;

static const char *top_name(ViewStackController *controller)
{
    if (!controller)
        return 0;
    const ViewStackNode *list = (const ViewStackNode *)&controller->sentinel;
    const ViewStackNode *node = (const ViewStackNode *)(uintptr_t)list->prev;
    if (!node || node == list || !node->view)
        return 0;
    const View *view = (const View *)(uintptr_t)node->view;
    return (const char *)(uintptr_t)view->name;
}

static uint32_t guard_project(void *controller, const void *event)
{
    const uint32_t *ev = event;
    uint32_t key = ev[3];
    if (!sb_guard_bit(key))
        return 0;
    uint32_t phase = sb_persist_unlinked();
    if (!phase && !guard.held)
        return 0;
    unsigned func = (phase == DK_LIVE_SAVE_FAILED || phase == DK_LIVE_SAVE_RETRYABLE) &&
                    dk_fw_input_key_down(DK_TOOL_FUNCTION);
    unsigned action = sb_guard_event(&guard, phase ? top_name(controller) : 0, key, ev[4], func, phase);
    /* A toast only draws on the main screen. This native notice sits
     * above the list. Both answers just dismiss it, even if the writer
     * finishes while it is open. A failed dialog allocation still vetoes
     * the selection. */
    if (action == SB_WAIT)
        dk_ui_confirm(dk_ui_core_handle(), "SAVING TAKE", "TRY AGAIN WHEN SAVED", 0, 0);
    else if (action == SB_UNSAVED)
        dk_ui_confirm(dk_ui_core_handle(), "TAKE NOT SAVED", "FUNC+YES TO LEAVE", 0, 0);
    return action != SB_PASS;
}
#endif

static dk_module_ctx *owner;
static int32_t owner_id = -1;
static uint32_t retired;

static void owner_gone(uint32_t id)
{
    if (owner_id != (int32_t)id)
        return;
    if (live_state.phase != LV_IDLE)
        lv_cancel();
    sb_cue_stop();
    sb_persist_close();
#if SB_PROJECT_RESIDENCY
    key_unsubscribe(guard_project);
#endif
    owner = 0;
    owner_id = -1;
    retired = 1; /* Buffers, readers and queued exports belong to this boot. */
}
static uint32_t session_token, created;

uint32_t lv_src_session(void)
{
    return owner && created == LV_BUFFERS;
}

static int valid(dk_live_samples *s)
{
    return owner && s == (dk_live_samples *)&session_token;
}

static int32_t row(uint32_t ref)
{
    if (ref & DK_LIVE_FROZEN) {
        uint32_t token = ref & ~DK_LIVE_FROZEN;
        for (uint32_t i = 0; i < live_state.snapshots_issued && i < LV_SNAPSHOTS; ++i) {
            uint32_t generation = live_state.snapshots[i].generation;
            if (generation && generation <= LV_GENERATIONS) {
                const struct lv_take *t = &live_state.takes[generation - 1u];
                if (t->token == token && t->epoch == live_state.epoch && t->state == LV_READY &&
                    (t->slot || sb_persist_visible(i, token)))
                    return (int32_t)(LV_BUFFERS + i);
            }
        }
        return DK_LIVE_E_STALE;
    }
    return ref && ref <= created ? (int32_t)(ref - 1u) : DK_LIVE_E_ARGUMENT;
}

int32_t dk_live_v1_open(dk_module_ctx *ctx, dk_live_samples **out)
{
    if (!ctx || !out)
        return DK_LIVE_E_ARGUMENT;
    if (retired || (owner && owner != ctx))
        return DK_LIVE_E_RECORDER_IN_USE;
    int32_t result = lv_attach_pool();
    if (result < 0)
        return result;
    int32_t id = dkrt_ctx_owner((uintptr_t)ctx);
    if (id < 0)
        return id;
    result = dkrt_unload_observer_add((uintptr_t)owner_gone);
    if (result < 0)
        return result;
#if SB_PROJECT_RESIDENCY
    result = key_subscribe(guard_project);
    if (result < 0 && result != KEYS_DUPLICATE) {
        dkrt_unload_observer_remove((uintptr_t)owner_gone);
        return DK_LIVE_E_RECORDER_IN_USE;
    }
#endif
    lv_init();
    owner_id = id;
    owner = ctx;
    *out = (dk_live_samples *)&session_token;
    return 0;
}

int32_t dk_live_v1_capabilities(dk_live_samples *s, void *out, uint32_t size)
{
    if (!valid(s))
        return DK_LIVE_E_CONTEXT;
    if (!out || size != sizeof(dk_live_capabilities_info))
        return DK_LIVE_E_ARGUMENT;
    dk_live_capabilities_info *v = out;
    v->revision = DK_LIVE_API_REVISION;
    v->features = DK_LIVE_CAP_RECORD | DK_LIVE_CAP_FREEZE | DK_LIVE_CAP_ASSIGN |
                  DK_LIVE_CAP_STEP | DK_LIVE_CAP_LONG_STEP | DK_LIVE_CAP_CLEAN |
                  DK_LIVE_CAP_TRACK_INPUT | DK_LIVE_CAP_KEY | DK_LIVE_CAP_EXT_INPUT;
    v->live_capacity = LV_BUFFERS;
    v->snapshot_capacity = LV_SNAPSHOTS;
    v->admission_capacity = LV_GENERATIONS;
    v->max_frames = LV_MAX_FRAMES;
    v->source_count = DK_LIVE_SOURCE_EXT + 1;
    v->channel_count = 4;
    v->length_count = 8;
    v->reserved[0] = v->reserved[1] = v->reserved[2] = 0;
    return 0;
}

int32_t dk_live_v1_create(dk_live_samples *s)
{
    if (!valid(s))
        return DK_LIVE_E_CONTEXT;
    if (created == LV_BUFFERS)
        return DK_LIVE_E_RESERVED;
    return (int32_t)++created;
}

int32_t dk_live_v1_record(dk_live_samples *s, uint32_t ref, const void *config, uint32_t size)
{
    if (!valid(s))
        return DK_LIVE_E_CONTEXT;
    int32_t r = row(ref);
    if (config && size == sizeof(dk_live_key_press)) {
        const dk_live_key_press *key = config;
        struct lv_operation *op = &live_state.operation;
        if (r < 0 || r >= (int32_t)LV_BUFFERS || live_state.phase != LV_ARMED ||
            op->kind != LV_CAPTURE || op->cancel || op->target != (uint32_t)r ||
            key->operation != op->id || key->epoch != op->epoch || op->epoch != live_state.epoch ||
            op->capture.settings.start != DK_LIVE_START_KEY || op->capture.key_pressed)
            return DK_LIVE_E_STALE;
        op->capture.key_pressed = 1;
        return DK_LIVE_OK;
    }
    if (r < 0 || r >= (int32_t)LV_BUFFERS || !config ||
        (size != sizeof(dk_live_config) && size != sizeof(dk_live_step_config)))
        return DK_LIVE_E_ARGUMENT;
    if (live_state.phase != LV_IDLE)
        return DK_LIVE_E_RECORDING;
    const dk_live_config *c = config;
    if (c->source > DK_LIVE_SOURCE_EXT || c->channel > 3 || c->length > 7 || c->monitor > 1)
        return DK_LIVE_E_ARGUMENT;
    uint32_t step = 0;
    if (size == sizeof(dk_live_step_config)) {
        step = ((const dk_live_step_config *)config)->step;
        if (c->start != DK_LIVE_START_STEP || step < 1 || step > DK_LIVE_MAX_STEPS)
            return DK_LIVE_E_ARGUMENT;
    } else if (c->start > DK_LIVE_START_NOW && c->start != DK_LIVE_START_KEY)
        return DK_LIVE_E_ARGUMENT;
    const struct lv_settings settings = {c->source, c->channel, c->length, c->monitor, c->start};
    sb_cue_stop();
    return lv_record((uint32_t)r, &settings, step);
}

int32_t dk_live_v1_finish(dk_live_samples *s)
{
    if (!valid(s))
        return DK_LIVE_E_CONTEXT;
    if (live_state.phase != LV_RECORDING)
        return DK_LIVE_E_CONTEXT;
    return lv_finish();
}
int32_t dk_live_v1_cancel(dk_live_samples *s)
{
    return valid(s) ? lv_cancel() : DK_LIVE_E_CONTEXT;
}
int32_t dk_live_v1_freeze(dk_live_samples *s, uint32_t ref)
{
    if (!valid(s))
        return DK_LIVE_E_CONTEXT;
    int32_t r = row(ref);
    sb_cue_stop();
    return r < 0 || r >= (int32_t)LV_BUFFERS ? DK_LIVE_E_ARGUMENT : lv_freeze((uint32_t)r);
}
/* One idle tick can retire at most one row. An old clipboard reference
 * never resolves to a new take occupying the same row. */
static int32_t reclaim(uint32_t ref)
{
    uint32_t keep = ref & ~DK_LIVE_FROZEN;
    if (ref && (!(ref & DK_LIVE_FROZEN) || !keep || keep >= 0xffffu))
        return DK_LIVE_E_ARGUMENT;
    for (uint32_t i = 0; i < live_state.snapshots_issued && i < LV_SNAPSHOTS; ++i) {
        uint32_t gen = live_state.snapshots[i].generation;
        if (!gen || gen > LV_GENERATIONS)
            continue;
        const struct lv_take *a = &live_state.takes[gen - 1u];
        if (a->slot || !a->token || a->token == keep || a->state != LV_READY ||
            a->epoch != live_state.epoch)
            continue;
        int32_t rc = sb_pin_release(i, a->token, 1);
        if (rc != DK_LIVE_E_RESERVED && rc != DK_LIVE_E_STALE)
            return rc;
    }
    return DK_LIVE_OK;
}

int32_t dk_live_v1_assign(dk_live_samples *s, uint32_t ref, uint32_t track)
{
    if (!valid(s))
        return DK_LIVE_E_CONTEXT;
    if (track == DK_LIVE_RETRY_SAVE)
        return ref ? DK_LIVE_E_ARGUMENT : sb_persist_retry();
    if (track == DK_LIVE_RECLAIM_RAM)
        return reclaim(ref);
    int32_t r = row(ref);
    if (r < 0)
        return r;
    if (track == DK_LIVE_RELEASE_RAM)
        return r < (int32_t)LV_BUFFERS ? DK_LIVE_E_ARGUMENT :
            sb_pin_release((uint32_t)r - LV_BUFFERS, ref & ~DK_LIVE_FROZEN, 0);
    uint32_t keep = track & DK_LIVE_KEEP_TRACK;
    track &= ~DK_LIVE_KEEP_TRACK;
    if (keep && r < (int32_t)LV_BUFFERS)
        return DK_LIVE_E_FREEZE_REQUIRED;
#if SB_PROJECT_RESIDENCY
    return lv_assign((uint32_t)r, track | keep);
#else
    int32_t rc = lv_assign((uint32_t)r, track);
    return rc || !keep ? rc : sb_persist_placed((uint32_t)r, track);
#endif
}
/* A mutable reference cannot authorize a private export. Only an exact
 * epoch and take token can select the immutable pinned reader. */
static int private_row(int32_t r)
{
    if (r < 0 || r >= (int32_t)(LV_BUFFERS + LV_SNAPSHOTS))
        return 0;
    uint32_t n = (uint32_t)r;
    uint32_t g = n < LV_BUFFERS ? live_state.live[n]
                               : live_state.snapshots[n - LV_BUFFERS].generation;
    return g > LV_GENERATIONS || (g && !live_state.takes[g - 1u].slot);
}
int32_t dk_live_v1_export(dk_live_samples *s, uint32_t ref, const char *path)
{
    if (!valid(s))
        return DK_LIVE_E_CONTEXT;
    int32_t r = row(ref);
    if (private_row(r)) return DK_LIVE_E_FORMAT;
    return r < 0 ? r : lv_export_begin((uint32_t)r, path);
}
int32_t dk_live_v1_export_take(dk_live_samples *s, uint32_t token, uint32_t epoch, const char *path)
{
    if (!valid(s))
        return DK_LIVE_E_CONTEXT;
    if (!token || epoch != live_state.epoch)
        return DK_LIVE_E_STALE;
    for (uint32_t i = 0; i < LV_GENERATIONS; ++i) {
        const struct lv_take *take = &live_state.takes[i];
        if (take->token != token || take->epoch != epoch || take->state != LV_READY)
            continue;
        if (take->slot)
            return lv_export_take(i, token, epoch, take->origin, path);
        int32_t frozen = row(DK_LIVE_FROZEN | token);
        if (frozen < (int32_t)LV_BUFFERS)
            return DK_LIVE_E_FORMAT;
        return lv_export_take(i, token, epoch, (uint32_t)frozen, path);
    }
    return DK_LIVE_E_STALE;
}

int32_t dk_live_v1_context(dk_live_samples *s, void *out, uint32_t size)
{
    if (!valid(s))
        return DK_LIVE_E_CONTEXT;
    if (out && size == sizeof(dk_live_record_state)) {
        ((dk_live_record_state *)out)->waiting = lv_record_wait();
        return 0;
    }
    if (!out || (size != sizeof(dk_live_context_info) && size != sizeof(dk_live_pattern_context) &&
                 size != sizeof(dk_live_track_context) && size != sizeof(dk_live_kit_context) &&
                 size != sizeof(dk_live_save_context) && size != sizeof(dk_live_session_context) &&
                 size != sizeof(dk_live_meter) && size != sizeof(dk_live_destinations)))
        return DK_LIVE_E_ARGUMENT;
    lv_context(out);
    if (size >= sizeof(dk_live_pattern_context))
        ((dk_live_pattern_context *)out)->pattern_steps = lv_pattern_steps();
    if (size == sizeof(dk_live_meter)) {
        sb_capture_meter(out);
    } else if (size == sizeof(dk_live_save_context) || size == sizeof(dk_live_session_context)) {
        dk_live_save_context *info = out;
        sb_persist_open(info);
        if (size == sizeof(dk_live_session_context))
            ((dk_live_session_context *)out)->revision = sb_persist_revision();
        info->track.selected_binding = sb_track_binding(info->track.pattern.context.selected_track);
    } else if (size == sizeof(dk_live_track_context)) {
        dk_live_track_context *info = out;
        info->selected_binding = sb_track_binding(info->pattern.context.selected_track);
    } else if (size == sizeof(dk_live_kit_context) || size == sizeof(dk_live_destinations)) {
        dk_live_kit_context *kit = out;
        uint32_t selected = kit->track.pattern.context.selected_track;
        /* Keep the short per-track critical sections. Each lookup checks
         * the active kit, epoch, machine and native default. */
        for (uint32_t i = 0; i < 16; ++i)
            kit->bindings[i] = sb_track_binding(i);
        if (size == sizeof(dk_live_destinations))
            ((dk_live_destinations *)out)->supported = sb_destinations();
        if (kit->track.pattern.context.epoch != live_state.epoch)
            return DK_LIVE_E_STALE;
        kit->track.selected_binding = selected < 16 ? kit->bindings[selected] : 0;
    }
    return 0;
}

int32_t dk_live_v1_choice(dk_live_samples *s, uint32_t kind, uint32_t index, char *out,
                          uint32_t size)
{
    if (!valid(s))
        return DK_LIVE_E_CONTEXT;
    if (!out || !size ||
        (kind == DK_LIVE_CHOICE_SOURCE    ? index > DK_LIVE_SOURCE_EXT
         : kind == DK_LIVE_CHOICE_CHANNEL ? index >= 4
                                          : 1))
        return DK_LIVE_E_ARGUMENT;
    return lv_choice(kind, index, out, size);
}

int32_t dk_live_v1_reference(dk_live_samples *s, uint32_t kind, uint32_t index, void *out,
                             uint32_t size)
{
    if (!valid(s))
        return DK_LIVE_E_CONTEXT;
    if (!out || size != sizeof(dk_live_reference_info) || kind > 1 ||
        index >= (kind ? LV_SNAPSHOTS : created))
        return DK_LIVE_E_ARGUMENT;
    uint32_t generation = kind ? live_state.snapshots[index].generation : live_state.live[index];
    if (kind && !generation)
        return sb_pin_empty(index);
    if (generation > LV_GENERATIONS)
        return DK_LIVE_E_STALE;
    const struct lv_take *take = generation ? &live_state.takes[generation - 1u] : 0;
    if (take && lv_validate_take(take))
        return DK_LIVE_E_STALE;
    if (kind && !take->slot && !sb_persist_visible(index, take->token))
        return DK_LIVE_E_EMPTY;
    dk_live_reference_info *v = out;
    v->reference = kind ? DK_LIVE_FROZEN | take->token : index + 1u;
    v->origin = kind ? live_state.snapshots[index].origin : index;
    v->token = take ? take->token : 0;
    v->epoch = live_state.epoch;
    return 0;
}
int32_t dk_live_v1_export_cancel(dk_live_samples *s)
{
    return valid(s) ? lv_export_cancel() : DK_LIVE_E_CONTEXT;
}
int32_t dk_live_v1_preview(dk_live_samples *s, uint32_t ref)
{
    if (!valid(s))
        return DK_LIVE_E_CONTEXT;
    int32_t r = row(ref);
    if (private_row(r)) return sb_cue_begin((uint32_t)r);
    return r < 0 ? r : lv_preview_begin((uint32_t)r);
}
int32_t dk_live_v1_preview_stop(dk_live_samples *s)
{
    if (!valid(s))
        return DK_LIVE_E_CONTEXT;
    sb_cue_stop();
    lv_preview_stop();
    return 0;
}
int32_t dk_live_v1_status(dk_live_samples *s, void *out, uint32_t size)
{
    if (!valid(s))
        return DK_LIVE_E_CONTEXT;
    if (!out || size != sizeof(dk_live_status_info))
        return DK_LIVE_E_ARGUMENT;
#if !SB_PROJECT_RESIDENCY
    sb_persist_tick();
#endif
    dk_live_status_info *v = out;
    v->phase = live_state.phase;
    v->result = live_state.last;
    v->epoch = live_state.epoch;
    v->publications = live_state.publications;
    v->operation = live_state.operation.id;
    v->completed_ref = 0;
    const struct lv_operation *op = &live_state.operation;
    if (live_state.phase == LV_IDLE && live_state.last == DK_LIVE_DONE && op->complete &&
        op->epoch == live_state.epoch) {
        if (op->kind == LV_CAPTURE)
            v->completed_ref = op->target + 1u;
        else if (op->snapshot.index < live_state.snapshots_issued) {
            uint32_t generation = live_state.snapshots[op->snapshot.index].generation;
            if (generation)
                v->completed_ref = DK_LIVE_FROZEN | live_state.takes[generation - 1u].token;
        }
    }
    lv_export_status(&v->export_busy, &v->export_result, &v->export_bytes);
    lv_preview_status(&v->preview_busy, &v->preview_result);
    sb_cue_status(&v->preview_busy, &v->preview_result);
    v->admissions_left = 0;
    for (uint32_t i = 0; i < LV_GENERATIONS; ++i)
        v->admissions_left += live_state.takes[i].state == LV_UNUSED;
    return 0;
}
int32_t dk_live_v1_info(dk_live_samples *s, uint32_t ref, void *out, uint32_t size)
{
    if (!valid(s))
        return DK_LIVE_E_CONTEXT;
    int32_t r = row(ref);
    if (r < 0)
        return r;
    if (!out || size != sizeof(dk_live_take_info))
        return DK_LIVE_E_ARGUMENT;
    uint32_t generation = r < (int32_t)LV_BUFFERS ? live_state.live[r]
                                                  : live_state.snapshots[r - LV_BUFFERS].generation;
    if (!generation)
        return DK_LIVE_E_EMPTY;
    const struct lv_take *t = &live_state.takes[generation - 1u];
    if (lv_validate_take(t))
        return DK_LIVE_E_STALE;
    dk_live_take_info *v = out;
    v->token = t->token;
    v->epoch = t->epoch;
    v->frames = t->frames;
    v->channels = t->stereo ? 2 : 1;
    v->rate = 48000;
    v->bytes = t->bytes;
    v->hash = t->key[1];
    v->exported = t->exported;
    return 0;
}

void dklive_tick(void)
{
    if (owner || retired)
        live_tick();
#if SB_PROJECT_RESIDENCY
    /* Progress even with the panel closed. Status queries are observers,
     * not a second driver of the same queue. */
    if (sb_available()) {
        if (lv_src_session()) {
            sb_persist_auto();
            sb_persist_tick();
        } else {
            /* Native CLEAR can run before the recorder has a client.
             * Persist that receipt without opening a recording session. */
            sb_hold_tick();
        }
    }
#endif
}

int32_t dk_live_v1_src_aliases(dk_live_samples *s)
{
    if (!valid(s))
        return DK_LIVE_E_CONTEXT;
    if (created != LV_BUFFERS)
        return DK_LIVE_E_ARGUMENT;
    /* Phase 1 uses panel assignment. Keep the normal selector free of aliases. */
    return 0;
}
