#include "project-directory.h"
#include "saved-store-host.inc"

static const struct sb_saved_link first = {
    .to = {.project = 0xabcdef23, .kit = 0x80000001, .pattern = 127, .track = 15},
    .file = {.id = 2,
             .frames = 14118,
             .hash = 0x91a2b3c5,
             .pattern = 18,
             .origin = 0,
             .prefix = "EXAMPLE_1234"}};

static void reboot_and_replace(void)
{
    struct sb_links ctx, stale;
    struct sb_saved_link t2 = first;
    t2.to.track = 1;
    uint32_t id;
    assert(!sb_links_load(&ctx, &first.to, "ABCDEFGHIJKLMNOP") && !sb_links_find(&ctx, &first.to));
    stale = ctx;
    assert(!sb_links_remove(&ctx, &first.to));
    assert(!sb_links_reserve(&ctx, &id) && id == 1);
    /* Same stamp, slot, pattern and printable audio prefix. The only
     * distinction is the final character of the project name. */
    struct sb_links other;
    assert(!sb_links_load(&other, &first.to, "ABCDEFGHIJKLMNOQ"));
    assert(!other.high_water && !other.revision);
    assert(sb_links_remove(&stale, &first.to) == DK_LIVE_E_STALE);
    assert(sb_links_put(&stale, &first) == DK_LIVE_E_STALE);
    /* A reboot after reserving the ID cannot reissue the same name. */
    assert(!sb_links_load(&ctx, &first.to, "ABCDEFGHIJKLMNOP"));
    assert(!sb_links_reserve(&ctx, &id) && id == first.file.id);
    assert(!sb_links_put(&ctx, &first));
    stale = ctx;
    assert(!sb_links_put(&ctx, &t2));
    assert(sb_links_remove(&stale, &first.to) == DK_LIVE_E_STALE);
    assert(sb_links_put(&stale, &first) == DK_LIVE_E_STALE);
    assert(sb_links_remove(&stale, &t2.to) == DK_LIVE_E_STALE);
    assert(!sb_links_load(&ctx, &t2.to, "ABCDEFGHIJKLMNOP"));
    const struct sb_save_file *f = sb_links_find(&ctx, &first.to);
    char path[64];
    assert(f && sb_save_path(f, path) &&
           !strcmp(path, "Sketchbook/EXAMPLE_1234-B03-BUF1-00000002"));
    assert(f->frames == first.file.frames && f->hash == first.file.hash);
    assert(sb_links_find(&ctx, &t2.to)->id == f->id);
    uint32_t before = writes;
    assert(!sb_links_put(&ctx, &t2) && writes == before);
    ++t2.file.frames;
    assert(sb_links_put(&ctx, &t2) == DK_LIVE_E_STALE);
    assert(!sb_links_remove(&ctx, &first.to) &&
           !sb_links_load(&ctx, &first.to, "ABCDEFGHIJKLMNOP"));
    assert(!sb_links_find(&ctx, &first.to) && sb_links_find(&ctx, &t2.to));
    assert(!sb_links_remove(&ctx, &t2.to) && !sb_links_load(&ctx, &t2.to, "ABCDEFGHIJKLMNOP"));
    assert(!sb_links_find(&ctx, &t2.to) && ctx.high_water == 2);
    assert(!sb_links_reserve(&ctx, &id) && id == 3);
}

static void scope_and_failures(void)
{
    struct sb_links ctx;
    struct sb_saved_link link = first;
    assert(!sb_links_load(&ctx, &first.to, "ABCDEFGHIJKLMNOP"));
    link.file.id = 4;
    for (uint32_t i = 0; i < 16; ++i) {
        link.to.track = i;
        assert(!sb_links_put(&ctx, &link));
    }
    assert(!sb_links_load(&ctx, &first.to, "ABCDEFGHIJKLMNOP") && ctx.high_water == 4);
    for (uint32_t i = 0; i < 16; ++i) {
        link.to.track = i;
        assert(sb_links_find(&ctx, &link.to)->id == 4);
    }
    struct sb_destination others[3] = {first.to, first.to, first.to};
    ++others[0].project;
    --others[1].kit;
    --others[2].pattern;
    for (uint32_t i = 0; i < 3; ++i) {
        assert(!sb_links_find(&ctx, &others[i]));
        assert(sb_links_remove(&ctx, &others[i]) == DK_LIVE_E_STALE);
        struct sb_links empty;
        assert(!sb_links_load(&empty, &others[i], "ABCDEFGHIJKLMNOP") &&
               !sb_links_find(&empty, &others[i]));
        uint32_t id;
        assert(!sb_links_reserve(&empty, &id) && id == 1);
    }
    assert(count == 4);
    ++link.file.id;
    uint32_t rev = ctx.revision;
    int *faults[] = {&fail_create, &fail_write, &fail_close};
    for (unsigned i = 0; i < 3; ++i) {
        *faults[i] = 1;
        assert(sb_links_put(&ctx, &link) < 0 && !leased && !writing);
        assert(ctx.revision == rev && sb_links_find(&ctx, &link.to)->id == 4);
        assert(!sb_links_load(&ctx, &first.to, "ABCDEFGHIJKLMNOP") &&
               sb_links_find(&ctx, &link.to)->id == 4);
        *faults[i] = 0;
    }
    assert(!sb_links_put(&ctx, &link));
    fail_read = 1;
    assert(sb_links_load(&ctx, &link.to, "ABCDEFGHIJKLMNOP") == DK_E_READ && !leased);
    assert(!sb_links_find(&ctx, &link.to));
    fail_read = 0;
    assert(!sb_links_load(&ctx, &link.to, "ABCDEFGHIJKLMNOP") &&
           sb_links_find(&ctx, &link.to)->id == 5);
    link.file.prefix[0] = '/';
    assert(sb_links_put(&ctx, &link) == DK_LIVE_E_FORMAT);
    link.file = first.file;
    link.file.hash = 0;
    assert(sb_links_put(&ctx, &link) == DK_LIVE_E_FORMAT);
}

