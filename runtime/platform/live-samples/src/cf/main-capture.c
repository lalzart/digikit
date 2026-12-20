#include "main-capture.h"
#include "sb-machine.h"
#include "pin.h"
#include "arena.h"
#include "live.h"
#include "port.h"

#include "runtime-bridge.h"

#include "dk_fw_samples.h"
#include "dk_fw_project.h"
#include "dk_fw_recorder.h"
#include "dk_fw_rtos.h"
#include "dkrt_pool_lifecycle.h"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("no-jump-tables", "no-tree-switch-conversion",                                \
                     "no-tree-loop-distribute-patterns")
#endif

extern uint32_t dkrt_irq_mask(void);
extern void dkrt_irq_restore(uint32_t);
/* Main capture. The ISR only inspects the clock and sends a short immutable
 * reservation. File access and block allocation never run at audio rate. */
enum { SB_RUN = 0x53410000u, SB_STOP = 0x53420000u, SB_DROP = 0x53430000u };
struct sb_binding {
    uint32_t kit, epoch;
#if SB_PROJECT_RESIDENCY && LV_BUFFERS + LV_SNAPSHOTS + SB_RESIDENT_TAKES > UINT8_MAX
    uint16_t source[16];
#else
    uint8_t source[16];
#endif
    uint8_t machine[16];
    uint32_t trim[4], refresh;
};
static struct sb_binding sb_kit;
static uint32_t binding_revision;
struct sb_capture {
    volatile uint32_t token, sent, decision;
    uint32_t left, right, frames, target, epoch;
    volatile int32_t error;
    volatile uint32_t ack_token, ack_epoch, ack_state, ack_frames, ack_target;
    volatile uint32_t edge, issued, reply, len, wire, serial;
};
static struct sb_capture sb;
static volatile uint32_t sb_closed;

/* One direct audition while stopped. Only an existing row and its expected
 * identity travel over the link. The DSP rechecks it on every block, staging
 * only PCM and retaining no allocation pointer. Losing the command stops it. */
static struct {
    volatile uint32_t id;
    uint32_t token, epoch, row, frames, sent, issued;
    volatile int32_t result;
} cue;

void sb_cue_stop(void)
{
    cue.id = 0;
}

int32_t sb_cue_begin(uint32_t row)
{
    if (row >= LV_BUFFERS + LV_SNAPSHOTS) return DK_LIVE_E_ARGUMENT;
    if (lv_fw_playing()) return DK_LIVE_E_CUE_PLAYING;
    uint32_t mask = dkrt_irq_mask();
    int32_t rc = DK_LIVE_OK;
    uint32_t gen = row < LV_BUFFERS ? live_state.live[row] :
        live_state.snapshots[row - LV_BUFFERS].generation;
    if (!sb_available() || !live_state.epoch) rc = DK_LIVE_E_CONTEXT;
    else if (sb_active() || live_state.phase != LV_IDLE) rc = DK_LIVE_E_RECORDING;
    else if (!gen || gen > LV_GENERATIONS) rc = DK_LIVE_E_EMPTY;
    else if (cue.id) rc = DK_LIVE_E_PREVIEW_ACTIVE;
    else if (cue.issued >= 0x7ffffffeu) rc = DK_LIVE_E_IDENTITIES;
    else {
        const struct lv_take *a = &live_state.takes[gen - 1];
        if (a->slot || a->state != LV_READY || a->epoch != live_state.epoch ||
            !a->token || a->token >= 0xffffu || !sb_private_geometry(a) || lv_validate_take(a))
            rc = DK_LIVE_E_STALE;
        else {
            cue.token = a->token;
            cue.epoch = a->epoch;
            cue.frames = a->frames;
            cue.row = row;
            cue.sent = 0;
            cue.result = 0;
            ++cue.issued;
            __asm__ volatile("" ::: "memory");
            cue.id = cue.issued;
        }
    }
    dkrt_irq_restore(mask);
    return rc;
}

