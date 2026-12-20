#include "persistence.h"
#include "project-owner.h"
#include "resident-routes.h"

/* The frame ISR follows the two native pointers, independently of the
 * panel and its queued index. All rows become visible in one publication. */
extern volatile uint8_t sb_project_slot_byte;
static struct {
    struct sb_binding row[SB_PROJECT_PATTERNS];
    uint16_t loaded_default[SB_PROJECT_PATTERNS][16];
    uint32_t loaded_epoch;
    uint16_t pin_refs[LV_SNAPSHOTS];
    uint16_t resident_refs[SB_RESIDENT_TAKES];
    struct sb_project_view owner;
    uintptr_t pattern0;
    uint32_t selected;
    volatile uint32_t ready, closed;
} routes;

/* Active map (one-based), injected T16 code, selections, T16 injections
 * on A01 and A02, native T16 slot and default, rejected pointer checks. */
volatile uint32_t sb_route_probe[8];

void sb_routes_clear(void)
{
    routes.loaded_epoch = 0;
    routes.closed = 1;
    routes.ready = 0;
    routes.selected = 0;
    sb_kit.kit = sb_kit.epoch = sb_kit.refresh = 0;
    sb_route_probe[0] = sb_route_probe[1] = 0;
}

void sb_routes_reset(void)
{
    sb_routes_clear();
    /* Old pins remain busy until the drain completes. Publication overwrites
     * all rows before any of them can become visible again. */
    for (unsigned i = 0; i < LV_SNAPSHOTS; ++i)
        routes.pin_refs[i] = 0;
    for (unsigned i = 0; i < 16; ++i)
        sb_kit.source[i] = sb_kit.machine[i] = 0;
    for (unsigned i = 0; i < 4; ++i)
        sb_kit.trim[i] = 0;
    routes.closed = 0;
}

/* Both record strides are odd in words. Multiplying the word offset by
 * the inverse stride modulo 128 gives a candidate without a divide or scan.
 * Always check the full address before accepting a candidate. */
enum { KIT_INVERSE = 117u, PATTERN_INVERSE = 75u, ROUTE_MASK = SB_PROJECT_PATTERNS - 1u };
_Static_assert(SB_PROJECT_PATTERNS == 128 &&
                   ((ROUTE_KIT_STRIDE / 4 * KIT_INVERSE) & ROUTE_MASK) == 1 &&
                   ((ROUTE_PATTERN_STRIDE / 4 * PATTERN_INVERSE) & ROUTE_MASK) == 1,
               "route stride");

static unsigned route_candidate(uint32_t kit)
{
    return (((kit - routes.row[0].kit) >> 2) * KIT_INVERSE) & ROUTE_MASK;
}

static int known_pattern(uintptr_t pattern)
{
    unsigned p = (((pattern - routes.pattern0) >> 2) * PATTERN_INVERSE) & ROUTE_MASK;
    return pattern == routes.pattern0 + p * ROUTE_PATTERN_STRIDE;
}

static int sb_route_current(uint32_t kit, unsigned p, uintptr_t pattern)
{
    if (sb_closed || routes.row[p].epoch != live_state.epoch || kit != routes.row[p].kit ||
        (pattern != routes.pattern0 + p * ROUTE_PATTERN_STRIDE && !known_pattern(pattern)) ||
        (uint32_t)sb_project_slot_byte + 1u != (routes.owner.cursor >> 8))
        return 0;
    /* The live stamp and project name immediately precede pattern 1.
     * Read them only while the active kit AND pattern are still ours. */
    const volatile uint32_t *header = (const volatile uint32_t *)(routes.pattern0 - 20u);
    if (header[0] != routes.owner.stamp)
        return 0;
    for (unsigned i = 0; i < 4; ++i)
        if (header[i + 1] != routes.owner.name[i])
            return sb_name_equal((const volatile uint8_t *)(header + 1),
                                 (const uint8_t *)routes.owner.name);
    return 1;
}

/* Restored recordings occupy the DSP rows after BUF and ordinary F.
 * Never expose those physical addresses as selectable panel row numbers. */
enum { PUBLIC_ROWS = LV_BUFFERS + LV_SNAPSHOTS };
/* Stock delivers the selector to the SHARC as a signed halfword. */
_Static_assert(0x400u + PUBLIC_ROWS + SB_RESIDENT_TAKES <= INT16_MAX, "private source ID");
_Static_assert(16u * SB_PROJECT_PATTERNS <= UINT16_MAX, "route reference count");

static void route_revision(void)
{
    if (!++binding_revision)
        ++binding_revision;
}

