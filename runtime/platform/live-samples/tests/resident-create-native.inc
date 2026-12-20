/* Model OS 1.17 kit, pattern and sample service addresses. The producer
 * dereferences native pattern bytes. The writer stores 32-bit CF offsets,
 * so translate that address at publication on a 64-bit host. */
#include "saved-store-host.inc"
#include "../src/cf/port.h"
#include "../src/cf/sb-machine.h"
#include "../src/cf/project-owner.h"
#include "../src/cf/resident-routes.h"
static uintptr_t vector[2];
#define LV_ARENA_VECTOR vector
#include "../src/cf/arena.c"
#include "../src/cf/core.c"
#include "../src/cf/pin.c"

enum { KIT = 0x10000, PATTERN = 0x200000, TEMPO = 14400 };
static uint32_t host_revision = 0x351171ee;
static uint32_t host_kit, host_pattern, masked, host_tick = 1;
static uintptr_t host_address;
static uint16_t host_mirror[17 + 71 * 16], host_sound[0x450 / 2];
static uint32_t project[5 + SB_PROJECT_PATTERNS * ROUTE_PATTERN_STRIDE / 4] = {9};
volatile uint8_t sb_project_slot_byte;

#undef LV_ACTIVE_KIT
#undef LV_ACTIVE_PATTERN
#undef LV_SAMPLE_TICK
#undef LV_MIRROR
#define LV_ACTIVE_KIT (&host_kit)
#define LV_ACTIVE_PATTERN (&host_address)
#define LV_SAMPLE_TICK (&host_tick)
#define LV_MIRROR host_mirror
#define sb_sound(k, t) ((void)(k), (void)(t), (const uint8_t *)host_sound)
#include "../src/cf/main-capture.c"

static int publish(uint32_t epoch, uint32_t kit0, uintptr_t pattern0,
                   const uint16_t sources[SB_PROJECT_PATTERNS][16],
                   const struct sb_project_view *owner)
{
    assert(kit0 == KIT && pattern0 == PATTERN);
    return sb_routes_publish(epoch, kit0, (uintptr_t)(project + 5), sources, owner);
}
#undef LV_ACTIVE_PATTERN
#define LV_ACTIVE_PATTERN (&host_pattern)
#define sb_routes_publish publish
#include "../src/cf/persistence.c"
#undef sb_routes_publish

/* Drive the real stock-call wrappers too. The native mover returns its
 * destination. The slot saver models a listing update independently of
 * the result byte, to prove that only success qualifies for a receipt. */
#include "dk_fw_project.h"
enum { HOST_PROJECT = 0x4000000 };
static unsigned host_saves, host_moves;
static uint32_t host_move(uint32_t dst, uint32_t src, uint32_t bytes)
{
    assert(dst && src && (bytes == ROUTE_PATTERN_STRIDE || bytes == ROUTE_KIT_STRIDE));
    ++host_moves;
    return dst;
}
uint32_t original_slot_save(uint32_t ptr, uint32_t slot, uint32_t progress)
{
    assert(ptr && slot <= 128);
    ++host_saves;
    if (!slot)
        host_revision = project[0];
    return progress;
}
static enum sb_slot_state host_target = SB_SLOT_EMPTY;
static unsigned host_bad_stamp, host_rename_failed;
enum sb_slot_state sb_project_slot_state(uint32_t slot, uint32_t *stamp)
{
    *stamp = host_revision;
    return slot == 1 ? host_target : SB_SLOT_SAVED;
}
static void host_name(uint32_t ptr, uint32_t name)
{
    assert(ptr == HOST_PROJECT);
    if (name) {
        memcpy(project + 1, "TAKE", 4);
        ++project[0];
    }
}
uint32_t sb_native_slot_save(uint32_t ptr, uint32_t slot, uint32_t progress);
static uint32_t host_save(uint32_t ptr, uint32_t slot, uint32_t progress)
{
    assert(ptr == HOST_PROJECT && slot == 1);
    sb_project_slot_byte = 1;
    host_revision = project[0] + host_bad_stamp;
    host_target = SB_SLOT_SAVED;
    return sb_native_slot_save(ptr, slot, progress);
}
static uint32_t host_rename(uint32_t job)
{
    (void)job;
    if (!host_rename_failed) {
        memcpy(project + 1, "DUBS", 4);
        ++project[0];
    }
    return 1;
}
static uint32_t host_clear(uint32_t job)
{
    (void)job;
    host_target = SB_SLOT_CLEARED;
    return 1;
}
static uint32_t host_clear_write(uint32_t cache, uint32_t slot, uint32_t progress)
{
    assert(cache == HOST_PROJECT && slot == 1);
    if (progress != 0x20001u)
        host_target = SB_SLOT_CLEARED;
    return progress;
}
#define dk_fw_project_live_manage_write host_clear_write
#define dk_fw_project_live_manage_name host_name
#define dk_fw_project_live_manage_save host_save
#define dk_fw_project_live_manage_rename host_rename
#define dk_fw_project_live_manage_clear host_clear
#define dk_fw_project_singleton() HOST_PROJECT
#define dk_fw_project_live_pattern_move host_move
#include "../src/cf/pattern-copy.c"
#undef dk_fw_project_live_pattern_move
#undef dk_fw_project_singleton
#undef dk_fw_project_live_manage_name
#undef dk_fw_project_live_manage_save
#undef dk_fw_project_live_manage_rename
#undef dk_fw_project_live_manage_clear
#undef dk_fw_project_live_manage_write

