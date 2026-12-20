/* Empty named project, one boot, no seeded audio. Use the real MAIN arena,
 * freeze, persistence, SBL2 encoder and frame producer. The DSP and storage
 * are simulated, with distinct stereo PCM at the actual reserved offsets. */
#include <stdio.h>
#include "resident-create-native.inc"

enum { TAKES = 128, TRACKS = 8, FRAMES = 6000, BYTES = 4 * FRAMES + 80, BLOCK = 3 * 8192 };
struct descriptor {
    uint32_t token, epoch, left, right, frames;
};
static struct descriptor buf, pins[LV_SNAPSHOTS + TAKES];
static uint16_t ram[TAKES * BLOCK / 2];
static struct {
    uint8_t file[BYTES];
    char path[64];
    uint32_t hash;
} audio[TAKES];
static unsigned exports, receipts, aliases, releases, placed, frames_checked;
static unsigned protect_anchor, anchor = LV_SNAPSHOTS, delayed, anchor_checks, anchor_start;
static unsigned lose_ack, misses, quarantined, reused, refrozen, moved;

static unsigned pattern_for(unsigned n)
{
    return n / TRACKS == TAKES / TRACKS - 1 ? 127 : n / TRACKS;
}

static uint16_t *plane(uint32_t offset)
{
    assert(!(offset & 1) && offset >= EX_BYTES - sizeof ram && offset <= EX_BYTES - 2 * FRAMES);
    return ram + (offset - (EX_BYTES - sizeof ram)) / 2;
}

static uint16_t sample(unsigned take, unsigned ch, unsigned i)
{
    return (uint16_t)((take * 331 + 17) ^ (i * (ch ? 71 : 23) + 801 * ch));
}

/* Verify every frame, including ones carrying a capture command or a
 * descriptor change. A saved route can point to F or to its resident copy,
 * but neither a silent frame nor a different recording is allowed. */
static const struct descriptor *routed_take(unsigned selector, unsigned n)
{
    assert(selector > 0x400 + LV_BUFFERS && selector <= 0x400 + LV_BUFFERS + LV_SNAPSHOTS + TAKES);
    const struct descriptor *d = &pins[selector - 0x401 - LV_BUFFERS];
    assert(d->token == n + 1 && d->epoch == live_state.epoch && d->frames == FRAMES);
    unsigned i = (frames_checked * 97) % FRAMES;
    assert(plane(d->left)[i] == sample(n, 0, i) && plane(d->right)[i] == sample(n, 1, i));
    return d;
}

static uint32_t emit(uint16_t *frame, uint32_t *packet)
{
    uint32_t cmd = sb_frame(0x802, frame, packet);
    unsigned p = (host_kit - KIT) / ROUTE_KIT_STRIDE;
    unsigned first = p == 127 ? TAKES - TRACKS : p * TRACKS;
    for (unsigned t = 0; t < TRACKS; ++t) {
        unsigned selector = frame[0x70 + 0x30 * t];
        if (moved && !p && t == TRACKS - 1)
            assert(selector == 0x401 && buf.token == TAKES);
        else if (first + t < placed)
            routed_take(selector, first + t);
        else
            assert(!selector);
    }
    if (refrozen && p == pattern_for(TAKES - 1))
        routed_take(frame[0x70 + 0x30 * (TRACKS + 1)], TAKES - 1);
    if (reused && !p)
        routed_take(frame[0x70 + 0x30 * TRACKS], moved ? TRACKS - 1 : TAKES - 1);
    if (anchor != LV_SNAPSHOTS) {
        routed_take(frame[0x70 + 0x30 * 15], 0);
        ++anchor_checks;
    }
    ++frames_checked;
    host_tick += 32;
    return cmd;
}