void sb_cue_done(uint32_t ack)
{
    if (cue.id && (ack & 0x7fffffffu) == cue.id) {
        cue.result = (ack >> 31) ? DK_LIVE_E_STALE : DK_LIVE_DONE;
        cue.id = 0;
    }
}
void sb_cue_status(uint32_t *busy, int32_t *result)
{
    if (cue.id && lv_fw_playing()) sb_cue_stop();
    if (cue.id) *busy = 1;
    if (cue.issued) *result = cue.result;
}
static uint32_t cue_frame(uint32_t *packet)
{
    if (!cue.id) return 0;
    if (live_state.epoch != cue.epoch || live_state.phase != LV_IDLE ||
        ++cue.sent > (cue.frames + 31u) / 32u + 256u) {
        cue.result = DK_LIVE_E_CONTEXT;
        cue.id = 0;
        return 0;
    }
    packet[1] = cue.epoch;
    packet[2] = cue.row;
    packet[3] = cue.frames;
    packet[4] = cue.id;
    packet[5] = 0;
    return 0x53450000u | cue.token;
}

int sb_active(void) { return sb.token != 0; }
int sb_available(void) { return !sb_closed; }

/* Keep the frame producer closed until the last old reader has released
 * its block. Only the project trial can establish that boundary. */
void sb_close(void)
{
    sb_cue_stop();
    sb_pin_invalidate();
#if SB_PROJECT_RESIDENCY
    sb_closed = 1;
#else
    if (sb.token || live_state.probe[12]) sb_closed = 1;
#endif
    if (sb.token) sb_abort(DK_LIVE_E_CONTEXT);
}

#if SB_PROJECT_RESIDENCY
static int sb_routes_pin_busy(uint32_t index);
#endif

/* Called with interrupts masked. Even a temporarily hidden binding can
 * become audible again, so inspect the raw track map, including previews. */
int sb_pin_busy(uint32_t index)
{
    if (cue.id) return 1;
#if SB_PROJECT_RESIDENCY
    return sb_routes_pin_busy(index);
#else
    for (unsigned t = 0; t < 16; ++t)
        if (sb_kit.source[t] == LV_BUFFERS + index + 1u) return 1;
    return 0;
#endif
}

/* Forget only the outgoing sidecar. The native pattern, its sample
 * defaults and old voices still belong to the engine. */
void sb_leave_kit(uint32_t kit, uint32_t epoch)
{
#if SB_PROJECT_RESIDENCY
    /* Each kit keeps its own row for the project lifetime. */
    (void)kit;
    (void)epoch;
#else
    uint32_t mask = dkrt_irq_mask();
    if (kit && sb_kit.kit == kit && sb_kit.epoch == epoch) {
        for (unsigned i = 0; i < 16; ++i)
            sb_kit.source[i] = sb_kit.machine[i] = 0;
        for (unsigned i = 0; i < 4; ++i)
            sb_kit.trim[i] = 0;
        sb_kit.kit = sb_kit.epoch = 0;
        sb_kit.refresh = 3;
        if (!++binding_revision)
            ++binding_revision;
    }
    dkrt_irq_restore(mask);
#endif
}

/* Both route paths use the same velocity curve. Keep the
 * production binding and its local lookup table unchanged. */
#define SB_VELOCITY_TABLE                                                                          \
    {0,   9,   18,  27,  35,  43,  50,  58,  65,  72,  78,  85,  91,  97,                          \
     103, 108, 113, 118, 123, 128, 133, 137, 141, 146, 150, 153, 157, 161}

#if SB_PROJECT_RESIDENCY
#include "resident-routes.inc"