static void corrupt_records(void)
{
    struct sb_links ctx;
    struct entry saved = files[0];
    files[0].size--;
    assert(sb_links_load(&ctx, &first.to, "ABCDEFGHIJKLMNOP") == DK_FILE_E_LENGTH);
    files[0] = saved;
    files[0].page[82] ^= 1;
    assert(sb_links_load(&ctx, &first.to, "ABCDEFGHIJKLMNOP") == DK_FILE_E_HASH);
    files[0] = saved;
    /* Corrupt the document but recompute its outer hash. */
    unsigned offsets[] = {0, 4, 8, 12, 24, 39, 63, 64, 64 + 14, 64 + 28 + 7};
    for (unsigned i = 0; i < sizeof offsets / sizeof offsets[0]; ++i) {
        files[0].page[offsets[i]] ^= 0x80;
        dk_hash32_bytes(digest(files[0].page, SECTOR), files[0].hash);
        assert(sb_links_load(&ctx, &first.to, "ABCDEFGHIJKLMNOP") == DK_LIVE_E_FORMAT);
        assert(!sb_links_find(&ctx, &first.to) && !leased && !writing);
        assert(sb_links_put(&ctx, &first) == DK_LIVE_E_STALE);
        files[0] = saved;
    }
}
static struct sb_destination destination(unsigned p, unsigned t)
{
    return (struct sb_destination){0x351171ee, 0x100u | (p + 1), p, t};
}
static struct sb_links load_pattern(unsigned p)
{
    struct sb_links map;
    const struct sb_destination owner = destination(p, 0);
    assert(!sb_links_load(&map, &owner, "ECHO"));
    return map;
}

static void project_preload(void)
{
    /* Eight files per pattern, each used twice. Every numeric ID repeats
     * across patterns. Project handles must still identify unique paths. */
    static struct project_directory d;
    for (unsigned p = 0; p < PROJECT_PATTERNS; ++p) {
        struct sb_links map = load_pattern(p);
        for (unsigned i = 0; i < 8; ++i) {
            uint32_t id;
            assert(!sb_links_reserve(&map, &id) && id == i + 1);
            struct sb_saved_link link = {.to = destination(p, i),
                                         .file = {id, 14118, 0x12345, p, i % 4, "ECHO"}};
            assert(!sb_links_put(&map, &link));
            link.to.track += 8;
            assert(!sb_links_put(&map, &link));
        }
    }
    uint32_t before = reads;
    for (unsigned p = 0; p < PROJECT_PATTERNS; ++p) {
        struct sb_links map = load_pattern(p);
        if (!p)
            project_start(&d, 7, &map);
        assert(!project_index(&d, &map));
    }
    assert(d.size == PROJECT_TAKES && reads - before == PROJECT_PATTERNS);
    for (unsigned i = 0; i < d.size; ++i) {
        assert(d.links[i] == 2);
        d.token[i] = 5000 + i; /* Simulated published records, no audio I/O. */
    }
    uint32_t on_open = leases, on_read = reads, on_write = writes;
    for (unsigned n = 0; n < PROJECT_PATTERNS * 3; ++n) {
        unsigned p = (37 * n) % PROJECT_PATTERNS;
        struct project_routes active;
        assert(!project_prepare(&d, 7, p, 0, &active));
        for (unsigned t = 0; t < PROJECT_TRACKS; ++t) {
            assert(active.take[t] && active.take[t] <= d.size);
            const struct sb_save_file *f = &d.files[active.take[t] - 1];
            assert(f->id == 1 + t % 8 && f->pattern == p && f->origin == t % 4);
        }
    }
    assert(on_open == leases && on_read == reads && on_write == writes);
    /* SBL2 rejects two different paths with the same local ID in one map. */
    assert(d.routes[0].take[0] != d.routes[1].take[0]);
    struct sb_links map = load_pattern(0);
    struct sb_saved_link clash = {.to = destination(0, 8), .file = d.files[8]};
    assert(sb_links_put(&map, &clash) == DK_LIVE_E_STALE);
    struct sb_save_file extra = d.files[0];
    extra.hash += 2;
    assert(project_intern(&d, &extra) == DK_LIVE_E_STALE);
    extra.id = 9;
    assert(project_intern(&d, &extra) == DK_LIVE_E_IDENTITIES);
    assert(d.size == PROJECT_TAKES && on_write == writes);
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "project")) {
        project_preload();
        return 0;
    }
    assert(argc == 1);
    reboot_and_replace();
    scope_and_failures();
    corrupt_records();
    return 0;
}