static void capture(unsigned n)
{
    const struct lv_settings settings = {.start = DK_LIVE_START_NOW};
    assert(lv_prepare(0, &settings, TEMPO, lv_fw_playing()) > 0);
    assert(live_state.operation.capture.playing == 1);
    assert(sb_arm(&live_state.operation) > 0);
    uint16_t frame[1025] = {0};
    uint32_t packet[6];
    /* hooks.s defers the first MAIN block by 27 transfers. During a
     * pattern change the trim packet must still advance this recording. */
    enum { LEAD = 27, BLOCK_FRAMES = 32 };
    unsigned pos = 0;
    for (unsigned k = 0; k < LEAD + (FRAMES + BLOCK_FRAMES - 1) / BLOCK_FRAMES; ++k) {
        memset(frame, 0, sizeof frame);
        uint32_t cmd = emit(frame, packet);
        if (!k) {
            assert(cmd == (SB_RUN | (n + 1)) && packet[4] == FRAMES && !packet[5]);
            buf = (struct descriptor){cmd & 0xffff, packet[1], packet[2], packet[3], packet[4]};
            assert(buf.right - buf.left == BLOCK / 2);
        } else if (cmd == (0x53460000u | buf.token))
            assert(packet[5] == buf.epoch);
        else {
            assert(cmd == (SB_RUN | buf.token) && !packet[5]);
            assert(packet[1] == buf.epoch && packet[2] == buf.left && packet[3] == buf.right &&
                   packet[4] == FRAMES);
        }
        if (k >= LEAD) {
            unsigned end = pos + BLOCK_FRAMES < FRAMES ? pos + BLOCK_FRAMES : FRAMES;
            while (pos < end) {
                plane(buf.left)[pos] = sample(n, 0, pos);
                plane(buf.right)[pos] = sample(n, 1, pos);
                ++pos;
            }
        }
        uint32_t ack[5] = {buf.token, buf.epoch, pos == FRAMES ? 3u : 2u, pos, 0};
        sb_receive(ack);
        sb_tick(0, 0);
        assert(sb_active() == (pos < FRAMES));
    }
    assert(live_state.last == DK_LIVE_DONE && live_state.live[0] == n + 1);
}

/* A single successful readback, serialized by the real save queue. Hash the
 * full interleaved stereo payload to verify each persisted recording. */
int32_t lv_export_take(uint32_t gen, uint32_t token, uint32_t epoch, uint32_t row, const char *path)
{
    assert(gen == exports && gen < TAKES && token == gen + 1 && epoch == live_state.epoch);
    assert(row >= LV_BUFFERS && row < LV_BUFFERS + LV_SNAPSHOTS);
    const struct descriptor *d = &pins[row - LV_BUFFERS];
    assert(d->token == token && d->epoch == epoch && d->frames == FRAMES);
    assert(strlen(path) < sizeof audio[gen].path);
    strcpy(audio[gen].path, path);
    for (unsigned ch = 0; ch < 2; ++ch) {
        const uint16_t *x = plane(ch ? d->right : d->left);
        for (unsigned i = 0; i < FRAMES; ++i) {
            assert(x[i] == sample(gen, ch, i));
            uint8_t *p = audio[gen].file + 64 + 4 * i + 2 * ch;
            p[0] = x[i] >> 8;
            p[1] = x[i];
        }
    }
    audio[gen].hash = digest(audio[gen].file, BYTES);
    live_state.takes[gen].exported = 1;
    return ++exports;
}

int32_t lv_export_cancel(void)
{
    assert(0);
}
void lv_export_status(uint32_t *busy, int32_t *rc, uint32_t *bytes)
{
    *busy = *rc = 0;
    *bytes = BYTES;
}
int32_t lv_export_receipt(uint32_t epoch, uint32_t token, uint32_t *bytes, uint32_t *a, uint32_t *b)
{
    assert(epoch == live_state.epoch && token == exports && exports == receipts + 1);
    *bytes = BYTES;
    *a = *b = audio[receipts++].hash;
    return 0;
}

