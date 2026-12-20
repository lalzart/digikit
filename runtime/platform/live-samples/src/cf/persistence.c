/* A single project session. The UI owns the queue and track receipts.
 * Only the serialized worker opens files. The link is the final commit. */
#include "persistence.h"
#include <stddef.h>
#include "main-capture.h"
#include "project-owner.h"
#include "restore-stream.h"
#include "saved-links.h"
#include "sb-machine.h"
#include "port.h"
#include "runtime-bridge.h"
#include <dk/platform/files.h>
#include <dk/platform/io.h>
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("no-jump-tables", "no-tree-switch-conversion",                                \
                     "no-tree-loop-distribute-patterns")
#endif

enum work { IDLE, DISCOVER, RESERVE, EXPORT, LINK, UNLINK, RELOAD, PASTE, REVISE };
struct report {
    uint32_t phase;
    int32_t error;
    uint32_t id, tracks, progress, stage, token, pin;
    char path[64];
} sb_persist;
static uint32_t revision;
struct sb_session {
    uint32_t expected, settling, waiting, retiring;
    int32_t pressure;
    uint32_t started, epoch, kit, pattern, edited, ready, attaching, scanning;
    struct sb_project_view view;
    uint32_t pending, remove, restore_track, target, revision, candidate, attempts;
    uint32_t versions[16], defaults[16], machines[16];
    uint32_t skipped;
    int32_t first_error;
    volatile int32_t io;
    volatile uint32_t closed;
    struct sb_destination owner;
    char name[17];
    struct sb_links links;
    struct sb_placement receipt[16];
    struct sb_save_job job;
    struct sb_saved_link link;
    /* Last field. A pattern change replaces the track context, while the
     * resident file receipts still belong to the same project epoch. */
    struct sb_save_queue queue;
};
static struct sb_session session;

uint32_t sb_persist_revision(void)
{
    return revision;
}

static void changed(void)
{
    if (!++revision)
        ++revision;
}

#if SB_PROJECT_RESIDENCY
static int same_file(const struct sb_save_file *a, const struct sb_save_file *b);
static void resident_start(void);

/* pending spans the entire placement, including the idle tick between
 * file verification and link submission. Only a matching LINK receipt
 * or a superseding track edit clears that placement. */
uint32_t sb_persist_unlinked(void)
{
    if (session.closed || session.epoch != live_state.epoch || !session.pending)
        return 0;
    return sb_persist.phase;
}

#include "resident-preload.inc"
#else
static int follow_pattern(void);
#endif

static void copy_fields(void *to, const void *from, uint32_t size)
{
    for (uint32_t i = 0; i < size; ++i)
        ((uint8_t *)to)[i] = ((const uint8_t *)from)[i];
}

static int same_context(void)
{
    if (session.epoch != live_state.epoch || session.kit != *LV_ACTIVE_KIT ||
        session.pattern != *LV_ACTIVE_PATTERN)
        return 0;
    struct sb_project_view now;
    sb_project_observe(&now);
    if (session.view.cursor != now.cursor || session.view.stamp != now.stamp)
        return 0;
    for (unsigned i = 0; i < 4; ++i)
        if (session.view.name[i] != now.name[i])
            return 0;
    return 1;
}

static int current(void)
{
    return !session.closed && sb_available() && same_context();
}

#if SB_PROJECT_RESIDENCY
#include "pin.h"
static volatile uint32_t managing;
#include "resident-writer.inc"
#else
static int identify(struct sb_destination *owner, char *name)
{
#if SB_EMULATOR_PROJECT
    /* The test runner supplies a new factory card with no user projects. */
    static const char prefix[] = "EMULATOR";
    for (uint32_t i = 0; i < sizeof prefix; ++i)
        name[i] = prefix[i];
    owner->project = 0x53425431u;
    owner->kit = 1;
    owner->pattern = owner->track = 0;
    return 1;
#else
    return sb_project_owner(owner, name);
#endif
}

static int owner_matches(void)
{
    struct sb_destination now;
    char name[17];
    if (!current() || !identify(&now, name) || now.project != session.owner.project ||
        now.kit != session.owner.kit || now.pattern != session.owner.pattern)
        return 0;
    for (unsigned i = 0; i < 16; ++i) {
        if (name[i] != session.name[i])
            return 0;
        if (!name[i])
            break;
    }
    return 1;
}

