/* Drive the actual transition and writer together. Audio reader retirement
 * is covered in arena-project-host.c. The exporter here holds a lease until
 * the test delivers its completion, independently of the metadata worker. */
#include "../src/cf/project-guard.h"
#include "../src/cf/pin.h"
#include "../src/cf/preview.h"
#include "../src/cf/resident-transition.inc"

void sb_close(void)
{
    host_closed = 1;
}

void sb_reopen(void)
{
    assert(masked && host_closed && !routed && live_state.phase == LV_IDLE);
    memset(binding, 0, sizeof binding);
    host_closed = 0;
}

void lv_restore_settings(void)
{
}

void lv_preview_status(uint32_t *busy, int32_t *rc)
{
    *busy = 0;
    *rc = 0;
}

int ex_project_drain(void)
{
    assert(host_closed && !worker && !export_pending && !routed && sb_persist_drained());
    return 1;
}

/* pin.c clears both directions only after all readers have drained. */
static void reset_host_rows(void)
{
    memset(live_state.resident, 0, sizeof live_state.resident);
    memset(live_state.project_row, 0, sizeof live_state.project_row);
}

void sb_pin_reset(void)
{
    assert(host_closed && !session.started && !project_pool.epoch);
    reset_host_rows();
}

static void auto_load(void)
{
    maps = opens = published = 0;
    /* Include discovery and publication in addition to the file transfers. */
    unsigned limit = SB_PROJECT_PATTERNS + 4 * SB_RESIDENT_TAKES + 4;
    for (unsigned i = 0; !published && i < limit; ++i) {
        sb_persist_auto();
        sb_persist_tick();
        if (worker)
            run_step();
    }
    assert(!worker && published == 1 && routed && sb_persist_editable(host_kit));
}

/* The audio succeeded, but its link has not reached storage. A full bank
 * can replace a sole owner, so an interrupted replacement must preserve
 * that track's previous saved take and the newly reserved filename. */
static void interrupt_verified_file(void)
{
    struct sb_links before = disk[0];
    assert(project_pool.unique == SB_RESIDENT_TAKES && before.files[1].id == 2);
    place_next_capture();
    reach_stage(EXPORT);
    sb_persist_tick();
    assert(!worker && sb_persist.stage == IDLE && session.pending == 2);
    assert(session.queue.entries[0].state == SB_VERIFIED && receipts == 1);
    assert(session.queue.entries[0].file.id == 17 && session.queue.entries[0].file.hash == HASH);
    saved_a01 = disk[0];
    assert(saved_a01.high_water == 17 && saved_a01.revision > before.revision);
    assert(!memcmp(before.files, saved_a01.files, sizeof before.files));
    if (trial("interrupt-queued")) {
        reach_stage(LINK);
        assert(worker && session.io && !links_written);
    }

    /* Sixteen full-bank transitions cross the one-byte token boundary.
     * Both slots reuse all file numbers and memory addresses. */
    for (unsigned pass = 1; pass <= 16; ++pass) {
        transition_begin();
        other_slot = pass & 1u;
        stamp = REVISION + other_slot;
        native_pattern(0);
        transition_cleared();
        assert(!routed && !sb_available());
        if (pass == 1 && trial("interrupt-queued")) {
            assert(!transition_ready());
            run_step();
        }
        sb_persist_tick();
        assert(!worker && transition_ready() && !links_written && !detached);
        if (other_slot)
            assert(!memcmp(&disk[0], &saved_a01, sizeof saved_a01));
        transition_finish();
        assert(!session.pending && !session.queue.active && !live_state.snapshots_issued);
        token_base = pass * SB_RESIDENT_TAKES + 1; /* Include the initial capture. */
        auto_load();
        assert(live_state.epoch == EPOCH + pass && project_pool.unique == SB_RESIDENT_TAKES);
        assert(session.owner.kit == cursor && !strcmp(session.name, names[other_slot]));
        assert(!memcmp(&session.links, &disk[0], offsetof(struct sb_links, project_high)));
        assert(session.links.high_water == (other_slot ? 16u : 17u));
        assert(session.links.files[1].id == 2 &&
               session.links.files[1].hash == 123 + 2 * other_slot);
        for (unsigned i = 0; i < SB_RESIDENT_TAKES; ++i) {
            assert(live_state.takes[i].epoch == live_state.epoch);
            assert(live_state.takes[i].token == token_base + i + 1);
            assert(project_pool.refs[i].token == live_state.takes[i].token);
        }
        select_pattern(SB_RESIDENT_TAKES / 16 - 1);
        assert(sb_persist.tracks == 0xffff && sb_persist_editable(host_kit));
    }
    assert(writes == 1 && receipts == 1 && !links_written && !export_cancelled && !detached);
}