static struct sb_binding *editable_row(uint32_t kit)
{
    if (!routes.ready || !kit || kit != *LV_ACTIVE_KIT)
        return 0;
    unsigned p = route_candidate(kit);
    uintptr_t pattern = *LV_ACTIVE_PATTERN;
    if (pattern != routes.pattern0 + p * ROUTE_PATTERN_STRIDE || !sb_route_current(kit, p, pattern))
        return 0;
    return &routes.row[p];
}

/* After a verified native Save As or active rename, retain the exact
 * table and descriptor references. No additional PCM is published. */
int sb_routes_adopt(uint32_t epoch, const struct sb_project_view *view)
{
    uint32_t irq = dkrt_irq_mask();
    int ok = routes.ready && !routes.closed && !sb_closed && epoch == live_state.epoch &&
             routes.row[0].epoch == epoch;
    if (ok) {
        routes.owner.cursor = view->cursor;
        routes.owner.stamp = view->stamp;
        for (unsigned i = 0; i < 4; ++i)
            routes.owner.name[i] = view->name[i];
        route_revision();
    }
    dkrt_irq_restore(irq);
    return ok;
}

int sb_routes_editable(uint32_t kit)
{
    return editable_row(kit) != 0;
}

/* A Freeze can commit a track link before the native kit is saved again.
 * Remember the *loaded* SAMP and machine while storage is still idle.
 * Changes made during restore must not be mistaken for the older default. */
static uint16_t loaded_sample(uint32_t kit, unsigned t)
{
    const volatile uint8_t *sound = sb_sound(kit, t);
    unsigned machine = LV_SOUND_MACHINE(sound);
    unsigned slot = LV_SOUND_SLOT(sound);
    return slot && slot < 1024 && sb_sample_code(machine) ? (machine << 10) | slot : 0;
}

void sb_routes_snapshot(uint32_t epoch, uint32_t kit0)
{
    routes.loaded_epoch = 0;
    if (!epoch || !kit0 || kit0 > UINT32_MAX - SB_PROJECT_PATTERNS * ROUTE_KIT_STRIDE)
        return;
    for (unsigned p = 0; p < SB_PROJECT_PATTERNS; ++p) {
        if (sb_closed || routes.closed || live_state.epoch != epoch)
            return;
        for (unsigned t = 0; t < 16; ++t)
            routes.loaded_default[p][t] = loaded_sample(kit0 + p * ROUTE_KIT_STRIDE, t);
    }
    routes.loaded_epoch = epoch;
}

/* UI task only. Use the same default setter as assignment. Never alter a
 * step, write a project, or override a nonzero selector in the audio ISR. */
void sb_routes_recall(uint32_t epoch, uint32_t kit)
{
    struct sb_binding *row = editable_row(kit);
    if (!row || !epoch || epoch != routes.loaded_epoch || epoch != live_state.epoch)
        return;
    unsigned p = route_candidate(kit);
    for (unsigned t = 0; t < 16; ++t) {
        unsigned before = routes.loaded_default[p][t];
        if (!before)
            continue;
        if (epoch != live_state.epoch || editable_row(kit) != row)
            return;
        routes.loaded_default[p][t] = 0;
        if (row->source[t] <= PUBLIC_ROWS || before != loaded_sample(kit, t) ||
            row->machine[t] != (before >> 10))
            continue;
        unsigned code = sb_sample_code(row->machine[t]);
        uint32_t revision = binding_revision;
        uint32_t project = lv_fw_project_singleton();
        uint32_t object = project ? lv_fw_sample_parameter(project, code, t) : 0;
        if (!object || epoch != live_state.epoch || editable_row(kit) != row ||
            revision != binding_revision || before != loaded_sample(kit, t))
            continue;
        if (lv_fw_parameter_set(object, code, 0, -1, 1, 0, 1))
            continue;
        /* The firmware setter can yield. Snap the smoother only if this
         * is still our track and no native lock is driving its mirror. */
        uint32_t mask = dkrt_irq_mask();
        if (epoch == live_state.epoch && revision == binding_revision && editable_row(kit) == row &&
            !LV_SOUND_SLOT(sb_sound(kit, t)) && !LV_MIRROR_SLOT(LV_MIRROR, t))
            lv_fw_set_glide_word(t, 0, LV_SAMP_WORD);
        dkrt_irq_restore(mask);
    }
}

static int sb_routes_pin_busy(uint32_t index)
{
    return index >= LV_SNAPSHOTS || routes.pin_refs[index] != 0;
}

/* Count the actual playback references, including hidden assignments on
 * other kits. The writer may reuse a directory index for another file
 * before the original DSP descriptor and its ringing voices have drained. */
