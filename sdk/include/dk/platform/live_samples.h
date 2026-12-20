/* Experimental live-sample contract, revision 1. Local Core 0.14.2, DT2 OS 1.17.
 * Versioned dk_live_v1_* imports make incompatible prototype packages refuse
 * at load time. Query capabilities
 * in init and copy no internal provider layout into a content module.
 *
 * Open/create/capabilities run in init; other calls run in the UI task and do
 * not wait for capture, loading, readback or storage. Poll status from tick.
 * The provider owns native readers, immutable backing and real cancellation.
 * The module owns preferences, selected endpoint/FREEZE, names and interaction.
 *
 * One live session per boot. Unloading its module retires the session until reboot. Live endpoints survive project changes
 * empty. Immutable references do not; the epoch changes before backing clears.
 * Backing is retained until whole-clear: limits are admissions, not a promise
 * of memory for that many maximum-length takes. No UI refcount proves drain.
 */
#ifndef DK_LIVE_SAMPLES_H
#define DK_LIVE_SAMPLES_H
#include <dk/core/module.h>

#define DK_LIVE_API_REVISION 1u
#define DK_LIVE_FROZEN 0x80000000u
#define DK_LIVE_CAP_RECORD 1u
#define DK_LIVE_CAP_FREEZE 2u
#define DK_LIVE_CAP_ASSIGN 4u
#define DK_LIVE_CAP_EXPORT 8u
#define DK_LIVE_CAP_PREVIEW 16u
#define DK_LIVE_CAP_STEP 32u
#define DK_LIVE_CAP_LONG_STEP 64u
/* Stopped, single-pass stereo audition of live and frozen rows via v1 preview. */
#define DK_LIVE_CAP_CLEAN 128u
/* MAIN = 0, T1..T16 = 1..16. KEY arms a normal take before the first
 * playable panel key. Send dk_live_key_press to record with the same ref. */
#define DK_LIVE_CAP_TRACK_INPUT 256u
#define DK_LIVE_CAP_KEY 512u
/* DT2 stereo input jacks. Append the ID so T1..T16 retain their numbers. */
#define DK_LIVE_CAP_EXT_INPUT 1024u
#define DK_LIVE_SOURCE_EXT 17u
typedef struct dk_live_key_press { uint32_t operation, epoch; } dk_live_key_press;
/* Optional v1_context query for providers with TRACK_INPUT. Advisory only. */
typedef struct dk_live_record_state { uint32_t waiting; } dk_live_record_state;
enum { DK_LIVE_AVAILABLE, DK_LIVE_WAIT_PROJECT, DK_LIVE_WAIT_SAMPLES };
#define DK_LIVE_MAX_STEPS 128u

enum dk_live_start { DK_LIVE_START_BAR, DK_LIVE_START_NOW, DK_LIVE_START_STEP, DK_LIVE_START_KEY };

typedef struct dk_live_capabilities_info {
    uint32_t revision, features, live_capacity, snapshot_capacity;
    uint32_t admission_capacity, max_frames, source_count, channel_count, length_count;
    uint32_t reserved[3];
} dk_live_capabilities_info;

/* Source/channel are provider-indexed recorder choices, not portable semantic
 * IDs. The current DT2 port supports source 0..16 plus EXT when
 * DK_LIVE_CAP_EXT_INPUT is set, channel 0..3. Query labels
 * with dk_live_v1_choice; numeric choice identities remain device-specific.
 * length is the exponent: 0..length_count-1 selects 1 << length sixteenth notes;
 * monitor is 0/1. For start use enum dk_live_start. STEP needs the extended
 * config, KEY needs DK_LIVE_CAP_KEY. Config is copied only
 * for the admitted operation; the provider stores no UI defaults/preferences. */
typedef struct dk_live_config {
    uint32_t source, channel, length, monitor, start;
} dk_live_config;

/* With DK_LIVE_CAP_STEP, pass this form to record for a one-shot cue.
 * The cue starts on the next occurrence of the selected panel step. Legacy
 * providers accept 1..16. DK_LIVE_CAP_LONG_STEP supports the active pattern
 * length (up to DK_LIVE_MAX_STEPS) in PER PATTERN mode at 1x speed. */