#endif

static void error(int32_t rc)
{
    sb_persist.error = rc;
    sb_persist.phase = DK_LIVE_SAVE_FAILED;
}

#if !SB_PROJECT_RESIDENCY
static void skip_track(int32_t rc)
{
    if (!session.skipped)
        session.first_error = rc;
    session.skipped |= 1u << session.restore_track;
    ++session.restore_track;
}
#endif

static void save_error(int32_t rc)
{
    error(rc);
    /* A conflicted map or changed owner needs a fresh lookup. A failed
     * write can resume from the same receipts after the user makes room. */
    if (rc == DK_FILE_E_FULL || rc == DK_FILE_E_WRITE || rc == DK_FILE_E_BUSY ||
        rc == DK_FILE_E_FILE_IN_USE || rc == DK_FILE_E_EXISTS || rc == DK_FILE_E_NOFILE)
        sb_persist.phase = DK_LIVE_SAVE_RETRYABLE;
}

void sb_persist_close(void)
{
#if SB_PROJECT_RESIDENCY
    preload_close();
#endif
    if (!session.started || session.closed)
        return;
    changed();
    session.closed = 1;
    sb_restore_stop();
    if (sb_persist.stage == EXPORT)
        lv_export_cancel();
}

/* IDs are local to each pattern. A valid cache hit also requires the
 * exact path, audio signature and immutable resident token. */
static int same_file(const struct sb_save_file *a, const struct sb_save_file *b)
{
    if (!a->id || a->id != b->id || a->frames != b->frames || a->hash != b->hash ||
        a->pattern != b->pattern || a->origin != b->origin)
        return 0;
    for (unsigned i = 0; i < sizeof a->prefix; ++i) {
        if (a->prefix[i] != b->prefix[i])
            return 0;
        if (!a->prefix[i])
            return 1;
    }
    return 0;
}

static int linked(const struct sb_save_file *file)
{
#if SB_PROJECT_RESIDENCY
    /* Re-export after a name collision does not release a pin held
     * by another pattern. All aliases refer to the same immutable PCM. */
    for (unsigned i = 0; i < LV_SNAPSHOTS; ++i)
        if (&session.queue.entries[i].file == file) {
            if (project_pool.pin_links[i])
                return 1;
            unsigned gen = live_state.snapshots[i].generation;
            if (gen && gen <= LV_GENERATIONS && live_state.project_row[gen - 1u]) {
                unsigned id = project_pool.by_row[live_state.project_row[gen - 1u] - 1u];
                if (id && same_file(file, &project_pool.files[id - 1u]))
                    return 1;
            }
        }
#endif
    for (unsigned t = 0; t < 16; ++t)
        if (same_file(file, &session.links.files[t]))
            return 1;
    return 0;
}

static int resident(uint32_t pin, const struct sb_save_entry *e)
{
    uint32_t gen = live_state.snapshots[pin].generation;
    if (e->state != SB_VERIFIED || pin >= live_state.snapshots_issued || !gen ||
        gen > LV_GENERATIONS || e->take.pin != pin || e->take.epoch != live_state.epoch)
        return 0;
    const struct lv_take *a = &live_state.takes[gen - 1];
    return a->state == LV_READY && !a->slot && a->epoch == e->take.epoch &&
           a->token == e->take.token && a->frames == e->take.frames && (!a->stereo) == e->take.mono &&
           a->origin == e->take.origin && a->frames == e->file.frames &&
           a->origin == e->file.origin;
}

int sb_persist_visible(uint32_t index, uint32_t token)
{
    if (index >= LV_SNAPSHOTS || !token)
        return 0;
    if (!session.started)
        return 1;
    if (!current())
        return 0;
    const struct sb_save_entry *e = &session.queue.entries[index];
    if (e->state != SB_VERIFIED)
        return 1;
    if (!session.ready || e->take.token != token || !resident(index, e))
        return 0;
    /* A live BUF can be frozen again in another pattern without a new
     * capture. Keep its exact row selectable, as well as an explicit RAM
     * assignment made there, even after a subsequent recording. */
    if (e->file.pattern == session.owner.pattern || (!session.io && linked(&e->file)) ||
        (e->take.origin < LV_BUFFERS &&
         live_state.live[e->take.origin] == live_state.snapshots[index].generation))
        return 1;
    for (unsigned t = 0; t < 16; ++t)
        if (sb_track_binding(t) == LV_BUFFERS + index + 1u)
            return 1;
    return 0;
}

