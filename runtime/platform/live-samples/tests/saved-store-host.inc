/* Exercise the real encoder and writer against an in-memory sector store.
 * A successful close is the sole point at which staged bytes become live. */
#include <assert.h>
#include <string.h>
#include <dk/platform/hash32.h>
#include <dk/platform/files.h>
#include "../src/cf/saved-links.h"
#include "../src/cf/runtime-bridge.h"

enum { SECTOR = 512, MAP_CAPACITY = 2 * 128 };
static struct entry {
    uint8_t path[80], page[SECTOR], hash[4];
    uint32_t size;
} files[MAP_CAPACITY], staged;
static uint32_t count, writes, leases, reads;
static int leased, writing, fail_create, fail_write, fail_close, fail_read;

/* Independent test checksum in place of the SDK's opaque streaming hash. */
static uint32_t feed_hash(uint32_t h, const uint8_t *p, uint32_t n)
{
    for (uint32_t i = 0; i < n; ++i)
        h = (h ^ p[i]) * 16777619u;
    return h;
}
static uint32_t digest(const uint8_t *p, uint32_t n)
{
    return feed_hash(2166136261u, p, n) | 1u;
}

void dkrt_hash32_init(uint8_t *state)
{
    ((dk_hash32 *)state)->a = 2166136261u;
}
void dkrt_hash32_update(uint8_t *state, const uint8_t *bytes, uint32_t n)
{
    dk_hash32 *hash = (dk_hash32 *)state;
    hash->a = feed_hash(hash->a, bytes, n);
}
uint32_t dkrt_hash32_finish(uint8_t *state)
{
    return ((dk_hash32 *)state)->a | 1u;
}

static uint32_t find(const uint8_t *path)
{
    for (uint32_t i = 0; i < count; ++i)
        if (!strcmp((const char *)files[i].path, (const char *)path))
            return i;
    return count;
}

int32_t dkrt_store_lease(const uint8_t *path, DkrtStoreFile *out)
{
    assert(!leased);
    ++leases;
    uint32_t i = find(path);
    if (i == count)
        return DKRT_E_NOT_FOUND;
    out->first = i;
    out->size = files[i].size;
    memcpy(out->sha, files[i].hash, 4);
    leased = 1;
    return 1;
}
void dkrt_store_unlease(int32_t lease)
{
    assert(leased && lease == 1);
    leased = 0;
}
int32_t dkrt_store_read(const DkrtStoreFile *f, uint32_t sector, uint32_t n, uint8_t *dst)
{
    assert(leased && !sector && n == 1 && !((uintptr_t)dst & 15u));
    if (fail_read)
        return DK_E_READ;
    memcpy(dst, files[f->first].page, SECTOR);
    ++reads;
    return 0;
}
int32_t dkrt_file_create(uint32_t root, const uint8_t *path, uint32_t n, const uint8_t *hash,
                         uint32_t flags)
{
    assert(root == DK_FILES_STORE &&
           (n == SECTOR || (n == 1 && strstr((const char *)path, ".hold"))) && !writing &&
           !leased && hash);
    if (fail_create)
        return DK_E_FULL;
    if (find(path) != count && !(flags & DK_FILE_REPLACE))
        return DK_FILE_E_EXISTS;
    writing = 1;
    assert(strlen((const char *)path) < sizeof staged.path);
    strcpy((char *)staged.path, (const char *)path);
    memcpy(staged.hash, hash, 4);
    staged.size = n;
    return 1;
}
int32_t dkrt_file_write(int32_t h, uint32_t offset, const uint8_t *src, uint32_t n)
{
    assert(h == 1 && writing && !leased && !offset && !((uintptr_t)src & 15u) && n == staged.size);
    if (fail_write)
        return DK_FILE_E_BUSY;
    ++writes;
    memcpy(staged.page, src, n);
    return 0;
}
int32_t dkrt_file_abort(int32_t h)
{
    assert(h == 1 && writing);
    writing = 0;
    return 0;
}
int32_t dkrt_file_close(int32_t h, uint8_t *hash)
{
    assert(h == 1 && writing && !leased);
    writing = 0;
    if (fail_close)
        return fail_close < 0 ? fail_close : DK_FILE_E_WRITE;
    dk_hash32_bytes(digest(staged.page, staged.size), hash);
    assert(!memcmp(staged.hash, hash, 4));
    uint32_t i = find(staged.path);
    assert(i < MAP_CAPACITY);
    if (i == count)
        ++count;
    files[i] = staged;
    return 0;
}