void sb_reopen(void)
{
    /* Keep boot-wide token and audition sequences monotonic. */
    sb_routes_reset();
    __asm__ volatile("" ::: "memory");
    sb_closed = 0;
}
#else
void sb_bind(uint32_t kit, uint32_t track, uint32_t origin)
{
    /* Publish the machine and source as one binding to the frame ISR. */
    uint32_t mask = dkrt_irq_mask();
    if (kit != sb_kit.kit || live_state.epoch != sb_kit.epoch) {
        for (unsigned i = 0; i < 16; ++i) sb_kit.source[i] = 0;
        for (unsigned i = 0; i < 4; ++i) sb_kit.trim[i] = 0;
        sb_kit.kit = kit;
        sb_kit.epoch = live_state.epoch;
    }
    sb_kit.machine[track] = LV_SOUND_MACHINE(sb_sound(kit, track));
    /* SAMP is a discrete selector. When the default moves to OFF, an
     * interpolated old slot can win the first trigger. Snap only its
     * glide state, after the setter has updated the real default and
     * raw mirror. Leave a locked sound and every nonzero source alone. */
    if (kit == *LV_ACTIVE_KIT && !LV_SOUND_SLOT(sb_sound(kit, track)) &&
        !LV_MIRROR_SLOT(LV_MIRROR, track))
        lv_fw_set_glide_word(track, 0, LV_SAMP_WORD);
    /* DT2 1.17 pattern default VEL, curve 4. Trim only the extra gain
     * above 100 once at assignment. Never track individual notes or edit
     * the pattern. Locks, accents and later knob edits retain their range. */
    static const uint8_t attenuation[] = SB_VELOCITY_TABLE;
    uintptr_t pattern = *LV_ACTIVE_PATTERN;
    unsigned velocity = pattern ? LV_PATTERN_VELOCITY(pattern, track) : 100;
    unsigned shift = (track & 3u) * 8u;
    uint32_t trim = velocity > 100 && velocity <= 127 ? attenuation[velocity - 100] : 0;
    uint32_t *group = &sb_kit.trim[track >> 2];
    *group = (*group & ~(255u << shift)) | (trim << shift);
    sb_kit.refresh = 3;
    sb_kit.source[track] = origin + 1u;
    if (!++binding_revision)
        ++binding_revision;
    dkrt_irq_restore(mask);
}

uint32_t sb_binding_revision(uint32_t kit, uint32_t track, uint32_t slot)
{
    if (sb_closed || !kit || kit != sb_kit.kit || kit != *LV_ACTIVE_KIT ||
        live_state.epoch != sb_kit.epoch || track >= 16 || slot >= 1024 ||
        !sb_kit.source[track] || sb_kit.source[track] > LV_BUFFERS + LV_SNAPSHOTS)
        return 0;
    const volatile uint8_t *sound = sb_sound(kit, track);
    uint32_t machine = sb_kit.machine[track];
    if (!sb_sample_code(machine) || LV_SOUND_MACHINE(sound) != machine ||
        LV_SOUND_SLOT(sound) != slot)
        return 0;
    return binding_revision;
}

uint32_t sb_track_binding(uint32_t track)
{
    uint32_t mask = dkrt_irq_mask();
    uint32_t id = sb_binding_revision(*LV_ACTIVE_KIT, track, 0) ? sb_kit.source[track] : 0;
    dkrt_irq_restore(mask);
    return id;
}

int sb_unbind_default(uint32_t kit, uint32_t track, uint32_t slot, uint32_t revision)
{
    if (!revision || sb_binding_revision(kit, track, slot) != revision)
        return 0;
    sb_kit.source[track] = 0;
    return 1;
}

static void sb_route(uint16_t *frame)
{
    uint32_t kit = *LV_ACTIVE_KIT;
    if (sb_closed || !kit || kit != sb_kit.kit || live_state.epoch != sb_kit.epoch) return;
    for (uint32_t t = 0; t < 16; t++) {
        uint32_t id = sb_kit.source[t];
        if (!id || id > LV_BUFFERS + LV_SNAPSHOTS) continue;
        /* The active sound lock can differ from the kit. DT2 1.17 puts the
         * resolved type in TX byte offset 0x94 + 2*t. Check both so an
         * unrelated renderer never sees a private sample descriptor. */
        uint32_t machine = sb_kit.machine[t];
        if (!sb_sample_code(machine) || LV_FRAME_MACHINE(frame, t) != machine ||
            LV_SOUND_MACHINE(sb_sound(kit, t)) != machine) continue;
        /* Nonzero sample selections and locks always win. */
        uint16_t *slot = LV_FRAME_SLOT(frame, t);
        if (!*slot) *slot = 0x400u + id;
    }
}
#endif