typedef struct dk_live_step_config {
    dk_live_config record;
    uint32_t step;
} dk_live_step_config;
_Static_assert(sizeof(dk_live_step_config) == 24, "live STEP config ABI v1");

enum dk_live_phase {
    DK_LIVE_IDLE,
    DK_LIVE_ARMED,
    DK_LIVE_RECORDING,
    DK_LIVE_FINISHING,
    DK_LIVE_DRAINING,
    DK_LIVE_COMMITTING
};

/* Asynchronous operation results and live-service errors. File/I/O admission
 * can also return the SDK's DK_E_* / DK_IO_E_* errors. Missing service returns
 * DK_E_MISSING. A positive admission return is an operation ID, not completion. */
enum dk_live_result {
    DK_LIVE_OK = 0,
    DK_LIVE_DONE = 1,
    DK_LIVE_CANCELLED = 2,
    DK_LIVE_PROJECT_CHANGED = 3,
    DK_LIVE_E_RECORDING = -101,
    DK_LIVE_E_IDENTITIES = -102,
    DK_LIVE_E_RAM = -103,
    DK_LIVE_E_RESERVED = -104,
    DK_LIVE_E_TOO_LONG = -105,
    DK_LIVE_E_EMPTY = -106,
    DK_LIVE_E_STALE = -107,
    DK_LIVE_E_LOAD = -108,
    DK_LIVE_E_SHORT = -109,
    DK_LIVE_E_FORMAT = -110,
    DK_LIVE_E_CONTEXT = -111,
    DK_LIVE_E_DRAINING = -112,
    DK_LIVE_E_TEMPO = -113,
    DK_LIVE_E_ARGUMENT = -114,
    DK_LIVE_E_SNAPSHOTS = -115,
    DK_LIVE_E_CLOCK = -116,
    DK_LIVE_E_PREVIEW_ACTIVE = -117,
    DK_LIVE_E_EXPORT_ACTIVE = -118,
    DK_LIVE_E_RECORDER_IN_USE = -119,
    DK_LIVE_E_READBACK_ACTIVE = -120,
    DK_LIVE_E_READBACK = -121,
    DK_LIVE_E_STEP_STOPPED = -122,
    DK_LIVE_E_STEP_MISSED = -123,
    DK_LIVE_E_STEP_RANGE = -124,
    DK_LIVE_E_FREEZE_REQUIRED = -125,
    DK_LIVE_E_CUE_PLAYING = -126
};

typedef struct dk_live_status_info {
    uint32_t phase;
    int32_t result;
    uint32_t epoch, publications, operation, completed_ref;
    uint32_t export_busy;
    int32_t export_result;
    uint32_t export_bytes, preview_busy;
    int32_t preview_result;
    uint32_t admissions_left;
} dk_live_status_info;
/* completed_ref belongs only to operation: nonzero after successful completion
 * while IDLE in the current epoch. Match the operation ID returned by record or
 * freeze. A later operation replaces this status; selecting/remembering a FREEZE
 * is module policy. Export/preview busy covers retirement, not just I/O work.
 * Internal export/preview stage numbers are deliberately not public. */

typedef struct dk_live_take_info {
    uint32_t token, epoch, frames, channels, rate, bytes, hash, exported;
} dk_live_take_info;
/* Read-only UI context; track is zero-based and tempo is milli-BPM. */
typedef struct dk_live_context_info {
    uint32_t epoch, selected_track, tempo_milli_bpm, playing, bar_available;
} dk_live_context_info;
/* DK_LIVE_CAP_LONG_STEP providers also accept this size. pattern_steps is
 * 1..128 in supported pattern geometry, including while stopped, or zero. */
typedef struct dk_live_pattern_context {
    dk_live_context_info context;
    uint32_t pattern_steps;
} dk_live_pattern_context;
/* Optional, size-negotiated extension. Binding is the track default (never a
 * parameter lock). Zero is unlinked, 1..4 follow BUF, 5..12 are frozen rows. */
typedef struct dk_live_track_context {
    dk_live_pattern_context pattern;
    uint32_t selected_binding;
} dk_live_track_context;
_Static_assert(sizeof(dk_live_track_context) == 28, "live track context ABI v1");
/* Optional UI extension for the active kit. bindings[0] is T1. Each entry
 * uses selected_binding's row encoding. These are current track defaults,
 * not a project-wide usage count or permission to release backing. Older
 * providers return DK_LIVE_E_ARGUMENT for this size. */