int sb_routes_resident_busy(uint32_t index)
{
    return !routes.ready || routes.closed || sb_closed || index >= SB_RESIDENT_TAKES ||
           routes.row[0].epoch != live_state.epoch || routes.resident_refs[index] != 0;
}

static uint32_t sb_trim_packet(uint32_t *packet, uint32_t token)
{
    for (unsigned i = 0; i < 4; ++i)
        packet[i + 1] = sb_kit.trim[i];
    packet[5] = token ? sb.epoch : 0;
    --sb_kit.refresh;
    return 0x53460000u | token;
}

static void route_trim(struct sb_binding *row, uintptr_t pattern, uint32_t t)
{
    static const uint8_t attenuation[] = SB_VELOCITY_TABLE;
    unsigned vel = LV_PATTERN_VELOCITY(pattern, t);
    uint32_t trim = vel > 100 && vel <= 127 ? attenuation[vel - 100] : 0;
    unsigned shift = (t & 3u) * 8u;
    uint32_t *group = &row->trim[t >> 2];
    *group = (*group & ~(255u << shift)) | (trim << shift);
}

/* routes.row is authoritative. sb_kit mirrors the audio side and holds
 * only the pending trim packet while the current transfer is published. */
static void route_edit(struct sb_binding *row, uint32_t track, uint32_t source)
{
    routes.loaded_default[route_candidate(row->kit)][track] = 0;
    /* Never scan 2,048 tracks on the edit or audio paths. */
    uint32_t old_pin = row->source[track] - LV_BUFFERS - 1u;
    uint32_t new_pin = source - LV_BUFFERS - 1u;
    if (old_pin < LV_SNAPSHOTS)
        --routes.pin_refs[old_pin];
    else if (old_pin - LV_SNAPSHOTS < SB_RESIDENT_TAKES)
        --routes.resident_refs[old_pin - LV_SNAPSHOTS];
    if (new_pin < LV_SNAPSHOTS)
        ++routes.pin_refs[new_pin];
    else if (new_pin - LV_SNAPSHOTS < SB_RESIDENT_TAKES)
        ++routes.resident_refs[new_pin - LV_SNAPSHOTS];
    row->source[track] = source;
    if (sb_kit.kit == row->kit) {
        sb_kit.source[track] = source;
        sb_kit.machine[track] = row->machine[track];
        sb_kit.trim[track >> 2] = row->trim[track >> 2];
        sb_kit.refresh = 3;
    }
    route_revision();
}

/* Under the edit fence. Only move the original F destination. A newer
 * assignment, including one on the next pattern, always wins. */
void sb_routes_promote(uint32_t pattern, uint32_t track, uint32_t pin, uint32_t row)
{
    if (!routes.ready || routes.closed || sb_closed || pattern >= SB_PROJECT_PATTERNS ||
        track >= 16 || pin >= LV_SNAPSHOTS || row >= SB_RESIDENT_TAKES)
        return;
    struct sb_binding *r = &routes.row[pattern];
    if (r->epoch == live_state.epoch && r->source[track] == LV_BUFFERS + pin + 1u)
        route_edit(r, track, PUBLIC_ROWS + row + 1u);
}

/* Publish a committed kit together. The sequencer may have selected a
 * different pattern while the worker was replacing the destination. */
int sb_routes_paste(uint32_t epoch, uint32_t pattern, const uint16_t rows[16])
{
    if (pattern >= SB_PROJECT_PATTERNS)
        return 0;
    uint32_t mask = dkrt_irq_mask();
    struct sb_binding *r = &routes.row[pattern];
    int valid = routes.ready && !routes.closed && !sb_closed && epoch == live_state.epoch &&
                r->epoch == epoch;
    if (valid) {
        for (unsigned t = 0; t < 16; ++t) {
            r->machine[t] = LV_SOUND_MACHINE(sb_sound(r->kit, t));
            route_trim(r, routes.pattern0 + pattern * ROUTE_PATTERN_STRIDE, t);
            route_edit(r, t, rows[t] ? PUBLIC_ROWS + rows[t] : 0);
        }
    }
    dkrt_irq_restore(mask);
    return valid;
}