/* Model the DSP side of the one outstanding pin or alias command. */
static void reply(uint32_t cmd, const uint32_t packet[6])
{
    if (!cmd || cmd == 0x53460000u)
        return;
    struct descriptor d = {cmd & 0xffffu, packet[1], packet[2], packet[3], packet[4]};
    unsigned tag = packet[5];
    if ((cmd & 0xffff0000u) == 0x53480000u) {
        unsigned src = tag & 15u, dst = LV_SNAPSHOTS + (tag >> 4);
        assert(dst < LV_SNAPSHOTS + TAKES);
        assert(!memcmp(&pins[src], &d, sizeof d));
        if (lose_ack && d.token == 1) {
            /* The DSP accepted the first command, but none of its replies
             * reached CF. The two descriptors must survive every retry. */
            if (!misses) {
                assert(!pins[dst].token);
                pins[dst] = pins[src];
                quarantined = dst;
            }
            assert(quarantined == dst && !memcmp(&pins[dst], &d, sizeof d));
            ++misses;
            return;
        }
        assert(!pins[dst].token);
        uint32_t ack = 0x20000000u | (tag << 16) | d.token;
        if (protect_anchor && !delayed) {
            /* A previous epoch, wrong token, wrong F row and wrong resident
             * row cannot authorize the foreground route to switch early. */
            sb_pin_reply(d.epoch + 1, ack);
            sb_pin_reply(d.epoch, ack ^ 0x40u);
            sb_pin_reply(d.epoch, ack ^ 0x10000u);
            sb_pin_reply(d.epoch, ack ^ 0x100000u);
            delayed = 1;
            return;
        }
        pins[dst] = pins[src];
        ++aliases;
        sb_pin_reply(d.epoch, ack);
        return;
    }
    unsigned pin = tag >> 8;
    assert(pin < LV_SNAPSHOTS && !(tag & 255u));
    uint32_t identity = (pin << 24) | d.token;
    if ((cmd & 0xffff0000u) == PIN_CMD) {
        assert(!pins[pin].token && !memcmp(&buf, &d, sizeof d));
        pins[pin] = d;
    } else {
        assert((cmd & 0xffff0000u) == UNPIN_CMD && !memcmp(&pins[pin], &d, sizeof d));
        assert(!sb_pin_busy(pin) && buf.token != d.token);
        pins[pin] = (struct descriptor){0};
        identity |= UNPIN_ACK;
        ++releases;
    }
    sb_pin_reply(d.epoch, identity);
}

static void advance(void)
{
    uint16_t frame[1025] = {0};
    uint32_t packet[6];
    uint32_t cmd = emit(frame, packet);
    reply(cmd, packet);
    sb_pin_tick();
    sb_persist_tick();
    storage_step();
    if (delayed == 1 && !aliases)
        assert(sb_track_binding(0) == LV_BUFFERS + anchor + 1);
    retire_tick();
}

static void reclaim(void)
{
    /* Like the panel's idle reclaim with no clipboard reference. */
    for (unsigned i = 0; i < live_state.snapshots_issued; ++i) {
        unsigned gen = live_state.snapshots[i].generation;
        if (!gen)
            continue;
        int32_t rc = sb_pin_release(i, live_state.takes[gen - 1].token, 1);
        if (rc == DK_LIVE_E_RESERVED || rc == DK_LIVE_E_STALE)
            continue;
        assert(!rc);
        for (unsigned j = 0; sb_pin_releasing() && j < 8; ++j)
            advance();
        assert(!sb_pin_releasing());
        break;
    }
}

static void keep_first_take(void)
{
    /* An additional RAM-only reference to F1 on T16 protects the original
     * pin through all 128 recordings, independently of the saved T1 link. */
    sb_bind(host_kit, 15, LV_BUFFERS + anchor);
    sb_persist_changed(15);
    assert(sb_pin_busy(anchor));
}