uint32_t sb_destinations(void)
{
    uint32_t kit = *LV_ACTIVE_KIT, supported = 0;
    if (!kit || sb_closed)
        return 0;
    for (uint32_t t = 0; t < 16; ++t)
        if (sb_sample_code(LV_SOUND_MACHINE(sb_sound(kit, t))))
            supported |= 1u << t;
    return kit == *LV_ACTIVE_KIT && !sb_closed ? supported : 0;
}

/* The descriptor, reference count and per-track gain belong to the take.
 * Only its renderer changes. Invalidate any SRC picker opened before the
 * switch without writing the native sample slot or relinking the file. */
void sb_machine_changed(uint32_t kit, uint32_t track, uint32_t type, uint32_t revision)
{
    uint32_t mask = dkrt_irq_mask();
    if (revision && revision == binding_revision && !sb_closed && kit &&
        kit == *LV_ACTIVE_KIT && track < 16 && sb_sample_code(type)) {
#if SB_PROJECT_RESIDENCY
        struct sb_binding *row = editable_row(kit);
#else
        struct sb_binding *row = &sb_kit;
#endif
        const volatile uint8_t *sound = sb_sound(kit, track);
        if (row && row->kit == kit && row->epoch == live_state.epoch && row->source[track] &&
            sb_sample_code(row->machine[track]) && row->machine[track] != type &&
            LV_SOUND_MACHINE(sound) == type && !LV_SOUND_SLOT(sound)) {
            row->machine[track] = type;
            if (sb_kit.kit == kit)
                sb_kit.machine[track] = type;
            if (!++binding_revision)
                ++binding_revision;
        }
    }
    dkrt_irq_restore(mask);
}

int32_t sb_arm(struct lv_operation *op)
{
    struct lv_take *a = &live_state.takes[op->generation];
    uint32_t epoch = op->epoch, token = a->token;
    a->frames = op->capture.frames;
    a->stereo = op->capture.settings.channel == 0;
    a->source = 0; /* No legacy CPU sample pointer for private captures. */
    a->bytes = sb_take_bytes(a->frames, a->stereo);
    a->exported = a->export_leases = a->preview_leases = 0;
    a->slot = 0;
    a->trig_length = lv_capture_trig_length(&op->capture, a->frames);
    int32_t rc = ex_grab(a, (a->bytes + 8207u) & ~8191u);
    /* The stock clear can start during the scan or immediately after the
     * reservation. Never publish the old command or undo a newer drain. */
    uint32_t mask = dkrt_irq_mask();
    if (sb_closed || live_state.epoch != epoch || op->epoch != epoch || a->epoch != epoch ||
        a->token != token || a->state != LV_STAGING || op->cancel) {
        dkrt_irq_restore(mask);
        return DK_LIVE_E_CONTEXT;
    }
    if (rc) {
        a->state = LV_UNUSED;
        live_state.phase = LV_IDLE;
        live_state.last = rc;
        dkrt_irq_restore(mask);
        return rc;
    }
    sb.left = a->block_start - 1024u + 32u;
    /* The DSP receives the allocation midpoint even for a mono capture.
     * Channel mode determines how much audio may be written past it. */
    sb.right = sb.left + a->extent / 2u;
    sb.frames = a->frames;
    sb.target = op->target;
    sb.epoch = a->epoch;
    sb.sent = sb.decision = sb.issued = sb.edge = sb.reply = 0;
    sb.error = 0;
    sb.ack_token = sb.ack_epoch = sb.ack_state = sb.ack_frames = sb.ack_target = 0;
    __asm__ volatile("" ::: "memory");
    sb.token = a->token;
    int32_t result = op->id;
    dkrt_irq_restore(mask);
    return result;
}