void sb_bind(uint32_t kit, uint32_t track, uint32_t origin)
{
    uint32_t mask = dkrt_irq_mask();
    struct sb_binding *row = editable_row(kit);
    if (row && track < 16 && (origin < PUBLIC_ROWS ||
        (origin - PUBLIC_ROWS < SB_RESIDENT_TAKES && live_state.resident[origin - PUBLIC_ROWS] &&
         live_state.resident[origin - PUBLIC_ROWS] <= LV_GENERATIONS))) {
        const volatile uint8_t *sound = sb_sound(kit, track);
        uint32_t machine = LV_SOUND_MACHINE(sound);
        if (sb_sample_code(machine) && !LV_SOUND_SLOT(sound)) {
            if (!LV_MIRROR_SLOT(LV_MIRROR, track))
                lv_fw_set_glide_word(track, 0, LV_SAMP_WORD);
            row->machine[track] = machine;
            route_trim(row, *LV_ACTIVE_PATTERN, track);
            route_edit(row, track, origin + 1u);
        }
    }
    dkrt_irq_restore(mask);
}

static uint32_t route_binding(struct sb_binding *row, uint32_t track, uint32_t slot)
{
    if (!row || track >= 16 || slot >= 1024 || !row->source[track])
        return 0;
    const volatile uint8_t *sound = sb_sound(row->kit, track);
    uint32_t machine = row->machine[track];
    if (!sb_sample_code(machine) || LV_SOUND_MACHINE(sound) != machine ||
        LV_SOUND_SLOT(sound) != slot)
        return 0;
    return row->source[track];
}

uint32_t sb_binding_revision(uint32_t kit, uint32_t track, uint32_t slot)
{
    return route_binding(editable_row(kit), track, slot) ? binding_revision : 0;
}

uint32_t sb_src_binding(uint32_t track)
{
    uint32_t mask = dkrt_irq_mask();
    uint32_t id = route_binding(editable_row(*LV_ACTIVE_KIT), track, 0);
    dkrt_irq_restore(mask);
    return id;
}

uint32_t sb_track_binding(uint32_t track)
{
    uint32_t id = sb_src_binding(track);
    return id <= PUBLIC_ROWS ? id : 0;
}

uint32_t sb_routes_bound(uint32_t kit, uint32_t track)
{
    /* The writer owns the original destination even if the panel has moved.
     * Validate the foreground project before reading either kit's sound. */
    uint32_t mask = dkrt_irq_mask();
    uint32_t current = *LV_ACTIVE_KIT;
    unsigned p = route_candidate(current);
    struct sb_binding *row = &routes.row[route_candidate(kit)];
    uint32_t id = 0;
    if (routes.ready && kit && row->kit == kit && row->epoch == live_state.epoch &&
        sb_route_current(current, p, *LV_ACTIVE_PATTERN))
        id = route_binding(row, track, 0);
    dkrt_irq_restore(mask);
    return id;
}

int sb_unbind_default(uint32_t kit, uint32_t track, uint32_t slot, uint32_t revision)
{
    /* A writer still finishing on another kit cannot consume an unlink.
     * Preserve this binding until its map can own the edit. */
    if (!sb_persist_editable(kit))
        return 0;
    uint32_t mask = dkrt_irq_mask();
    struct sb_binding *row = editable_row(kit);
    int valid = revision && revision == binding_revision && route_binding(row, track, slot);
    if (valid) {
        row->trim[track >> 2] &= ~(255u << ((track & 3u) * 8u));
        route_edit(row, track, 0);
    }
    dkrt_irq_restore(mask);
    return valid;
}