static void create(unsigned n)
{
    if (n)
        assert(sb_persist.phase == DK_LIVE_SAVED && !work);
    unsigned t = n % TRACKS;
    select_pattern(pattern_for(n));
    sb_persist_tick();
    assert(sb_persist_editable(host_kit));
    if (!t && anchor != LV_SNAPSHOTS)
        keep_first_take();
    capture(n);
    reclaim();
    int32_t rc = sb_pin_start(0);
    if (rc <= 0)
        fprintf(stderr, "freeze %u failed (%d), %u files and %u active extents\n", n + 1, rc,
                project_pool.unique, EX_Q[12]);
    assert(rc > 0);
    unsigned pin = live_state.operation.snapshot.index;
    for (unsigned i = 0; live_state.phase != LV_IDLE && i < 8; ++i)
        advance();
    assert(live_state.snapshots[pin].generation == n + 1);
    if (!n && protect_anchor) {
        anchor = pin;
        anchor_start = frames_checked;
        keep_first_take();
    }
    unsigned row = LV_BUFFERS + pin;
    assert(sb_persist_accepts(row, t));
    sb_bind(host_kit, t, row);
    assert(sb_track_binding(t) == row + 1);
    sb_persist_changed(t);
    assert(!sb_persist_placed(row, t));
    ++placed;
    unsigned bound = 24 + (lose_ack && !n ? PIN_LIMIT : 0);
    for (unsigned i = 0; i < bound; ++i)
        advance();
    assert(!work && sb_persist.phase == DK_LIVE_SAVED && project_pool.unique == n + 1);
    assert(exports == n + 1 && receipts == exports && EX_Q[12] == n + 1);
}

#include "resident-create-source.inc"
#include "resident-pattern-host.inc"
#include "resident-slot-save-host.inc"
#include "resident-manage-host.inc"

int main(int argc, char **argv)
{
    protect_anchor = argc == 2 && !strcmp(argv[1], "anchor");
    lose_ack = argc == 2 && !strcmp(argv[1], "lost");
    int copy = argc == 2 && !strncmp(argv[1], "copy", 4);
    int save = argc == 2 && !strncmp(argv[1], "save-", 5);
    int manage_case = argc == 2 && !strncmp(argv[1], "manage-", 7);
    assert(argc == 1 || manage_case || protect_anchor || lose_ack || copy || save);
    memcpy(project + 1, "ECHO", 4);
    lv_init();
    select_pattern(0);
    for (unsigned i = 0; !routes.ready && i < 160; ++i) {
        sb_persist_auto();
        sb_persist_tick();
        storage_step();
    }
    assert(routes.ready && !project_pool.unique && !count && !EX_Q[12]);
    if (manage_case) {
        manage_trial(argv[1]);
        return 0;
    }
    if (save) {
        save_trial(argv[1]);
        return 0;
    }
    if (copy) {
        pattern_trial(argv[1]);
        return 0;
    }
    for (unsigned i = 0; i < TAKES; ++i)
        create(i);
    assert(count == TAKES / TRACKS && EX_Q[13] == TAKES * BLOCK);
    assert(delayed == protect_anchor);
    if (protect_anchor)
        assert(sb_pin_busy(anchor) && live_state.snapshots[anchor].generation == 1);
    assert(misses == (lose_ack ? PIN_LIMIT : 0));
    if (lose_ack) {
        assert(quarantined >= LV_SNAPSHOTS && live_state.snapshots[0].generation == 1);
        assert(live_state.resident[quarantined - LV_SNAPSHOTS] == UINT16_MAX);
        assert(!sb_persist_resident_token(quarantined - LV_SNAPSHOTS));
    }
    assert(aliases == TAKES - lose_ack && releases == TAKES - 1 - protect_anchor - lose_ack);
    for (unsigned i = 0; i < TAKES / TRACKS; ++i)
        verify_pattern(((i * 7 + 3) % (TAKES / TRACKS)) * TRACKS);
    reuse_final_take();
    move_last_link();
    /* T16 is live on every frame from the first successful PIN. */
    assert(anchor_checks == (protect_anchor ? frames_checked - anchor_start : 0));
    printf("frames=%u anchor=%u aliases=%u releases=%u dropped=%u\n", frames_checked, anchor_checks,
           aliases, releases, misses);
    return 0;
}
