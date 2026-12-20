#ifndef LIVE_117_H
#define LIVE_117_H

#include <stdint.h>
#include <dk/platform/live_samples.h>
#include "dkrt_sample_slots.h"
#include "native-layout.h"

/* Disposable emulator only. This mode and its DSP counterpart form one
 * project playback experiment. Never enable just one side. */
#ifndef SB_PROJECT_RESIDENCY
#define SB_PROJECT_RESIDENCY 0
#endif
#if SB_PROJECT_RESIDENCY
#define SB_PROJECT_PATTERNS 128u
#endif
#define LV_BUFFERS 4u
#define LV_SNAPSHOTS 16u
/* Take identities, not reserved audio blocks. Keep room for replacement
 * and retiring voices when all 16 track sources and four BUFs differ. */
#ifndef SB_PROJECT_CAPACITY
#define SB_PROJECT_CAPACITY 0
#endif
#if defined(SB_PROJECT_64_TAKES) && defined(SB_PROJECT_128_TAKES)
#error "Select one saved-take capacity"
#endif
#if defined(SB_PROJECT_64_TAKES) || defined(SB_PROJECT_128_TAKES)
_Static_assert(SB_PROJECT_CAPACITY, "larger saved-take banks require expanded gains");
#ifdef SB_PROJECT_WIDE_ROUTES
#error "The wide route fixture is separate from the saved-take profiles"
#endif
#endif
#if SB_PROJECT_CAPACITY
_Static_assert(SB_PROJECT_RESIDENCY, "expanded gains require project ownership");
/* Leave room for all 16 session snapshots, four BUFs and ringing tails.
 * Select the same capacity on both SHARC modules. */
#ifdef SB_PROJECT_128_TAKES
#define SB_RESIDENT_TAKES 128u
#define LV_GENERATIONS 160u
#elif defined(SB_PROJECT_64_TAKES)
#define SB_RESIDENT_TAKES 64u
#define LV_GENERATIONS 96u
#else
#ifdef SB_PROJECT_WIDE_ROUTES
/* Frame producer and SHARC lookup fixture only. The full loader's
 * one-generation-per-file assertion prevents building a partial profile. */
#define SB_RESIDENT_TAKES 1024u
#else
#define SB_RESIDENT_TAKES 48u
#endif
#define LV_GENERATIONS 64u
#endif
#else
#if SB_PROJECT_RESIDENCY
#define SB_RESIDENT_TAKES 32u
#endif
#define LV_GENERATIONS 32u
#endif
_Static_assert(LV_SNAPSHOTS <= 16u, "DSP pin and release protocol");
#define LV_MAX_FRAMES 1440000u
#define LV_FIRST_ID 0x7ff90001u

enum lv_phase { LV_IDLE, LV_ARMED, LV_RECORDING, LV_FINISHING, LV_DRAINING, LV_COMMITTING };
enum lv_take_state { LV_UNUSED, LV_STAGING, LV_READY, LV_QUARANTINED };
enum lv_operation_kind { LV_CAPTURE, LV_FREEZE };

struct lv_settings {
    uint32_t source, channel, length, monitor, start;
};
struct lv_take {
    uint32_t state, token, epoch, origin, slot;
    dkslots_lease lease;
    uint32_t key[4];
    uint32_t bytes, frames;
    uint16_t stereo, trig_length;
    uint8_t *source;
    uint32_t exported;
    uint32_t block_start, extent, export_leases, preview_leases;
};
/* Private PCM uses one plane for MONO/L/R and two for L R. Both
 * formats reserve the same guards and round to the pool page size. */