/* The picker has room for A01-B1-00000001 and a terminator. No file I/O. */
static int file_label(const struct sb_save_file *file, char *out, uint32_t size)
{
    if (!out || size < 16 || !file->id || file->pattern >= 128 || file->origin >= LV_BUFFERS)
        return 0;
    uint32_t n = (file->pattern & 15u) + 1u;
    out[0] = (char)('A' + file->pattern / 16);
    out[1] = (char)('0' + n / 10);
    out[2] = (char)('0' + n % 10);
    out[3] = out[6] = '-';
    out[4] = 'B';
    out[5] = (char)('1' + file->origin);
    for (unsigned i = 0; i < 8; ++i)
        out[14 - i] = "0123456789ABCDEF"[(file->id >> (4u * i)) & 15u];
    out[15] = 0;
    return 1;
}

int sb_persist_label(uint32_t index, uint32_t token, char *out, uint32_t size)
{
    if (!sb_persist_visible(index, token))
        return 0;
    const struct sb_save_entry *e = &session.queue.entries[index];
    return e->state == SB_VERIFIED && file_label(&e->file, out, size);
}

#if SB_PROJECT_RESIDENCY
#include "resident-source.inc"
#include "resident-copy.inc"
#include "resident-save.inc"
#endif

#if !SB_PROJECT_RESIDENCY
static int valid_target(uint32_t track)
{
    const volatile uint8_t *s = sb_sound(session.kit, track);
    uint32_t slot = LV_SOUND_SLOT(s);
    if (session.versions[track] || LV_SOUND_MACHINE(s) != session.machines[track] || !sb_sample_code(LV_SOUND_MACHINE(s)) ||
        slot != session.defaults[track] || sb_track_binding(track))
        return 0;
#if SB_EMULATOR_PROJECT
    if (track == 1 && slot == 1 && !LV_SOUND_MACHINE(s))
        return 1;
#endif
    return !slot;
}

static int32_t attach(const struct sb_frozen *take, const struct sb_save_file *file)
{
    uint32_t track = session.restore_track;
    if (!current() || !valid_target(track))
        return DK_LIVE_E_STALE;
    session.attaching = 1;
    int32_t rc = lv_assign(LV_BUFFERS + take->pin, track);
    session.attaching = 0;
    if (!rc) {
        sb_persist.tracks |= 1u << track;
        sb_persist.token = take->token;
        sb_persist.pin = take->pin;
        sb_persist.id = file->id;
        sb_save_path(file, sb_persist.path);
    }
    return rc;
}
#endif

#include "persistence-placement.inc"

#include "persistence-io.inc"

#if !SB_PROJECT_RESIDENCY
static void restore_next(void)
{
    if (session.pressure) {
        if (session.retiring) {
            /* DSP row release may precede actual PCM retirement. */
            unsigned i = 0;
            for (; i < LV_GENERATIONS; ++i)
                if (live_state.takes[i].state != LV_UNUSED &&
                    live_state.takes[i].token == session.retiring)
                    break;
            if (i == LV_GENERATIONS)
                session.pressure = 0;
        }
        if (session.pressure && --session.waiting)
            return;
        if (session.pressure)
            skip_track(session.pressure);
        session.retiring = session.pressure = 0;
    }
    for (; session.restore_track < 16; ++session.restore_track) {
        const struct sb_save_file *file = &session.links.files[session.restore_track];
        if (!file->id)
            continue;
        if (!valid_target(session.restore_track)) {
            skip_track(DK_LIVE_E_STALE);
            return;
        }
        for (uint32_t i = 0; i < LV_SNAPSHOTS; ++i) {
            struct sb_save_entry *e = &session.queue.entries[i];
            if (resident(i, e) && same_file(&e->file, file)) {
                int32_t rc = attach(&e->take, file);
                if (rc)
                    error(rc);
                ++session.restore_track;
                return;
            }
        }
        int32_t rc = sb_restore_prepare(file);
        if (rc) {
            if (!wait_for_space(rc))
                error(rc);
        } else {
            sb_persist.progress = 0;
            post(RELOAD);
        }
        return;
    }
    session.scanning = 0;
    if (session.skipped) {
        sb_persist.error = session.first_error;
        sb_persist.phase = DK_LIVE_SAVE_PARTIAL;
        return;
    }
    sb_persist.phase = sb_persist.tracks ? DK_LIVE_RESTORED : DK_LIVE_SAVE_READY;
}
#endif