static void interrupt_writer(void)
{
    unsigned stage = trial("interrupt-reserve")  ? RESERVE
                     : trial("interrupt-export") ? EXPORT
                     : trial("interrupt-link")   ? LINK
                                                 : UNLINK;
    unsigned gen = expected_count();
    assert(gen + 1 == SB_RESIDENT_TAKES && live_state.next_generation == gen + 1);
    if (stage == UNLINK) {
        assert(trial("interrupt-unlink"));
        sb_persist_changed(15); /* Last owner of A01 T16. */
    } else
        place_next_capture();

    /* Stop at a successful sector write, before the callback. For EXPORT
     * stop earlier, with the DSP reader still holding its generation. */
    reach_stage(stage);
    if (stage == EXPORT) {
        assert(!worker && export_pending && live_state.takes[gen].export_leases == 1);
    } else {
        assert(worker);
        int32_t result = worker(argument);
        assert(!result);
        worker = 0;
        assert(session.io && !sb_persist_drained());
    }
    assert(disk[0].high_water == (stage == UNLINK ? 16u : 17u));
    assert(disk[0].files[1].id == (stage == LINK ? 17u : 2u));
    assert(disk[0].files[15].id == (stage == UNLINK ? 0u : 16u));
    struct sb_links committed = disk[0];
    struct resident_header header = project_pool.headers[0];
    assert(sb_persist_unlinked() == (stage == UNLINK ? 0u : DK_LIVE_SAVING));
    transition_begin();
    assert(!sb_persist_unlinked()); /* Forced clears must not trap the incoming project. */
    other_slot = 1;
    stamp = REVISION + 1;
    native_pattern(0);
    transition_cleared();
    assert(!transition_ready() && !sb_available() && !routed && live_state.epoch == EPOCH + 1);
    sb_persist_tick();
    assert(!worker && !sb_persist_editable(host_kit));
    if (stage == EXPORT) {
        assert(export_cancelled == 1 && sb_persist_drained());
        assert(live_state.takes[gen].export_leases == 1);
        --live_state.takes[gen].export_leases;
        export_pending = 0;
    } else {
        assert(!sb_persist_drained());
        finish(argument, 0);
    }
    sb_persist_tick();
    assert(!worker && transition_ready() && !detached);
    assert(!memcmp(&disk[0], &committed, sizeof committed));
    assert(!memcmp(&project_pool.headers[0], &header, sizeof header));
    assert(project_pool.sources[0][1] == 2 && project_pool.sources[0][15] == 16);
    assert(!project_pool.pin_links[0] && project_pool.unique == gen);
    assert(writes == (stage == EXPORT || stage == LINK));
    assert(receipts == (stage == LINK) && links_written == (stage == LINK));

    /* Reopen different audio with colliding file numbers and kit addresses.
     * A freeze consumes one additional token in the first project. */
    transition_finish();
    assert(sb_available() && !session.pending && !session.remove && !session.queue.count);
    assert(!session.queue.active && !live_state.snapshots_issued && !sb_persist.stage);
    token_base = gen + (stage != UNLINK);
    auto_load();
    assert(!strcmp(session.name, names[1]) && session.owner.kit == cursor);
    assert(project_pool.unique == 17 && live_state.takes[0].token == token_base + 1);
    assert(!memcmp(&session.links, &disk[0], offsetof(struct sb_links, project_high)));
    assert(session.links.files[1].id == 2 && session.links.files[1].hash == 125);
    assert(session.links.files[15].id == 16 && !detached);
}

/* Remove each path in turn and finish with the entire bank restored.
 * Reuse the same addresses and IDs on every LOAD to expose stale warnings. */