static int32_t sb_due(struct lv_operation *op)
{
    if (op->capture.settings.start == DK_LIVE_START_KEY)
        return op->capture.key_pressed != 0;
    if (op->capture.settings.start == DK_LIVE_START_NOW || !op->capture.playing) return 1;
    struct lv_clock_sample clock;
    lv_clock_sample(&clock);
    if (op->capture.settings.start == DK_LIVE_START_STEP) {
        int32_t due = lv_step_due(op, &clock);
        if (due == 1) sb.edge = *LV_SAMPLE_TICK - clock.age;
        return due;
    }
    if (!clock.valid || clock.epoch != op->capture.clock_epoch) return DK_LIVE_E_CLOCK;
    uint32_t bars = lv_clock_serial() - op->capture.start_bar;
    if (!bars) return 0;
    if (bars != 1 || clock.step != 1 || clock.age > 96) return DK_LIVE_E_STEP_MISSED;
    sb.edge = *LV_SAMPLE_TICK - clock.age;
    return 1;
}

/* Six words reserved at the end of the native 0xabc-byte transfer.
 * The generation is unique for this boot. STOP and DROP are idempotent. */
uint32_t sb_frame(uint32_t len, uint16_t *frame, uint32_t *packet)
{
    if (len != 0x802u || !frame) return 0;
    sb_route(frame);
    uint32_t token = sb.token;
    if (!token) {
        if (sb_closed) return 0;
#if SB_PROJECT_RESIDENCY
        /* Deliver the first trim on the incoming transfer. PIN commands
         * may proceed before the repeat copies. */
        if (sb_kit.refresh == 3) return sb_trim_packet(packet, 0);
#endif
        uint32_t pin = sb_pin_frame(packet);
        if (pin) return pin;
        if (sb_kit.refresh) {
            for (unsigned i = 0; i < 4; ++i) packet[i+1] = sb_kit.trim[i];
            packet[5] = 0;
            --sb_kit.refresh;
            return 0x53460000u;
        }
        return cue_frame(packet);
    }
    struct lv_operation *op = &live_state.operation;
    if (op->cancel || live_state.epoch != sb.epoch) sb.decision = SB_DROP;
#if SB_PROJECT_RESIDENCY
    /* The matching DSP command also captures this block. Never replace
     * the start, early stop or abort packet with a gain update. */
    if (sb.sent && !sb.decision && sb.ack_state == 2 && sb_kit.refresh)
        return sb_trim_packet(packet, token);
#endif
    if (!sb.sent && !sb.decision) {
        int32_t due = sb_due(op);
#if SB_PROJECT_RESIDENCY
        if (!due && sb_kit.refresh) return sb_trim_packet(packet, 0);
#endif
        if (!due) return 0;
        if (due < 0) {
            sb.error = due;
            sb.decision = SB_DROP;
        } else {
            sb.issued = *LV_SAMPLE_TICK;
            sb.sent = 1;
            live_state.phase = LV_RECORDING;
        }
    }
    packet[1] = sb.epoch;
    packet[2] = sb.left;
    packet[3] = sb.right;
    packet[4] = sb.frames;
    /* Keep the ACK identity independent of channel selection. The channel is
     * latched at admission, never sampled from a changing panel preference. */
    packet[5] = sb.target | (op->capture.settings.channel << 8) |
                (op->capture.settings.source << 10) |
                (op->capture.settings.start == DK_LIVE_START_KEY ? 0x8000u : 0u);
    return (sb.decision ? sb.decision : SB_RUN) | token;
}