#include "persistence-save.inc"

void sb_persist_tick(void)
{
#if SB_PROJECT_RESIDENCY
    sb_hold_tick();
    if (holds.io)
        return;
    if (!session.started) {
        preload_tick();
        return;
    }
#endif
    if (!session.started || session.closed)
        return;
#if SB_PROJECT_RESIDENCY
    if (managing) {
        if (manage_wait())
            return;
    }
    if (!current()) {
        int state = resident_follow();
        if (state == WRONG_PROJECT)
            sb_persist_close();
        if (state != SAME_PROJECT)
            return;
    }
#else
    if (!current()) {
        if (follow_pattern())
            return;
        sb_persist_close();
        error(DK_LIVE_E_STALE);
        return;
    }
#endif
    session.settling = 0;
    if (session.io || sb_persist.phase == DK_LIVE_SAVE_FAILED ||
        sb_persist.phase == DK_LIVE_SAVE_RETRYABLE || sb_persist.phase == DK_LIVE_SAVE_RAM_ONLY)
        return;
#if SB_PROJECT_RESIDENCY
    if (sb_persist.stage == PASTE || sb_persist.stage == REVISE) {
        post(sb_persist.stage);
        return;
    }
    if (project_pool.handoff) {
        if (resident_handoff())
            return;
        if (!current() && resident_follow() != SAME_PROJECT)
            return;
    }
#endif
#if !SB_PROJECT_RESIDENCY
    if (session.scanning) {
        if (live_state.phase == LV_IDLE)
            restore_next();
        return;
    }
#endif

    if (sb_persist.stage == EXPORT) {
        uint32_t busy, bytes;
        int32_t rc;
        lv_export_status(&busy, &rc, &bytes);
        sb_persist.progress = bytes > 64 ? (bytes - 64) / (session.job.take.mono ? 2u : 4u) : 0;
        if (!busy)
            finish_audio(rc);
        return;
    }
    if (session.queue.count) {
        if (live_state.phase == LV_IDLE)
            save_next();
        return;
    }
    uint32_t edits = session.remove | session.pending;
#if SB_PROJECT_RESIDENCY
    /* A player can select the last copy on T9, then replace T8 before
     * the worker runs. Commit that sharing link first so T8's removal
     * cannot retire the directory entry out from under the new route. */
    for (unsigned i = 0; i < 16 && edits; ++i)
        if ((session.pending & (1u << i)) && project_pool.selected[i]) {
            edits = 1u << i;
            break;
        }
#endif
    if (!edits) {
        if (sb_persist.phase == DK_LIVE_SAVING)
            sb_persist.phase = DK_LIVE_SAVED;
        return;
    }
    uint32_t t = 0;
    while (!(edits & (1u << t)))
        ++t;
    session.target = t;
    session.revision = session.versions[t];
    if (session.remove & (1u << t)) {
        copy_fields(&session.link.to, &session.owner, sizeof session.owner);
        session.link.to.track = t;
        post(UNLINK);
        return;
    }
    const struct sb_placement *p = &session.receipt[t];
    uint32_t pin = p->take.pin;
#if SB_PROJECT_RESIDENCY
    if (project_pool.selected[t]) {
        unsigned row = project_pool.selected[t] - 1u;
        unsigned id = project_pool.by_row[row];
        if (!id || project_pool.refs[id - 1u].token != p->take.token ||
            sb_routes_bound(session.kit, t) != LV_BUFFERS + LV_SNAPSHOTS + row + 1u) {
            error(DK_LIVE_E_STALE);
            return;
        }
        copy_fields(&session.link.to, &session.owner, sizeof session.owner);
        session.link.to.track = t;
        copy_fields(&session.link.file, &project_pool.files[id - 1u], sizeof session.link.file);
        post(LINK);
        return;
    }
#endif
    uint32_t gen = live_state.snapshots[pin].generation;
#if SB_PROJECT_RESIDENCY
    if (!gen || gen > LV_GENERATIONS ||
        sb_routes_bound(session.kit, t) != LV_BUFFERS + pin + 1u) {
#else
    if (!gen || gen > LV_GENERATIONS || sb_track_binding(t) != LV_BUFFERS + pin + 1u) {
#endif
        error(DK_LIVE_E_STALE);
        return;
    }
    const struct lv_take *a = &live_state.takes[gen - 1];
    struct sb_placement now = {{session.owner.project, session.owner.kit, session.owner.pattern, t},
                               session.revision,
                               {a->epoch, a->token, pin, a->origin, a->frames, !a->stereo}};
    if (!sb_save_link(&session.queue, p, &now, &session.link)) {
        error(DK_LIVE_E_STALE);
        return;
    }
    post(LINK);
}

#if !SB_PROJECT_RESIDENCY
/* Only start over after a pristine session. A whole-clear can reset the
 * snapshot count while DSP voices still own memory. next_generation is
 * monotonic across such clears. No existing audio or edit follows Save As. */
static int rediscover(void)
{
    return session.closed && !session.io && sb_persist.stage == IDLE && !session.scanning &&
           !session.pending && !session.remove && !session.queue.active && !session.queue.count &&
           !sb_persist.tracks && !session.edited && !live_state.snapshots_issued &&
           live_state.next_generation == 1 && !live_state.operation.running &&
           !live_state.operation.job && !same_context();
}

#endif
static void clear_fields(void *ptr, uint32_t size)
{
    for (uint32_t i = 0; i < size; ++i)
        ((volatile uint8_t *)ptr)[i] = 0;
}

/* Test on the UI thread, before masking interrupts. A successful unlink
 * changes the in-memory link map only after the worker has committed it.
 * An unverified take always requires an explicit, identity-checked release. */
int sb_persist_releasable(uint32_t index, uint32_t token, int automatic)
{
    if (index >= LV_SNAPSHOTS || !token)
        return 0;
    if (!session.started)
        return !automatic;
    if (session.scanning && (!automatic || !session.pressure || session.retiring))
        return 0;
    if (session.io || session.attaching || session.remove || session.pending ||
        session.queue.count || session.queue.active || sb_persist.stage != IDLE || !current() ||
        sb_persist.phase == DK_LIVE_SAVE_FAILED || sb_persist.phase == DK_LIVE_SAVE_RETRYABLE)
        return 0;
    const struct sb_save_entry *e = &session.queue.entries[index];
#if SB_PROJECT_RESIDENCY
    if (project_pool.pin_links[index] || project_pool.handoff)
        return 0;
#endif
    if (e->state == SB_SKIP)
        return !automatic;
    if (!session.ready || e->take.epoch != session.epoch || e->take.pin != index ||
        e->take.token != token || !e->file.id)
        return 0;
    /* A failed export with every destination subsequently removed is
     * unsaved. The user can discard it once no retry is pending. */
    if (e->state != SB_VERIFIED && (automatic || e->state != SB_RETRY))
        return 0;
#if SB_PROJECT_RESIDENCY
    uint32_t gen = live_state.snapshots[index].generation;
    if (gen && gen <= LV_GENERATIONS && live_state.project_row[gen - 1u] &&
        live_state.takes[gen - 1u].token == token)
        return 1; /* The DSP and project own the audio independently of F. */
#endif
    return !linked(&e->file);
}

/* Drop only this RAM receipt. Preserve the file, allocation cursor and
 * every other receipt, even when the same row is used for a new take. */
void sb_persist_released(uint32_t index, uint32_t token)
{
    if (index >= LV_SNAPSHOTS)
        return;
    struct sb_save_entry *e = &session.queue.entries[index];
    if ((e->state == SB_VERIFIED || e->state == SB_RETRY) && e->take.epoch == live_state.epoch &&
        e->take.pin == index && e->take.token == token) {
        e->state = SB_SKIP;
        if (session.pressure == DK_LIVE_E_SNAPSHOTS)
            session.pressure = 0;
        else if (session.pressure) {
            session.retiring = token;
            session.waiting = 128;
        }
    }
}

#if !SB_PROJECT_RESIDENCY
static void begin(uint32_t expected, uint32_t kit, uint32_t pattern,
                  const struct sb_project_view *view)
{
    changed();
    uint32_t edited = session.edited;
    clear_fields(&session, expected ? offsetof(struct sb_session, queue) : sizeof session);
    clear_fields(&sb_persist, sizeof sb_persist);
    session.started = 1;
    session.expected = expected;
    session.edited = expected ? edited : 0;
    session.epoch = live_state.epoch;
    session.kit = kit;
    session.pattern = pattern;
    copy_fields(&session.view, view, sizeof *view);
    for (uint32_t t = 0; t < 16; ++t) {
        const volatile uint8_t *s = sb_sound(kit, t);
        session.defaults[t] = LV_SOUND_SLOT(s);
        session.machines[t] = LV_SOUND_MACHINE(s);
    }
    sb_persist.phase = DK_LIVE_RESTORING;
    post(DISCOVER);
}

/* A pattern is a different kit within the SAME saved project. Confirm the
 * native view here, and the saved project revision in the serialized worker.
 * The old map is never edited. Channel tails still use the DSP reader fence. */
static int follow_pattern(void)
{
    if (!sb_available() || session.epoch != live_state.epoch || !session.ready || session.io ||
        session.scanning || session.attaching || session.pending || session.remove ||
        session.queue.active || session.queue.count || sb_persist.stage != IDLE ||
        sb_persist.phase == DK_LIVE_SAVE_FAILED || sb_persist.phase == DK_LIVE_SAVE_RETRYABLE ||
        !session.owner.project || session.view.cursor != session.owner.kit)
        return 0;
    uint32_t next_kit = *LV_ACTIVE_KIT, next_pattern = *LV_ACTIVE_PATTERN;
    struct sb_project_view now;
    sb_project_observe(&now);
    /* Native pattern and kit pointers do not necessarily change together.
     * No assignment or file operation may run in this intermediate state. */
    if (!now.cursor || !next_kit || !next_pattern || next_kit != *LV_ACTIVE_KIT ||
        next_pattern != *LV_ACTIVE_PATTERN)
        return ++session.settling <= 48;
    if (now.cursor == session.view.cursor || (now.cursor >> 8) != (session.view.cursor >> 8) ||
        next_kit == session.kit || next_pattern == session.pattern ||
        now.stamp != session.view.stamp)
        return 0;
    for (unsigned i = 0; i < 4; ++i)
        if (now.name[i] != session.view.name[i])
            return 0;
    if (live_state.phase != LV_IDLE || live_state.operation.running || live_state.operation.job)
        return 1;
    sb_leave_kit(session.kit, session.epoch);
    begin(session.owner.project, next_kit, next_pattern, &now);
    return 1;
}

#endif

void sb_persist_open(dk_live_save_context *out)
{
#if SB_PROJECT_RESIDENCY
    /* A panel redraw must not restart failed discovery on every tick.
     * The automatic worker retries an unconfirmed owner with backoff and
     * notices a new name, slot or kit immediately after Save Project As. */
    if (!session.started && sb_persist.phase != DK_LIVE_SAVE_RAM_ONLY)
        preload_open();
#else
    if (sb_available() && live_state.phase == LV_IDLE && *LV_ACTIVE_KIT && *LV_ACTIVE_PATTERN &&
        (!session.started || rediscover())) {
        struct sb_project_view view;
        sb_project_observe(&view);
        begin(0, *LV_ACTIVE_KIT, *LV_ACTIVE_PATTERN, &view);
    }
#endif
    out->phase = sb_persist.phase;
    out->error = sb_persist.error;
    out->tracks = sb_persist.tracks;
    out->frames = sb_persist.phase == DK_LIVE_SAVE_PARTIAL ? session.skipped : sb_persist.progress;
#if SB_PROJECT_RESIDENCY
    resident_report_missing(out);
#endif
}

#if SB_PROJECT_RESIDENCY
#include "resident-discovery.inc"
#endif