typedef struct dk_live_kit_context {
    dk_live_track_context track;
    uint32_t bindings[16];
} dk_live_kit_context;
_Static_assert(sizeof(dk_live_kit_context) == 92, "live kit context ABI v1");
/* Optional, read-only dk_live_v1_context sizes. The destination mask is
 * machine support, not an admission guarantee. Progress belongs to the
 * latched operation. A zero total or countdown means no reading yet. */
typedef struct dk_live_destinations {
    dk_live_kit_context kit;
    uint32_t supported;
} dk_live_destinations;
typedef struct dk_live_meter {
    dk_live_pattern_context pattern;
    uint32_t operation, recorded, total, remaining_steps;
} dk_live_meter;
_Static_assert(sizeof(dk_live_destinations) == 96, "live destinations ABI v1");
_Static_assert(sizeof(dk_live_meter) == 40, "live meter ABI v1");
/* Experimental opt-in. Requesting this extension starts the project reader.
 * KEEP_TRACK on a successful frozen placement queues that exact take. */
#define DK_LIVE_KEEP_TRACK 0x80000000u
enum dk_live_save_phase {
    DK_LIVE_SAVE_OFF, DK_LIVE_RESTORING, DK_LIVE_SAVE_READY, DK_LIVE_SAVING,
    DK_LIVE_SAVED, DK_LIVE_RESTORED, DK_LIVE_SAVE_FAILED,
    DK_LIVE_SAVE_RETRYABLE, DK_LIVE_SAVE_PARTIAL, DK_LIVE_SAVE_RAM_ONLY
};
/* With reference zero only, retry the current session's pending save.
 * No new freeze or assignment. In PARTIAL, frames holds the bitmask of
 * skipped tracks and error is the first reason. */
#define DK_LIVE_RETRY_SAVE 0xffffffffu
/* Private RAM trial. RELEASE takes an exact frozen reference, after user
 * confirmation. RECLAIM protects the supplied clipboard reference (or zero)
 * and considers only verified, unlinked files. Neither removes a file. */
#define DK_LIVE_RELEASE_RAM 0xfffffffeu
#define DK_LIVE_RECLAIM_RAM 0xfffffffdu
typedef struct dk_live_save_context {
    dk_live_track_context track;
    uint32_t phase;
    int32_t error;
    uint32_t tracks, frames;
} dk_live_save_context;
_Static_assert(sizeof(dk_live_save_context) == 44, "live save context ABI v1");
/* A change of project or pattern invalidates pending placement and UI
 * confirmation, even when the live audio pool survives in the same epoch. */
typedef struct dk_live_session_context {
    dk_live_save_context save;
    uint32_t revision;
} dk_live_session_context;
_Static_assert(sizeof(dk_live_session_context) == 48, "live session context ABI v1");
/* A bounded session-list entry. kind 0: created live endpoint; kind 1: FREEZE.
 * origin is the zero-based live endpoint. Empty snapshots return E_EMPTY.
 * token/epoch identify the immutable take even after its live endpoint changes. */
typedef struct dk_live_reference_info {
    uint32_t reference, origin, token, epoch;
} dk_live_reference_info;
#define DK_LIVE_CHOICE_SOURCE 0u
#define DK_LIVE_CHOICE_CHANNEL 1u
_Static_assert(sizeof(dk_live_context_info) == 20, "live context ABI v1");
_Static_assert(sizeof(dk_live_pattern_context) == 24, "live pattern context ABI v1");
_Static_assert(sizeof(dk_live_reference_info) == 16, "live reference ABI v1");
_Static_assert(sizeof(dk_live_config) == 20, "live config ABI v1");
_Static_assert(sizeof(dk_live_capabilities_info) == 48, "live capabilities ABI v1");
_Static_assert(sizeof(dk_live_status_info) == 48, "live status ABI v1");
_Static_assert(sizeof(dk_live_take_info) == 32, "live take ABI v1");
/* Generated prototypes: module.h -> gen/imports.h. No raw address, command
 * dispatcher, direct PCM import, or fabricated completion is exposed. */
#endif
