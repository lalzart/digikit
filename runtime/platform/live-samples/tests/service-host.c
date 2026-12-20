/* Public service refusal and stale-reference tests. The native boundary
 * deliberately refuses commands; this is not a recording or audio oracle. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <dk/platform/live_samples.h>
#include "../src/cf/live.h"

uint32_t lv_record_wait(void) { return DK_LIVE_AVAILABLE; }
static void (*on_unload)(uint32_t);
static int32_t assign_result = DK_LIVE_E_LOAD;
static uint32_t placements, opens, releases, hidden;
uint32_t sb_persist_revision(void) { return 72; }
int sb_persist_visible(uint32_t pin, uint32_t token)
{
    return !hidden && pin < LV_SNAPSHOTS && token;
}
int32_t sb_pin_release(uint32_t i, uint32_t token, int automatic)
{
    assert(!i && token == 7);
    ++releases;
    return automatic ? DK_LIVE_OK : DK_LIVE_E_RESERVED;
}
int32_t sb_pin_empty(uint32_t i) { (void)i; return DK_LIVE_E_EMPTY; }
void sb_persist_tick(void) {}
static uint32_t retries;
int32_t sb_persist_retry(void) { ++retries; return 0; }
void sb_persist_close(void) {}
void sb_persist_open(dk_live_save_context *out)
{
    ++opens;
    out->phase = DK_LIVE_SAVE_READY;
}
int32_t sb_persist_placed(uint32_t row, uint32_t track)
{
    assert(row == LV_BUFFERS && track == 15);
    ++placements;
    return 0;
}
int32_t dkrt_ctx_owner(uintptr_t ctx) { return (int32_t)ctx; }
int32_t dkrt_unload_observer_add(uintptr_t cb) { on_unload = (void (*)(uint32_t))cb; return 0; }

static unsigned commands, audition_row;
int32_t sb_cue_begin(uint32_t row) { audition_row = row+1; return 0; }
void sb_cue_stop(void) { audition_row = 0; }
void sb_cue_status(uint32_t *busy, int32_t *result) {
    (void)result;
    if (audition_row) *busy = 1;
}
static uint32_t recorded_step;
static int stale_backing;
static int32_t attach_result;
static uint32_t export_generation, export_token, export_origin;
uint32_t lv_src_session(void);
static uint32_t selector_enables;
static uint32_t selected = 4, bindings[16] = {[0] = 1, [4] = 9, [8] = 1, [15] = 12};
static int change_project;
uint32_t sb_destinations(void) { return 0x807fu; }
void sb_capture_meter(dk_live_meter *out)
{
    out->operation = 42;
    out->total = 6000;
    out->recorded = 3000;
    out->remaining_steps = 0;
}
uint32_t sb_track_binding(uint32_t track)
{
    assert(track < 16);
    if (change_project && track == 7)
        lv_invalidate();
    return bindings[track];
}
uint32_t lv_pattern_steps(void) { return 37; }
void lv_context(dk_live_context_info *out)
{
    *out = (dk_live_context_info){live_state.epoch, selected, 120000, 1, 1};
}
int32_t lv_choice(uint32_t kind, uint32_t index, char *out, uint32_t size)
{
    (void)kind;
    (void)index;
    if (size < 5)
        return DK_LIVE_E_ARGUMENT;
    memcpy(out, "TEST", 5);
    return 0;
}
int32_t lv_export_take(uint32_t generation, uint32_t token, uint32_t epoch, uint32_t origin,
                       const char *path)
{
    (void)origin;
    (void)path;
    assert(epoch == live_state.epoch);
    export_origin = origin;
    export_generation = generation;
    export_token = token;
    ++commands;
    return 23;
}
int32_t lv_attach_pool(void)
{
    return attach_result;
}
int32_t lv_record(uint32_t target, const struct lv_settings *settings, uint32_t step)
{
    recorded_step = step;
    if (settings->start != DK_LIVE_START_STEP)
        assert(!step);
    assert(target == 0 && settings->length == 4);
    assert(settings->source == 16 || settings->source == DK_LIVE_SOURCE_EXT);
    ++commands;
    return DK_LIVE_E_LOAD;
}
int32_t lv_finish(void)
{
    ++commands;
    return DK_LIVE_E_LOAD;
}
int32_t lv_cancel(void)
{
    ++commands;
    return DK_LIVE_E_LOAD;
}
int32_t lv_freeze(uint32_t target)
{
    (void)target;
    ++commands;
    return DK_LIVE_E_LOAD;
}
int32_t lv_assign(uint32_t row, uint32_t track)
{
    (void)row;
    assert(track < 16);
    ++commands;
    return assign_result;
}
int32_t lv_validate_take(const struct lv_take *take)
{
    return stale_backing || take->state != LV_READY || take->epoch != live_state.epoch
               ? DK_LIVE_E_STALE
               : 0;
}
int32_t lv_export_begin(uint32_t row, const char *path)
{
    (void)row;
    (void)path;
    ++commands;
    return DK_LIVE_E_LOAD;
}
int32_t lv_export_cancel(void)
{
    ++commands;
    return 0;
}
int32_t lv_preview_begin(uint32_t row)
{
    (void)row;
    ++commands;
    return DK_LIVE_E_LOAD;
}
void lv_preview_stop(void)
{
    ++commands;
}
void lv_export_status(uint32_t *busy, int32_t *result, uint32_t *bytes)
{
    *busy = 0;
    *result = 0;
    *bytes = 0;
}
void lv_preview_status(uint32_t *busy, int32_t *result)
{
    *busy = 0;
    *result = 0;
}
void live_tick(void)
{
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    dk_live_samples *service = 0;
    dk_module_ctx *ctx = (dk_module_ctx *)(uintptr_t)16;
    if (!strcmp(argv[1], "attachment-failure")) {
        attach_result = DK_LIVE_E_DRAINING;
        assert(dk_live_v1_open(ctx, &service) == DK_LIVE_E_DRAINING && !service);
        attach_result = 0;
        ctx = (dk_module_ctx *)(uintptr_t)64; // failed open did not take ownership
    }
    assert(dk_live_v1_open(ctx, &service) == 0 && service);
    assert(dk_live_v1_create(service) == 1);
    if (!strcmp(argv[1], "owner-unload")) {
        assert(on_unload);
        on_unload((uint32_t)(uintptr_t)ctx);
        assert(dk_live_v1_create(service) == DK_LIVE_E_CONTEXT);
        assert(dk_live_v1_open(ctx, &service) == DK_LIVE_E_RECORDER_IN_USE);
    } else if (!strcmp(argv[1], "ownership")) {
        dk_live_samples *unchanged = (dk_live_samples *)(uintptr_t)32;
        assert(dk_live_v1_open((dk_module_ctx *)(uintptr_t)64, &unchanged) ==
               DK_LIVE_E_RECORDER_IN_USE);
        assert(unchanged == (dk_live_samples *)(uintptr_t)32);
        assert(dk_live_v1_create(unchanged) == DK_LIVE_E_CONTEXT);
        assert(dk_live_v1_open(0, &unchanged) == DK_LIVE_E_ARGUMENT);
        assert(!commands);
    } else if (!strcmp(argv[1], "selector-ownership")) {
        assert(dk_live_v1_src_aliases((dk_live_samples *)(uintptr_t)32) == DK_LIVE_E_CONTEXT);
        assert(!selector_enables);
        for (uint32_t next = 2; next <= 4; ++next) {
            assert(dk_live_v1_src_aliases(service) == DK_LIVE_E_ARGUMENT);
            assert(!selector_enables && !lv_src_session());
            assert(dk_live_v1_create(service) == (int32_t)next);
        }
        assert(dk_live_v1_src_aliases(service) == 0);
        assert(lv_src_session());
        /* Phase 1 accepts the panel handshake without reserving A-bank rows. */
        assert(!selector_enables);
        assert(dk_live_v1_src_aliases(service) == 0);
        assert(!selector_enables);
    } else if (!strcmp(argv[1], "invalid-capture")) {
        dk_live_config config = {.source = 16, .length = 4};
        assert(dk_live_v1_record(service, 0, &config, sizeof config) == DK_LIVE_E_ARGUMENT);
        assert(dk_live_v1_record(service, 2, &config, sizeof config) == DK_LIVE_E_ARGUMENT);
        assert(dk_live_v1_record(service, 1, &config, sizeof config - 4) == DK_LIVE_E_ARGUMENT);
        config.channel = 4;
        assert(dk_live_v1_record(service, 1, &config, sizeof config) == DK_LIVE_E_ARGUMENT);
        assert(!commands);
        config.channel = 0;
        live_state.phase = LV_DRAINING;
        assert(dk_live_v1_record(service, 1, &config, sizeof config) == DK_LIVE_E_RECORDING);
        assert(!commands);
        live_state.phase = LV_IDLE;
        assert(dk_live_v1_record(service, 1, &config, sizeof config) == DK_LIVE_E_LOAD);
        assert(commands == 1); /* provider failure is preserved */
        config.source = DK_LIVE_SOURCE_EXT;
        assert(dk_live_v1_record(service, 1, &config, sizeof config) == DK_LIVE_E_LOAD);
        config.source++;
        assert(dk_live_v1_record(service, 1, &config, sizeof config) == DK_LIVE_E_ARGUMENT);
        assert(commands == 2);
    } else if (!strcmp(argv[1], "duration-bounds")) {
        /* 128 sixteenth notes are eight bars: exactly 30 s at 64 BPM,
         * too long at 60. Check the real admission gate, not a UI estimate. */
        struct lv_settings config = {.source = 18, .length = 7};
        live_state.takes[0] = (struct lv_take){
            .state = LV_READY, .token = 99, .epoch = live_state.epoch, .frames = 12000};
        live_state.live[0] = 1;
        struct lv_state before = live_state;
        assert(lv_prepare(0, &config, 60 * 120, 0) == DK_LIVE_E_TOO_LONG);
        assert(!memcmp(&before, &live_state, sizeof before));
        assert(lv_prepare(0, &config, 64 * 120, 0) > 0);
        assert(live_state.operation.capture.frames == 1440000);
        assert(live_state.live[0] == 1);
        assert(!memcmp(&before.takes[0], &live_state.takes[0], sizeof before.takes[0]));
        for (uint32_t length = 0; length <= 7; ++length) {
            for (uint32_t bpm = 30; bpm <= 300; ++bpm) {
                uint32_t expected = ((1u << length) * 720000u + bpm - 1u) / bpm;
                int32_t actual = lv_duration(length, bpm * 120);
                assert(actual == (expected > 1440000 ? DK_LIVE_E_TOO_LONG : (int32_t)expected));
            }
        }
        assert(lv_duration(8, 14400) == DK_LIVE_E_ARGUMENT);
        assert(lv_duration(7, 3599) == DK_LIVE_E_ARGUMENT);
        assert(lv_duration(7, 36001) == DK_LIVE_E_ARGUMENT);
    } else if (!strcmp(argv[1], "capture-trig-length")) {
        static const unsigned stock_indices[] = {14, 30, 46, 62, 78, 94, 110, 126};
        for (uint32_t i = 0; i < 8; ++i) {
            struct lv_capture_request capture = {.settings.length = i, .tempo = 137 * 120 + 7};
            capture.frames = lv_duration(i, capture.tempo);
            assert(lv_capture_trig_length(&capture, capture.frames) == stock_indices[i] << 8);
        }
        struct lv_capture_request capture = {.settings.length = 7, .tempo = 120 * 120};
        capture.frames = lv_duration(7, capture.tempo);
        /* At 120 BPM the smallest stock gate is 750 frames; a step is 6000. */
        assert(lv_capture_trig_length(&capture, 141) == 0);
        assert(lv_capture_trig_length(&capture, 750) == 0);
        assert(lv_capture_trig_length(&capture, 751) == 1 << 8);
        assert(lv_capture_trig_length(&capture, 6000) == 14 << 8);
        assert(lv_capture_trig_length(&capture, 6001) == 15 << 8);
        assert(lv_capture_trig_length(&capture, 12001) == 31 << 8);
        assert(lv_capture_trig_length(&capture, 48001) == 63 << 8);
        assert(lv_capture_trig_length(&capture, 767999) == 126 << 8);
        /* One captured frame beyond the rounded endpoint needs the next gate. */
        capture.tempo = 137 * 120 + 7;
        capture.frames = lv_duration(7, capture.tempo);
        uint32_t quarter = lv_duration(2, capture.tempo);
        assert(lv_capture_trig_length(&capture, quarter) == 46 << 8);
        assert(lv_capture_trig_length(&capture, quarter + 1u) == 47 << 8);
    } else if (!strcmp(argv[1], "admission-atomicity")) {
        const struct lv_settings config = {.source = 18, .length = 4};
        for (uint32_t i = 0; i < LV_GENERATIONS; ++i)
            live_state.takes[i] = (struct lv_take){
                .state = LV_READY, .token = i + 1, .epoch = live_state.epoch, .frames = 12000};
        live_state.live[0] = 16;
        struct lv_state before = live_state;
        assert(lv_prepare(0, &config, 14400, 0) == DK_LIVE_E_IDENTITIES);
        assert(!memcmp(&before, &live_state, sizeof before));
        live_state.takes[0].state = LV_UNUSED;
        live_state.next_generation = 0xffffu;
        before = live_state;
        assert(lv_prepare(0, &config, 14400, 0) == DK_LIVE_E_IDENTITIES);
        assert(!memcmp(&before, &live_state, sizeof before));
    } else if (!strcmp(argv[1], "step-request")) {
        dk_live_step_config cue = {{16, 0, 4, 0, DK_LIVE_START_STEP}, 13};
        assert(dk_live_v1_record(service, 1, &cue, sizeof cue.record) == DK_LIVE_E_ARGUMENT);
        cue.step = 0;
        assert(dk_live_v1_record(service, 1, &cue, sizeof cue) == DK_LIVE_E_ARGUMENT);
        cue.step = DK_LIVE_MAX_STEPS + 1;
        assert(dk_live_v1_record(service, 1, &cue, sizeof cue) == DK_LIVE_E_ARGUMENT);
        cue.step = 13;
        cue.record.start = DK_LIVE_START_BAR;
        assert(dk_live_v1_record(service, 1, &cue, sizeof cue) == DK_LIVE_E_ARGUMENT);
        cue.record.start = DK_LIVE_START_STEP;
        assert(!commands);
        assert(dk_live_v1_record(service, 1, &cue, sizeof cue) == DK_LIVE_E_LOAD);
        assert(commands == 1 && recorded_step == 13);
        cue.step = 128;
        assert(dk_live_v1_record(service, 1, &cue, sizeof cue) == DK_LIVE_E_LOAD);
        assert(commands == 2 && recorded_step == 128);
        struct lv_settings key = {.source = 16, .channel = 3, .length = 4, .start = DK_LIVE_START_KEY};
        int32_t id = lv_prepare(0, &key, 14400, 0);
        assert(id > 0 && live_state.phase == LV_ARMED);
        dk_live_key_press hit = {(uint32_t)id, live_state.epoch + 1};
        assert(dk_live_v1_record(service, 1, &hit, sizeof hit) == DK_LIVE_E_STALE);
        hit.epoch--;
        hit.operation++;
        assert(dk_live_v1_record(service, 1, &hit, sizeof hit) == DK_LIVE_E_STALE);
        hit.operation--;
        assert(dk_live_v1_record(service, 2, &hit, sizeof hit) == DK_LIVE_E_STALE);
        live_state.operation.cancel = 1;
        assert(dk_live_v1_record(service, 1, &hit, sizeof hit) == DK_LIVE_E_STALE);
        live_state.operation.cancel = 0;
        assert(!live_state.operation.capture.key_pressed);
        assert(dk_live_v1_record(service, 1, &hit, sizeof hit) == DK_LIVE_OK);
        assert(live_state.operation.capture.key_pressed);
        assert(dk_live_v1_record(service, 1, &hit, sizeof hit) == DK_LIVE_E_STALE);
    } else if (!strcmp(argv[1], "step-clock")) {
        struct lv_settings config = {.length = 2, .start = DK_LIVE_START_STEP};
        assert(lv_prepare(0, &config, 14400, 0) == DK_LIVE_E_STEP_STOPPED);
        assert(live_state.next_generation == 1);
        assert(lv_prepare(0, &config, 14400, 1) > 0 && live_state.phase == LV_ARMED);
        struct lv_operation *op = &live_state.operation;
        struct lv_clock_sample edge = {.valid=1, .epoch=4, .serial=0xfffffffau, .step=13, .length=16};
        op->capture.clock_epoch = edge.epoch;
        lv_arm_step(&op->cue, 13, &edge);
        assert(op->cue.distance == 16 && lv_step_due(op, &edge) == 0);
        edge.serial += 16;
        edge.age = 96;
        assert(lv_step_due(op, &edge) == 1);
        ++edge.age;
        assert(lv_step_due(op, &edge) == DK_LIVE_E_STEP_MISSED);
        edge.age = 0;
        ++edge.serial;
        assert(lv_step_due(op, &edge) == DK_LIVE_E_STEP_MISSED);
        ++edge.epoch;
        assert(lv_step_due(op, &edge) == DK_LIVE_E_CLOCK);
        edge.step = 15;
        lv_arm_step(&op->cue, 16, &edge);
        assert(op->cue.distance == 1);
        edge.epoch = op->capture.clock_epoch;
        for (uint32_t length = 1; length <= DK_LIVE_MAX_STEPS; ++length) {
            edge.length = length;
            for (uint32_t arm = 1; arm <= length; ++arm) {
                for (uint32_t target = 1; target <= length; ++target) {
                    edge.step = arm;
                    edge.serial = 0xfffffffau;
                    lv_arm_step(&op->cue, target, &edge);
                    uint32_t distance = 1 + (target + length - arm - 1) % length;
                    assert(op->cue.distance == distance && lv_step_due(op, &edge) == 0);
                    edge.serial += distance;
                    edge.step = target;
                    assert(lv_step_due(op, &edge) == 1);
                }
            }
        }
    } else if (!strcmp(argv[1], "busy-admission")) {
        const struct lv_settings config = {.source = 18, .length = 4};
        assert(lv_prepare(2, &config, 14400, 1) > 0);
        assert(live_state.phase == LV_ARMED);
        struct lv_state before = live_state;
        assert(lv_prepare(0, &config, 14400, 0) == DK_LIVE_E_RECORDING);
        assert(!memcmp(&before, &live_state, sizeof before));
        lv_invalidate();
        before = live_state;
        assert(lv_prepare(0, &config, 14400, 0) == DK_LIVE_E_DRAINING);
        assert(!memcmp(&before, &live_state, sizeof before));
    } else if (!strcmp(argv[1], "stale-frozen")) {
        struct lv_take *take = &live_state.takes[0];
        take->state = LV_READY;
        take->epoch = live_state.epoch;
        take->token = 7;
        take->frames = 48000;
        take->bytes = 192080;
        take->stereo = 1;
        live_state.live[0] = 1;
        live_state.snapshots[0].generation = 1;
        live_state.snapshots_issued = 1;
        dk_live_take_info info;
        memset(&info, 0xa5, sizeof info);
        dk_live_take_info before = info;
        stale_backing = 1;
        assert(dk_live_v1_info(service, DK_LIVE_FROZEN | 7, &info, sizeof info) == DK_LIVE_E_STALE);
        assert(!memcmp(&before, &info, sizeof info));
        stale_backing = 0;
        assert(dk_live_v1_info(service, DK_LIVE_FROZEN | 7, &info, sizeof info) == 0);
        assert(info.token == 7 && info.frames == 48000);
        lv_invalidate();
        assert(dk_live_v1_export(service, DK_LIVE_FROZEN | 7, "Sketchbook/old") == DK_LIVE_E_STALE);
        assert(!commands);
        take->epoch = live_state.epoch;
        take->token = 8;
        live_state.snapshots[0].generation = 1;
        live_state.snapshots_issued = 1;
        assert(dk_live_v1_info(service, DK_LIVE_FROZEN | 7, &info, sizeof info) == DK_LIVE_E_STALE);
        assert(dk_live_v1_info(service, DK_LIVE_FROZEN | 8, &info, sizeof info) == 0);
    } else if (!strcmp(argv[1], "drain-retention")) {
        const struct lv_settings config = {.source = 18, .length = 4};
        assert(lv_prepare(0, &config, 14400, 0) > 0);
        live_state.operation.job = 1;
        live_state.takes[0].lease.token = 27;
        lv_invalidate();
        lv_release_session();
        assert(live_state.takes[0].lease.token == 27 && live_state.phase == LV_DRAINING);
        live_state.operation.job = 0;
        live_state.operation.running = 1;
        lv_release_session();
        assert(live_state.takes[0].lease.token == 27);
        assert(!commands);
    } else if (!strcmp(argv[1], "attachment-failure")) {
        assert(service && !commands);
    } else if (!strcmp(argv[1], "capabilities")) {
        dk_live_capabilities_info caps;
        memset(&caps, 0xa5, sizeof caps);
        dk_live_capabilities_info before = caps;
        assert(dk_live_v1_capabilities(service, &caps, sizeof caps - 4) == DK_LIVE_E_ARGUMENT);
        assert(!memcmp(&before, &caps, sizeof caps));
        assert(dk_live_v1_capabilities(service, &caps, sizeof caps) == 0);
        assert(!(caps.features & (DK_LIVE_CAP_EXPORT | DK_LIVE_CAP_PREVIEW)));
        assert(caps.features & DK_LIVE_CAP_CLEAN);
        assert((caps.features & DK_LIVE_CAP_EXT_INPUT) && caps.source_count == DK_LIVE_SOURCE_EXT + 1);
        char label[8];
        assert(!dk_live_v1_choice(service, DK_LIVE_CHOICE_SOURCE, DK_LIVE_SOURCE_EXT, label, sizeof label));
        assert(dk_live_v1_choice(service, DK_LIVE_CHOICE_SOURCE, caps.source_count, label, sizeof label) ==
               DK_LIVE_E_ARGUMENT);
        assert(caps.features & DK_LIVE_CAP_STEP);
        assert(caps.features & DK_LIVE_CAP_LONG_STEP);
        assert(caps.revision == DK_LIVE_API_REVISION && caps.live_capacity > 0);
        for (uint32_t i = 1; i < caps.live_capacity; ++i)
            assert(dk_live_v1_create(service) == (int32_t)i + 1);
        assert(dk_live_v1_create(service) == DK_LIVE_E_RESERVED);
        assert(!commands);
    } else if (!strcmp(argv[1], "completed-reference")) {
        struct lv_take *take = &live_state.takes[0];
        take->state = LV_READY;
        take->token = 7;
        take->epoch = live_state.epoch;
        live_state.snapshots[0].generation = 1;
        live_state.snapshots_issued = 1;
        struct lv_operation *op = &live_state.operation;
        op->kind = LV_FREEZE;
        op->id = 17;
        op->epoch = live_state.epoch;
        op->snapshot.index = 0;
        op->complete = 1;
        live_state.last = DK_LIVE_DONE;
        dk_live_status_info status;
        assert(dk_live_v1_status(service, &status, sizeof status) == 0);
        assert(status.operation == 17 && status.completed_ref == (DK_LIVE_FROZEN | 7));
        op->id = 18;
        op->complete = 0; // admission failure cannot reuse old completion
        assert(dk_live_v1_status(service, &status, sizeof status) == 0);
        assert(!status.completed_ref && status.operation == 18);
        op->complete = 1;
        live_state.last = DK_LIVE_CANCELLED;
        assert(dk_live_v1_status(service, &status, sizeof status) == 0 && !status.completed_ref);
        live_state.last = DK_LIVE_DONE;
        lv_invalidate();
        assert(dk_live_v1_status(service, &status, sizeof status) == 0 && !status.completed_ref);
    } else if (!strcmp(argv[1], "private-take-guards")) {
        live_state.takes[0] = (struct lv_take){
            .state = LV_READY, .token = 7, .epoch = live_state.epoch, .slot = 0};
        live_state.live[0] = 1;
        assert(dk_live_v1_export_take(service, 7, live_state.epoch, "Sketchbook/A") ==
               DK_LIVE_E_FORMAT);
        assert(dk_live_v1_export(service, 1, "Sketchbook/A") == DK_LIVE_E_FORMAT);
        assert(!dk_live_v1_preview(service, 1) && audition_row == 1);
        assert(!commands);
        live_state.snapshots_issued = 1;
        live_state.snapshots[0].generation = 1;
        assert(dk_live_v1_export(service, DK_LIVE_FROZEN | 7, "Sketchbook/A") ==
               DK_LIVE_E_FORMAT);
        assert(!dk_live_v1_preview(service, DK_LIVE_FROZEN | 7) && audition_row == LV_BUFFERS + 1);
        assert(!commands);
        assert(dk_live_v1_export_take(service, 7, live_state.epoch, "Sketchbook/A") == 23);
        assert(commands == 1 && export_origin == LV_BUFFERS && export_token == 7);
        live_state.snapshots[0].generation = LV_GENERATIONS + 1;
        assert(dk_live_v1_export_take(service, 7, live_state.epoch, "Sketchbook/A") ==
               DK_LIVE_E_FORMAT);
        assert(commands == 1);
        commands = 0;
        /* A normal backing can still reach both adapters. */
        live_state.takes[0].slot = 5;
        assert(dk_live_v1_export(service, 1, "Sketchbook/A") == DK_LIVE_E_LOAD);
        assert(dk_live_v1_preview(service, 1) == DK_LIVE_E_LOAD);
        assert(commands == 2);
    } else if (!strcmp(argv[1], "exact-export-target")) {
        live_state.takes[0] =
            (struct lv_take){.state = LV_READY, .token = 7, .slot = 5, .epoch = live_state.epoch};
        live_state.takes[1] =
            (struct lv_take){.state = LV_READY, .token = 8, .slot = 6, .epoch = live_state.epoch};
        live_state.live[0] = 2; // BUF was replaced while its old take was named
        assert(dk_live_v1_export_take(service, 7, live_state.epoch, "Sketchbook/A") == 23);
        assert(export_generation == 0 && export_token == 7 && commands == 1);
        assert(dk_live_v1_export_take(service, 99, live_state.epoch, "Sketchbook/A") ==
               DK_LIVE_E_STALE);
        assert(dk_live_v1_export_take(service, 7, live_state.epoch + 1, "Sketchbook/A") ==
               DK_LIVE_E_STALE);
        live_state.takes[0].state = LV_QUARANTINED;
        assert(dk_live_v1_export_take(service, 7, live_state.epoch, "Sketchbook/A") ==
               DK_LIVE_E_STALE);
        assert(commands == 1);
    } else if (!strcmp(argv[1], "save-opt-in")) {
        dk_live_save_context save = {0};
        assert(dk_live_v1_context(service, &save.track, sizeof save.track) == 0 && !opens);
        assert(dk_live_v1_context(service, &save, sizeof save - 1) == DK_LIVE_E_ARGUMENT && !opens);
        assert(dk_live_v1_context(service, &save, sizeof save) == 0 && opens == 1);
        assert(save.phase == DK_LIVE_SAVE_READY && save.track.selected_binding == 9);
        dk_live_session_context session = {0};
        assert(!dk_live_v1_context(service, &session, sizeof session));
        assert(session.revision == 72 && session.save.phase == DK_LIVE_SAVE_READY && opens == 2);
        assert(dk_live_v1_assign(service, 1, DK_LIVE_RETRY_SAVE) == DK_LIVE_E_ARGUMENT);
        assert(!retries && dk_live_v1_assign(service, 0, DK_LIVE_RETRY_SAVE) == 0);
        assert(retries == 1 && !commands && !placements);
        uint32_t keep = DK_LIVE_KEEP_TRACK | 15;
        assert(dk_live_v1_assign(service, 1, keep) == DK_LIVE_E_FREEZE_REQUIRED && !commands);
        live_state.takes[0] =
            (struct lv_take){.state = LV_READY, .token = 7, .epoch = live_state.epoch};
        live_state.snapshots[0] = (struct lv_snapshot){.generation = 1};
        live_state.snapshots_issued = 1;
        uint32_t ref = DK_LIVE_FROZEN | 7;
        assert(dk_live_v1_assign(service, 1, DK_LIVE_RELEASE_RAM) == DK_LIVE_E_ARGUMENT);
        assert(dk_live_v1_assign(service, ref + 1, DK_LIVE_RELEASE_RAM) == DK_LIVE_E_STALE);
        assert(dk_live_v1_assign(service, 1, DK_LIVE_RECLAIM_RAM) == DK_LIVE_E_ARGUMENT);
        assert(dk_live_v1_assign(service, ref, DK_LIVE_RECLAIM_RAM) == 0 && !releases);
        assert(dk_live_v1_assign(service, 0, DK_LIVE_RECLAIM_RAM) == 0 && releases == 1);
        assert(dk_live_v1_assign(service, ref, DK_LIVE_RELEASE_RAM) == DK_LIVE_E_RESERVED);
        assert(releases == 2 && !commands && !placements);
        assert(dk_live_v1_assign(service, ref, keep) == DK_LIVE_E_LOAD && !placements);
        assign_result = 0;
        assert(dk_live_v1_assign(service, ref, 15) == 0 && !placements);
        assert(dk_live_v1_assign(service, ref, keep) == 0 && placements == 1);
    } else if (!strcmp(argv[1], "session-list")) {
        dk_live_reference_info info;
        assert(dk_live_v1_reference(service, 0, 0, &info, sizeof info) == 0);
        assert(info.reference == 1 && !info.token && info.origin == 0);
        assert(dk_live_v1_reference(service, 1, 0, &info, sizeof info) == DK_LIVE_E_EMPTY);
        live_state.takes[0] =
            (struct lv_take){.state = LV_READY, .token = 7, .epoch = live_state.epoch};
        live_state.snapshots[0] = (struct lv_snapshot){.generation = 1, .origin = 3};
        live_state.snapshots_issued = 1;
        hidden = 1;
        assert(dk_live_v1_assign(service, DK_LIVE_FROZEN | 7, 0) == DK_LIVE_E_STALE);
        assert(dk_live_v1_reference(service, 1, 0, &info, sizeof info) == DK_LIVE_E_EMPTY);
        hidden = 0;
        assert(dk_live_v1_reference(service, 1, 0, &info, sizeof info) == 0);
        assert(info.reference == (DK_LIVE_FROZEN | 7) && info.origin == 3 && info.token == 7);
        stale_backing = 1;
        assert(dk_live_v1_reference(service, 1, 0, &info, sizeof info) == DK_LIVE_E_STALE);
    } else if (!strcmp(argv[1], "ui-context")) {
        dk_live_track_context v = {0};
        assert(dk_live_v1_context(service, &v, sizeof v - 1) == DK_LIVE_E_ARGUMENT);
        assert(dk_live_v1_context(service, &v, sizeof v) == 0);
        assert(v.selected_binding == 9 && v.pattern.pattern_steps == 37);
        assert(v.pattern.context.selected_track == 4);
        dk_live_kit_context kit = {.bindings = {99}};
        assert(dk_live_v1_context(service, &kit, sizeof kit - 1) == DK_LIVE_E_ARGUMENT);
        assert(dk_live_v1_context(service, &kit.track, sizeof kit.track) == 0);
        assert(kit.bindings[0] == 99);
        assert(dk_live_v1_context(service, &kit, sizeof kit) == 0);
        assert(kit.track.pattern.pattern_steps == 37 && kit.track.selected_binding == 9);
        assert(kit.track.pattern.context.epoch == live_state.epoch);
        assert(kit.bindings[0] == 1 && kit.bindings[8] == 1 && kit.bindings[15] == 12);
        assert(kit.bindings[1] == 0 && kit.bindings[4] == kit.track.selected_binding);
        dk_live_destinations dest;
        dk_live_meter progress;
        assert(!dk_live_v1_context(service, &dest, sizeof dest));
        assert(dest.supported == 0x807fu && !memcmp(&kit, &dest.kit, sizeof kit));
        assert(!dk_live_v1_context(service, &progress, sizeof progress));
        assert(progress.pattern.context.epoch == live_state.epoch && progress.operation == 42 &&
               progress.total == 6000 && progress.recorded == 3000 && !opens);
        bindings[8] = 0;
        selected = 15;
        assert(dk_live_v1_context(service, &kit, sizeof kit) == 0);
        assert(kit.bindings[8] == 0 && kit.track.selected_binding == 12);
        selected = 16;
        assert(dk_live_v1_context(service, &kit, sizeof kit) == 0 && !kit.track.selected_binding);
        selected = 4;
        change_project = 1;
        assert(dk_live_v1_context(service, &kit, sizeof kit) == DK_LIVE_E_STALE);
        assert(!commands);
        dk_live_pattern_context info = {.pattern_steps = 99};
        assert(dk_live_v1_context(service, &info.context, sizeof info.context) == 0);
        assert(info.context.selected_track == 4 && info.context.tempo_milli_bpm == 120000);
        assert(info.pattern_steps == 99);
        assert(dk_live_v1_context(service, &info, sizeof info - 1) == DK_LIVE_E_ARGUMENT);
        assert(info.pattern_steps == 99);
        assert(dk_live_v1_context(service, &info, sizeof info) == 0);
        assert(info.pattern_steps == 37 && info.context.selected_track == 4);
        char text[8] = "keep";
        assert(dk_live_v1_choice(service, 2, 0, text, sizeof text) == DK_LIVE_E_ARGUMENT);
        assert(dk_live_v1_choice(service, 0, 19, text, sizeof text) == DK_LIVE_E_ARGUMENT);
        assert(dk_live_v1_choice(service, 1, 4, text, sizeof text) == DK_LIVE_E_ARGUMENT);
        assert(dk_live_v1_choice(service, 0, 0, text, 2) == DK_LIVE_E_ARGUMENT);
        assert(!strcmp(text, "keep"));
        assert(dk_live_v1_choice(service, 0, 16, text, sizeof text) == 0 && !strcmp(text, "TEST"));
    } else if (!strcmp(argv[1], "config-latching")) {
        struct lv_settings settings = {
            .source = 9, .channel = 2, .length = 3, .monitor = 1, .start = 1};
        assert(lv_prepare(0, &settings, 14400, 0) > 0);
        settings.source = 18;
        settings.length = 4;
        assert(live_state.operation.capture.settings.source == 9);
        assert(live_state.operation.capture.settings.length == 3);
        lv_invalidate();
        lv_release_session();
        assert(lv_prepare(0, &settings, 14400, 0) > 0);
        assert(live_state.operation.capture.settings.source == 18);
        assert(live_state.operation.capture.settings.length == 4);
    } else {
        assert(0);
    }
    return 0;
}

void lv_selector_enable(void)
{
    ++selector_enables;
}
