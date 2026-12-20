/* Match the native owner against a synthetic MmcFs listing and the active
 * pattern/kit views. The project wrapper holds a host-sized pointer here. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "../src/cf/port.h"
#include "dk_fw_project.h"

volatile uint8_t sb_project_slot_byte;
static uintptr_t pattern, kit, project, listing;
static uint32_t calls, change, listing_calls;
static uint32_t refresh_at;
static enum { LIVE_STAMP, SAVE_STAMP, ERASE, RENAME, ROOT } refresh;
static _Alignas(uintptr_t) uint8_t wrapper[0x13c], data[0x1c], card[0x10 + 129 * 0x1c];

static uintptr_t current(void)
{
    if (++calls == change)
        ++sb_project_slot_byte;
    return project;
}

static uintptr_t files(void)
{
    if (++listing_calls == refresh_at) {
        uint8_t *rec = card + 0x10 + sb_project_slot_byte * 0x1c;
        switch (refresh) {
        case LIVE_STAMP:
            ++*(uint32_t *)(data + 8);
            break;
        case SAVE_STAMP:
            ++*(uint32_t *)(rec + 0x18);
            break;
        case ERASE:
            rec[0] = 0;
            break;
        case RENAME:
            /* Both sides still agree, but this is a different observation. */
            ++data[0xc];
            ++rec[8];
            break;
        case ROOT:
            return 0;
        }
    }
    return listing;
}

#undef LV_ACTIVE_PATTERN
#undef LV_ACTIVE_KIT
#define LV_ACTIVE_PATTERN (&pattern)
#define LV_ACTIVE_KIT (&kit)
#define dk_fw_project_singleton() current()
#define dk_fw_project_mmcfs() files()
#include "../src/cf/project-owner.c"

static void select_pattern(uint32_t index)
{
    *(uint32_t *)(wrapper + 0x138) = index;
    pattern = (uintptr_t)data + 0x1cu + index * 0x1db8cu;
    kit = (uintptr_t)data + 0xedc61cu + index * 0x5574u;
}

static void setup(uint8_t slot, const char *name, uint32_t stamp)
{
    project = (uintptr_t)wrapper;
    listing = (uintptr_t)card;
    sb_project_slot_byte = slot;
    uint8_t *rec = card + 0x10 + slot * 0x1c;
    rec[0] = 1;
    *(uint32_t *)(rec + 0x18) = stamp;
    *(uintptr_t *)(wrapper + 0x10) = (uintptr_t)data;
    memset(rec + 8, 0, 16);
    memcpy(rec + 8, name, strlen(name));
    memcpy(data + 0xc, rec + 8, 16);
    select_pattern(0);
}

static void rejected(void)
{
    char name[17] = "UNCHANGED";
    struct sb_destination to = {3, 5, 7, 9};
    assert(!sb_project_owner(&to, name));
    assert(to.project == 3 && to.kit == 5 && to.pattern == 7 && to.track == 9);
    assert(!strcmp(name, "UNCHANGED"));
}

int main(void)
{
    char name[17];
    struct sb_destination first, to;
    setup(0, "ABCDEFGHIJKLMNOP", 147);
    struct sb_project_view view, other_view;
    sb_project_observe(&view);
    assert(view.cursor && !view.stamp && !memcmp(view.name, "ABCDEFGHIJKLMNOP", 16));
    ++data[0xc + 15];
    sb_project_observe(&other_view);
    assert(other_view.cursor == view.cursor && other_view.name[3] != view.name[3]);
    --data[0xc + 15];
    *(uint32_t *)(data + 8) = 30;
    sb_project_observe(&other_view);
    assert(other_view.cursor == view.cursor && other_view.stamp == 30 && !listing_calls);
    assert(sb_project_owner(&first, name));
    assert(first.project == 147 && first.kit == view.cursor && !first.pattern);
    assert(!strcmp(name, "ABCDEFGHIJKLMNOP"));
    /* A reload can change the in-memory stamp. The stamp alone can
     * survive a rename. The link store checks the full name too. A pasted copy must still have a different key. */
    *(uint32_t *)(data + 8) = 31;
    setup(0, "RENAMED", 147);
    assert(sb_project_owner(&to, name) && !strcmp(name, "RENAMED"));
    assert(to.project == first.project && to.kit == first.kit);
    setup(127, "RENAMED", 147);
    assert(sb_project_owner(&to, name) && to.kit != first.kit);
    uint32_t other = to.kit;
    select_pattern(127);
    assert(sb_project_owner(&to, name) && to.pattern == 127 && to.kit != other);
    setup(0, "RENAMED", 148);
    assert(sb_project_owner(&to, name) && to.project != first.project);
    ++kit;
    rejected();
    select_pattern(0);
    ++pattern;
    rejected();
    select_pattern(128);
    rejected();
    setup(0, "NEW PROJECT", 147);
    rejected();
    /* A stale byte after a NUL cannot turn a clear into a named project. */
    card[0x10 + 8 + 15] = data[0xc + 15] = 'X';
    rejected();
    setup(0, "NEW PROJECT X", 147);
    assert(sb_project_owner(&to, name));
    /* A shorter native rename need not rewrite the discarded suffix.
     * Both the save owner and the live pointer guard use the same key. */
    setup(0, "IMAGINARY", 147);
    card[0x10 + 8 + 12] = 'L';
    data[0xc + 12] = 'Z';
    assert(sb_project_owner(&to, name) && !strcmp(name, "IMAGINARY") && !name[12]);
    sb_project_observe(&view);
    assert(!((uint8_t *)view.name)[12] && sb_name_equal((const uint8_t *)view.name, data + 0xc));
#if SB_PROJECT_RESIDENCY
    uint32_t stamp;
    uint8_t *entry = card + 0x10 + 0x1c;
    assert(sb_project_slot_state(1, &stamp) == SB_SLOT_UNKNOWN); /* mid-refresh */
    memset(entry + 4, 0xff, 4);
    assert(sb_project_slot_state(1, &stamp) == SB_SLOT_EMPTY && !stamp);
    entry[8] = 'E';
    assert(sb_project_slot_state(1, &stamp) == SB_SLOT_UNKNOWN);
    setup(1, "NEW PROJECT", 147);
    entry[8 + 14] = 'B';
    memcpy(entry + 24, "\x56\x65\x0d\xaa", 4);
    assert(sb_project_slot_state(1, &stamp) == SB_SLOT_CLEARED && stamp == 0x56650daa);
    refresh = RENAME;
    refresh_at = listing_calls + 2;
    assert(sb_project_slot_state(1, &stamp) == SB_SLOT_UNKNOWN);
    assert(sb_project_slot_state(128, &stamp) == SB_SLOT_UNKNOWN);
#endif
    for (unsigned i = LIVE_STAMP; i <= ROOT; ++i) {
        setup(0, "NAMED", 147);
        refresh = i;
        refresh_at = listing_calls + 2;
        rejected();
    }
    setup(0, "NAMED", 0);
    rejected();
    setup(0, "NAMED", UINT32_MAX);
    rejected();
    setup(0, "NAMED", 147);
    card[0x10] = 0;
    rejected();
    card[0x10] = 1;
    ++data[0xc];
    rejected();
    setup(0, "NAMED", 147);
    change = calls + 2;
    rejected();
    sb_project_slot_byte = 128;
    rejected();
    sb_project_slot_byte = 255;
    rejected();
    sb_project_slot_byte = 0;
    listing = 0;
    rejected();
    project = 0;
    rejected();
    sb_project_observe(&view);
    assert(!view.cursor && !view.stamp && !view.name[0] && !view.name[3]);
    return 0;
}