static void select_pattern(unsigned p)
{
    assert(p < SB_PROJECT_PATTERNS);
    host_kit = KIT + p * ROUTE_KIT_STRIDE;
    host_pattern = PATTERN + p * ROUTE_PATTERN_STRIDE;
    host_address = (uintptr_t)(project + 5) + p * ROUTE_PATTERN_STRIDE;
}
void sb_project_observe(struct sb_project_view *out)
{
    out->cursor = 0x101 + sb_project_slot_byte * 256u + (host_kit - KIT) / ROUTE_KIT_STRIDE;
    out->stamp = project[0];
    memcpy(out->name, project + 1, sizeof out->name);
}
int sb_project_owner(struct sb_destination *out, char name[17])
{
    unsigned p = (host_kit - KIT) / ROUTE_KIT_STRIDE;
    *out = (struct sb_destination){host_revision, 0x101u + sb_project_slot_byte * 256u + p, p, 0};
    memcpy(name, project + 1, 16);
    name[16] = 0;
    return 1;
}

static int32_t (*work)(uint8_t *);
static void (*done)(uint8_t *, int32_t);
static uint8_t *argument;
int32_t dkrt_io_post(uintptr_t step, uintptr_t finish, uint8_t *ctx)
{
    assert(!masked && !work);
    work = (int32_t (*)(uint8_t *))step;
    done = (void (*)(uint8_t *, int32_t))finish;
    argument = ctx;
    return 1;
}
static void storage_step(void)
{
    if (!work)
        return;
    int32_t result = work(argument);
    if (result == DK_IO_MORE)
        return;
    assert(!result);
    work = 0;
    done(argument, result);
}

uint32_t dkrt_irq_mask(void)
{
    assert(!masked);
    masked = 1;
    return 0;
}
void dkrt_irq_restore(uint32_t old)
{
    assert(masked && !old);
    masked = 0;
}
uint32_t lv_fw_tempo(void)
{
    return TEMPO;
}
#include "no-native-defaults.inc"
uint32_t lv_fw_playing(void)
{
    return 1;
}
uint32_t lv_clock_serial(void)
{
    return 0;
}
void lv_clock_sample(struct lv_clock_sample *out)
{
    (void)out;
    assert(0);
}
void lv_fw_set_glide_word(uint32_t t, uint32_t value, uint32_t field)
{
    assert(masked && t < 16 && !value && field == 28);
}
int32_t lv_validate_take(const struct lv_take *a)
{
    return a && a->state == LV_READY && a->epoch == live_state.epoch ? 0 : DK_LIVE_E_STALE;
}

/* The empty project must never stream files back in, invoke the native
 * sample loader or discard a generation while our saved routes own it. */
int32_t sb_restore_resident(const struct sb_save_file *file, uint32_t pin)
{
    (void)file;
    (void)pin;
    assert(0);
}
int32_t sb_restore_step(int32_t job, uint32_t *frames)
{
    (void)job;
    (void)frames;
    assert(0);
}
int32_t sb_restore_complete(int32_t rc, struct sb_frozen *take)
{
    (void)rc;
    (void)take;
    assert(0);
}
void sb_restore_resume(void)
{
    assert(0);
}
void sb_restore_stop(void)
{
    assert(session.closed && host_target == SB_SLOT_CLEARED);
}
int sb_restore_running(void)
{
    return 0;
}
int32_t live_resource_resolve(const uint32_t *key, uint32_t *out)
{
    (void)key;
    (void)out;
    assert(0);
}
int32_t live_resource_key(uint32_t id, uint32_t *out)
{
    (void)id;
    (void)out;
    assert(0);
}
int32_t original_sample_loader(const uint32_t *key, uint32_t slot)
{
    (void)key;
    (void)slot;
    assert(0);
}
int32_t lv_fw_sample_page(uint32_t cmd, const void *p, uint32_t mode)
{
    (void)cmd;
    (void)p;
    (void)mode;
    assert(0);
}
int32_t dkrt_job_post(uintptr_t step, uintptr_t finish, uint8_t *ctx)
{
    (void)step;
    (void)finish;
    (void)ctx;
    assert(0 && "retired a saved take");
}