static inline uint32_t sb_take_bytes(uint32_t frames, uint32_t stereo)
{
    return 80u + frames * (stereo ? 4u : 2u);
}
static inline int sb_private_geometry(const struct lv_take *a)
{
    return a->stereo <= 1 && a->frames >= 141u && a->frames <= LV_MAX_FRAMES &&
           a->bytes == sb_take_bytes(a->frames, a->stereo) && a->block_start >= 1024u &&
           !(((a->block_start - 1024u) | a->extent) & 8191u) && a->extent >= a->bytes + 16u &&
           a->extent <= LV_POOL_BYTES && a->block_start - 1024u <= LV_POOL_BYTES - a->extent;
}
struct lv_snapshot {
    uint32_t generation, origin;
};
struct lv_capture_request {
    uint32_t tempo, frames;
    struct lv_settings settings;
    uint32_t controller, wrapper, project;
    struct lv_settings normal;
    uint32_t borrowed, finish;
    volatile uint32_t key_pressed;
    uint32_t start_bar, clock_epoch, playing;
};
struct lv_snapshot_request {
    uint32_t index;
};
struct lv_clock_sample {
    uint32_t valid, epoch, serial, step, age, length;
};
struct lv_step_cue {
    uint32_t step, arm_serial, distance;
};
struct lv_operation {
    uint32_t id, epoch, kind, target, generation;
    volatile uint32_t cancel, running, complete;
    volatile int32_t result;
    uint32_t job, commit_started;
    uint32_t slot_work;
    struct lv_capture_request capture;
    struct lv_snapshot_request snapshot;
    struct lv_step_cue cue;
};
struct lv_state {
    uint32_t epoch, next_operation, next_generation, phase;
    int32_t last;
    uint32_t live[LV_BUFFERS], snapshots_issued, publications, project_clears;
    struct lv_snapshot snapshots[LV_SNAPSHOTS];
    struct lv_take takes[LV_GENERATIONS];
    volatile uint32_t probe[48];
    struct lv_operation operation;
#if SB_PROJECT_RESIDENCY
    /* One-based DSP row <-> allocation. A ring-out can outlive its file
     * directory entry. UINT16_MAX quarantines an unconfirmed DSP row. */
    uint16_t resident[SB_RESIDENT_TAKES], project_row[LV_GENERATIONS];
#endif
};

extern struct lv_state live_state;
extern uint8_t live_observer_stack[4096];
void lv_init(void);
int32_t lv_prepare(uint32_t target, const struct lv_settings *settings, uint32_t tempo,
                   uint32_t playing);
int32_t lv_duration(uint32_t length, uint32_t tempo);
uint16_t lv_capture_trig_length(const struct lv_capture_request *capture, uint32_t frames);
void lv_invalidate(void);
void lv_release_session(void);

/* Firmware adapter: production commands never accept fabricated completions. */
uint32_t lv_record_wait(void);
int32_t lv_record(uint32_t target, const struct lv_settings *settings, uint32_t step);
int32_t lv_finish(void);
int32_t lv_cancel(void);
int32_t lv_freeze(uint32_t target);
int32_t lv_assign(uint32_t row, uint32_t track);
int32_t lv_attach_pool(void);
void lv_context(dk_live_context_info *out);
uint32_t sb_track_binding(uint32_t track);
int32_t lv_choice(uint32_t kind, uint32_t index, char *out, uint32_t size);
void live_tick(void);
void lv_restore_settings(void);
int32_t lv_reserve_row(uint32_t target);
uint32_t lv_reserved_slot(uint32_t target);
void lv_selector_enable(void);
int32_t lv_validate_take(const struct lv_take *take);
int32_t lv_export_begin(uint32_t row, const char *name);
int32_t lv_export_cancel(void);
void lv_export_quiesce(void);
void lv_export_status(uint32_t *busy, int32_t *result, uint32_t *bytes);
const char *lv_export_name(void);
int32_t lv_export_take(uint32_t generation, uint32_t token, uint32_t epoch, uint32_t origin_row,
                       const char *name);
void live_clock_observe(void);
void lv_clock_sample(struct lv_clock_sample *out);
void lv_arm_step(struct lv_step_cue *cue, uint32_t step, const struct lv_clock_sample *clock);
int32_t lv_step_due(const struct lv_operation *op, const struct lv_clock_sample *clock);
uint32_t lv_pattern_steps(void);
int32_t lv_clock_available(void);
uint32_t lv_clock_serial(void);
uint32_t lv_clock_epoch(void);

#endif