int sb_routes_publish(uint32_t epoch, uint32_t kit0, uintptr_t pattern0,
                      const uint16_t sources[SB_PROJECT_PATTERNS][16],
                      const struct sb_project_view *expected)
{
    if (routes.ready || routes.closed || sb_closed || !sources || !expected || !epoch ||
        epoch != live_state.epoch || !kit0 ||
        kit0 > UINT32_MAX - SB_PROJECT_PATTERNS * ROUTE_KIT_STRIDE || pattern0 < 20u ||
        pattern0 > UINTPTR_MAX - SB_PROJECT_PATTERNS * ROUTE_PATTERN_STRIDE)
        return 0;
    unsigned start = (expected->cursor & 255u) - 1u;
    if (start >= SB_PROJECT_PATTERNS)
        return 0;
    uint32_t kit = kit0 + start * ROUTE_KIT_STRIDE;
    uintptr_t pattern = pattern0 + start * ROUTE_PATTERN_STRIDE;
    if (kit != *LV_ACTIVE_KIT || pattern != *LV_ACTIVE_PATTERN)
        return 0;
    sb_project_observe(&routes.owner);
    if (routes.owner.cursor != expected->cursor || routes.owner.stamp != expected->stamp)
        return 0;
    for (unsigned i = 0; i < 4; ++i)
        if (routes.owner.name[i] != expected->name[i])
            return 0;
    routes.pattern0 = pattern0;
    /* A partial publication can be retried after a cursor change. Reset
     * the unpublished counts outside the interrupt mask every time. */
    for (unsigned i = 0; i < SB_RESIDENT_TAKES; ++i)
        routes.resident_refs[i] = 0;
    for (unsigned p = 0; p < SB_PROJECT_PATTERNS; ++p) {
        if (routes.closed || sb_closed || epoch != live_state.epoch || kit != *LV_ACTIVE_KIT ||
            pattern != *LV_ACTIVE_PATTERN)
            return 0;
        struct sb_binding *row = &routes.row[p];
        row->epoch = epoch;
        row->kit = kit0 + p * ROUTE_KIT_STRIDE;
        for (unsigned i = 0; i < 4; ++i)
            row->trim[i] = 0;
        for (unsigned t = 0; t < 16; ++t) {
            uint32_t id = sources[p][t];
            if (id > SB_RESIDENT_TAKES)
                return 0;
            /* The disk map can retain a missing file for a future load.
             * Never bind it, clear its stock default or follow row reuse. */
            if (id && !live_state.resident[id - 1u])
                id = 0;
            if (id && live_state.resident[id - 1u] != id)
                return 0;
            row->source[t] = id ? PUBLIC_ROWS + id : 0;
            if (!id) {
                row->machine[t] = 0;
                continue;
            }
            ++routes.resident_refs[id - 1u];
            row->machine[t] = LV_SOUND_MACHINE(sb_sound(row->kit, t));
            route_trim(row, pattern0 + p * ROUTE_PATTERN_STRIDE, t);
        }
    }
    uint32_t mask = dkrt_irq_mask();
    int valid = !routes.closed && *LV_ACTIVE_PATTERN == pattern &&
                sb_route_current(*LV_ACTIVE_KIT, start, pattern);
    __asm__ volatile("" ::: "memory");
    if (valid)
        route_revision();
    routes.ready = valid;
    dkrt_irq_restore(mask);
    return valid;
}

static void sb_route(uint16_t *frame)
{
    if (!routes.ready)
        return;
    __asm__ volatile("" ::: "memory");
    uint32_t kit = *LV_ACTIVE_KIT;
    unsigned p = route_candidate(kit);
    sb_route_probe[1] = 0;
    uintptr_t pattern = *LV_ACTIVE_PATTERN;
    int split = pattern != routes.pattern0 + p * ROUTE_PATTERN_STRIDE;
    if (!sb_route_current(kit, p, pattern) ||
        (split && (!routes.selected ||
                   (p + 1u != routes.selected &&
                    pattern != routes.pattern0 + (routes.selected - 1u) * ROUTE_PATTERN_STRIDE)))) {
        sb_kit.refresh = 0;
        routes.selected = sb_route_probe[0] = 0;
        ++sb_route_probe[7];
        return;
    }
    /* The sequencer can advance one pointer during the outgoing last
     * step. The other pointer must still select the last coherent row.
     * A split between two unrelated patterns cannot inherit that row. */
    if (split)
        p = routes.selected - 1u;
    const struct sb_binding *row = &routes.row[p];
    if (routes.selected != p + 1u) {
        routes.selected = sb_route_probe[0] = p + 1u;
        ++sb_route_probe[2];
        sb_kit.kit = row->kit;
        sb_kit.epoch = row->epoch;
        for (unsigned t = 0; t < 16; ++t) {
            sb_kit.source[t] = row->source[t];
            sb_kit.machine[t] = row->machine[t];
        }
        for (unsigned i = 0; i < 4; ++i)
            sb_kit.trim[i] = row->trim[i];
        sb_kit.refresh = 3;
    }
    sb_route_probe[5] = *LV_FRAME_SLOT(frame, 15);
    sb_route_probe[6] = LV_SOUND_SLOT(sb_sound(kit, 15));
    for (unsigned t = 0; t < 16; ++t) {
        uint16_t *slot = LV_FRAME_SLOT(frame, t);
        if (!row->source[t] || *slot)
            continue;
        uint32_t machine = row->machine[t];
        const volatile uint8_t *sound = sb_sound(kit, t);
        if (!sb_sample_code(machine) || LV_FRAME_MACHINE(frame, t) != machine || LV_SOUND_MACHINE(sound) != machine ||
            LV_SOUND_SLOT(sound))
            continue;
        if (kit != row->kit) {
            const volatile uint8_t *previous = sb_sound(row->kit, t);
            if (LV_SOUND_MACHINE(previous) != machine || LV_SOUND_SLOT(previous))
                continue;
        }
        *slot = 0x400u + row->source[t];
        if (t == 15) {
            sb_route_probe[1] = *slot;
            if (p < 2)
                ++sb_route_probe[3 + p];
        }
    }
}