void sb_receive(const volatile uint32_t *a)
{
    if (!sb.token || a[0] != sb.token || a[1] != sb.epoch || a[4] != sb.target) return;
    sb.ack_token = a[0]; sb.ack_epoch = a[1];
    sb.ack_frames = a[3]; sb.ack_target = a[4];
    if (a[2] >= 3u && !sb.reply) sb.reply = *LV_SAMPLE_TICK;
    sb.ack_state = a[2];
}

/* Read the DSP's acknowledged frame count, never infer recording progress
 * from UI ticks or from the current (possibly edited) length knob. */
void sb_capture_meter(dk_live_meter *out)
{
    const struct lv_operation *op = &live_state.operation;
    out->operation = out->recorded = out->total = out->remaining_steps = 0;
    if (op->kind != LV_CAPTURE || op->epoch != out->pattern.context.epoch ||
        op->epoch != live_state.epoch || !sb.token || sb.epoch != op->epoch)
        return;
    out->operation = op->id;
    if (live_state.phase == LV_RECORDING && sb.ack_token == sb.token &&
        sb.ack_epoch == sb.epoch && sb.ack_target == op->target) {
        uint32_t frames = sb.ack_frames;
        if (frames <= sb.frames) {
            out->recorded = frames;
            out->total = sb.frames;
        }
    } else if (live_state.phase == LV_ARMED) {
        struct lv_clock_sample clock;
        lv_clock_sample(&clock);
        if (!clock.valid || clock.epoch != op->capture.clock_epoch)
            return;
        if (op->capture.settings.start == DK_LIVE_START_STEP) {
            uint32_t elapsed = clock.serial - op->cue.arm_serial;
            if (elapsed < op->cue.distance)
                out->remaining_steps = op->cue.distance - elapsed;
        } else if (op->capture.settings.start == DK_LIVE_START_BAR && clock.length == 16 &&
                   clock.step >= 1 && clock.step <= 16)
            out->remaining_steps = 17u - clock.step;
    }
}

void sb_abort(int32_t why)
{
    sb.error = why;
    sb.decision = SB_DROP;
    live_state.phase = LV_DRAINING;
}

void sb_tick(uint32_t project, uint32_t wrapper)
{
    struct lv_operation *op = &live_state.operation;
    if (!sb.decision) {
        if (op->cancel || op->epoch != live_state.epoch || project != op->capture.project ||
            wrapper != op->capture.wrapper)
            sb_abort(DK_LIVE_E_CONTEXT);
        else if (lv_fw_playing() != op->capture.playing) sb_abort(DK_LIVE_E_CONTEXT);
        else if (lv_fw_tempo() != op->capture.tempo) sb_abort(DK_LIVE_E_TEMPO);
        else if (op->capture.finish) sb.decision = SB_STOP;
    }
    if (sb.ack_token != sb.token || sb.ack_epoch != sb.epoch ||
        sb.ack_target != sb.target || sb.ack_state < 3u) return;
    uint32_t mask = dkrt_irq_mask();
    struct lv_take *a = &live_state.takes[op->generation];
    if (sb.ack_state == 3 && a->token == sb.token && a->epoch == live_state.epoch &&
        sb.ack_frames >= 141 && sb.ack_frames <= a->frames) {
        /* If a late cancellation raced the last block, publication won. */
        a->frames = sb.ack_frames;
        a->bytes = sb_take_bytes(a->frames, a->stereo);
        a->trig_length = lv_capture_trig_length(&op->capture, a->frames);
        a->state = LV_READY;
        live_state.live[op->target] = op->generation + 1u;
        ++live_state.publications;
        op->complete = 1;
        live_state.last = DK_LIVE_DONE;
    } else {
        /* A confirmed abort has no readers. Retire through the normal fence. */
        a->state = LV_READY;
        live_state.last = sb.error ? sb.error : DK_LIVE_E_SHORT;
    }
    sb.token = 0;
    live_state.phase = LV_IDLE;
    dkrt_irq_restore(mask);
}