static void sweep_bank(void)
{
    for (unsigned pass = 0; pass <= SB_RESIDENT_TAKES; ++pass) {
        absent = pass < SB_RESIDENT_TAKES ? pass + 1u : 0;
        if (pass) {
            transition_begin();
            transition_cleared();
            assert(transition_ready());
            transition_finish();
            native_pattern(0);
        }
        token_base = pass * SB_RESIDENT_TAKES;
        auto_load();
        assert(project_pool.unique == SB_RESIDENT_TAKES && opens == SB_RESIDENT_TAKES);
        assert(sb_project_probe[3] == SB_RESIDENT_TAKES - (absent != 0));
        for (unsigned p = 0; p < SB_RESIDENT_TAKES / 16; ++p) {
            select_pattern(p);
            dk_live_save_context report;
            sb_persist_open(&report);
            uint32_t missing = p == pass / 16u ? 1u << (pass % 16u) : 0;
            assert(report.tracks == (0xffffu ^ missing));
            if (missing)
                assert(report.phase == DK_LIVE_SAVE_PARTIAL && report.frames == missing &&
                       report.error == DK_FILE_E_NOFILE);
            else
                assert(report.phase == DK_LIVE_RESTORED && !report.error);
            for (unsigned t = 0; t < 16; ++t) {
                unsigned i = p * 16 + t;
                unsigned token = i == pass ? 0 : token_base + i + 1;
                assert(sb_persist_resident_token(i) == token);
            }
        }
        assert(!writes && !links_written && !detached);
    }
}

static unsigned project_key(struct sb_guard *guard, uint32_t key, unsigned flags, unsigned func)
{
    return sb_guard_event(guard, "ProjectManager", key, flags, func, sb_persist_unlinked());
}

static void guard_writer(void)
{
    struct sb_guard g = {0};
    assert(project_key(&g, 10, 1, 0) == SB_PASS);
    assert(sb_guard_event(&g, "ProjectManager", 10, 1, 0, DK_LIVE_SAVE_FAILED) == SB_UNSAVED);
    assert(sb_guard_event(&g, 0, 10, 16, 0, 0) == SB_CONSUME);
    assert(sb_guard_event(&g, "ProjectManager", 10, 3, 1, DK_LIVE_SAVE_FAILED) == SB_PASS);
    place_next_capture();
    assert(project_key(&g, 12, 1, 0) == SB_PASS); /* NO */
    assert(project_key(&g, 20, 1, 0) == SB_PASS); /* PLAY */
    assert(sb_guard_event(&g, "ProjectMenuView", 10, 1, 0, DK_LIVE_SAVING) == SB_PASS);
    assert(sb_guard_event(&g, "ProjectManagerExtra", 10, 1, 0, DK_LIVE_SAVING) == SB_PASS);
    assert(sb_guard_event(&g, 0, 10, 1, 0, DK_LIVE_SAVING) == SB_PASS);
    assert(project_key(&g, 10, 1, 0) == SB_WAIT); /* before reservation */
    assert(project_key(&g, 10, 16, 0) == SB_CONSUME);
    reach_stage(RESERVE);
    assert(project_key(&g, 49, 1, 0) == SB_WAIT); /* LEVEL push */
    assert(project_key(&g, 49, 16, 0) == SB_CONSUME);
    reach_stage(EXPORT);
    assert(project_key(&g, 10, 3, 1) == SB_WAIT); /* FUNC cannot bypass a live writer */
    assert(project_key(&g, 10, 9, 1) == SB_CONSUME);
    assert(project_key(&g, 49, 1, 0) == SB_WAIT);
    assert(project_key(&g, 49, 16, 0) == SB_CONSUME);
    assert(project_key(&g, 10, 16, 0) == SB_CONSUME);
    sb_persist_tick();
    assert(receipts == 1 && !links_written && sb_persist.stage == IDLE);
    assert(project_key(&g, 15, 1, 0) == SB_WAIT);
    assert(project_key(&g, 15, 16, 0) == SB_CONSUME);
    reach_stage(LINK);
    if (trial("interrupt-guard-retry")) {
        run_step();
        assert(sb_persist.phase == DK_LIVE_SAVE_RETRYABLE && disk[0].files[1].id == 2);
        assert(project_key(&g, 10, 1, 0) == SB_UNSAVED);
        assert(project_key(&g, 10, 16, 0) == SB_CONSUME);
        assert(project_key(&g, 10, 3, 1) == SB_PASS);
        assert(project_key(&g, 10, 16, 0) == SB_PASS);
        assert(!sb_persist_retry());
        reach_stage(LINK);
    }
    assert(worker && !worker(argument));
    worker = 0;
    assert(disk[0].files[1].id == 17 && session.io);
    assert(project_key(&g, 10, 1, 0) == SB_WAIT);
    finish(argument, 0);
    assert(!session.pending && receipts == 1 && writes == 1 && !export_cancelled);
    assert(project_key(&g, 10, 32, 0) == SB_CONSUME);
    assert(project_key(&g, 10, 9, 0) == SB_CONSUME);
    assert(project_key(&g, 10, 16, 0) == SB_CONSUME);
    assert(project_key(&g, 10, 1, 0) == SB_PASS);
    assert(project_key(&g, 10, 16, 0) == SB_PASS);
}
