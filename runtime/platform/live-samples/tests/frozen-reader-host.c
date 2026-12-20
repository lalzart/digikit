/* Read a synthetic native +Drive sample through the file adapter. The hash
 * fake checks that all physical bytes arrive in order, including padding. */
#include "../src/cf/frozen-reader.h"
#include "dk_fw_storage.h"
#include "dkrt.h"
#include <dk/core/status.h>
#include <dk/platform/files.h>
#include <assert.h>
#include <string.h>

enum { FRAMES = 1535, AUDIO = FRAMES * 4, BYTES = AUDIO + 80 };
static struct sb_save_file file = {42, FRAMES, 0, 18, 0, "ECHO"};
static uint8_t raw[BYTES], pcm[AUDIO] __attribute__((aligned(16)));
static uint32_t stored_hash, physical = BYTES, opened, opens, closes, truncate_at = BYTES;
static int missing, broken_meta, bad_close;
static struct sb_reader reader;

int32_t dk_fw_storage_path_open(const uint8_t *path, const uint8_t *mode, uint32_t *handle)
{
    assert(!opened && !strcmp((const char *)mode, "r"));
    assert(!strcmp((const char *)path, "/Sketchbook/ECHO-B03-BUF1-0000002A"));
    if (missing)
        return -1;
    handle[0] = 13;
    handle[1] = 0;
    ++opens;
    opened = 1;
    return 0;
}
int32_t dk_fw_storage_directory_metadata(uint32_t id, uint32_t *key)
{
    assert(opened && id == 13);
    if (broken_meta)
        return -1;
    key[0] = id;
    key[1] = stored_hash;
    key[2] = physical;
    key[3] = 0;
    return 0;
}
int32_t dk_fw_storage_path_read(uint8_t *dst, uint32_t n, uint32_t *handle)
{
    assert(opened && handle[0] == 13 && handle[1] <= truncate_at);
    if (n > truncate_at - handle[1])
        n = truncate_at - handle[1];
    memcpy(dst, raw + handle[1], n);
    handle[1] += n;
    return (int32_t)n;
}
int32_t dk_fw_storage_path_close(uint32_t *handle)
{
    assert(opened && handle[0] == 13);
    ++closes;
    opened = 0;
    return bad_close ? -1 : 0;
}

static uint32_t feed(uint32_t h, const uint8_t *p, uint32_t n)
{
    for (uint32_t i = 0; i < n; ++i)
        h = (h ^ p[i]) * 16777619u;
    return h;
}
void dkrt_hash32_init(uint8_t *state)
{
    ((dk_hash32 *)state)->a = 2166136261u;
}
void dkrt_hash32_update(uint8_t *state, const uint8_t *p, uint32_t n)
{
    dk_hash32 *hash = (dk_hash32 *)state;
    hash->a = feed(hash->a, p, n);
}
uint32_t dkrt_hash32_finish(uint8_t *state)
{
    return ((dk_hash32 *)state)->a | 1u;
}

static int32_t stream(void)
{
    assert(!sb_reader_open(&reader, &file));
    assert(sb_reader_open(&reader, &file) == DK_FILE_E_BUSY);
    assert(!sb_reader_read(&reader, pcm, 4));
    assert(!sb_reader_read(&reader, pcm + 4, 4096));
    assert(!sb_reader_read(&reader, pcm + 4100, AUDIO - 4100));
    return sb_reader_finish(&reader);
}

static void reject_bad_source(void)
{
    struct sb_save_file invalid = file;
    invalid.prefix[0] = '/';
    assert(sb_reader_open(&reader, &invalid) == DK_FILE_E_PATH);
    invalid = file;
    invalid.hash = 0;
    assert(sb_reader_open(&reader, &invalid) == DK_FILE_E_HASH);
    missing = 1;
    assert(sb_reader_open(&reader, &file) == DK_FILE_E_NOFILE);
    missing = 0;
    broken_meta = 1;
    assert(sb_reader_open(&reader, &file) == DK_E_READ);
    broken_meta = 0;
    ++physical;
    assert(sb_reader_open(&reader, &file) == DK_FILE_E_LENGTH);
    --physical;
    stored_hash ^= 2;
    assert(sb_reader_open(&reader, &file) == DK_FILE_E_HASH);
    stored_hash = file.hash;
    truncate_at = 63;
    assert(sb_reader_open(&reader, &file) == DK_E_READ);
    truncate_at = BYTES;
    uint32_t offsets[] = {1, 7, 11, 20};
    for (unsigned i = 0; i < sizeof offsets / sizeof offsets[0]; ++i) {
        raw[offsets[i]] ^= 1;
        assert(sb_reader_open(&reader, &file) == DK_LIVE_E_FORMAT);
        raw[offsets[i]] ^= 1;
    }
    assert(!opened && opens == closes);
}

static void reject_bad_stream(void)
{
    assert(!sb_reader_open(&reader, &file));
    assert(sb_reader_read(&reader, pcm, 3) == DK_FILE_E_LENGTH);
    assert(!sb_reader_open(&reader, &file));
    assert(sb_reader_read(&reader, pcm, 4100) == DK_FILE_E_LENGTH);
    assert(!sb_reader_open(&reader, &file));
    assert(!sb_reader_read(&reader, pcm, 4096));
    assert(sb_reader_read(&reader, pcm, 4096) == DK_FILE_E_LENGTH);
    assert(!sb_reader_open(&reader, &file));
    assert(sb_reader_finish(&reader) == DK_FILE_E_LENGTH);
    assert(!sb_reader_open(&reader, &file));
    truncate_at = 64 + 99;
    assert(sb_reader_read(&reader, pcm, 100) == DK_E_READ);
    assert(sb_reader_read(&reader, pcm, 100) == DK_FILE_E_STATE);
    truncate_at = BYTES - 1;
    assert(stream() == DK_E_READ);
    truncate_at = BYTES;
    raw[BYTES - 1] = 1;
    assert(stream() == DK_LIVE_E_FORMAT);
    raw[BYTES - 1] = 0;
    raw[64 + AUDIO - 1] ^= 2;
    assert(stream() == DK_FILE_E_HASH);
    raw[64 + AUDIO - 1] ^= 2;
    bad_close = 1;
    assert(stream() == DK_E_READ);
    bad_close = 0;
    assert(!opened && opens == closes);
}

int main(void)
{
    raw[1] = 1;
    raw[6] = AUDIO >> 8;
    raw[7] = AUDIO & 255;
    raw[10] = 0xbb;
    raw[11] = 0x80;
    raw[20] = 127;
    for (uint32_t i = 0; i < AUDIO; ++i)
        raw[64 + i] = (uint8_t)(i * 81u + i / 17u);
    stored_hash = file.hash = feed(2166136261u, raw, BYTES) | 1u;
    reject_bad_source();
    reject_bad_stream();
    assert(!sb_reader_open(&reader, &file));
    assert(!sb_reader_read(&reader, pcm, 4));
    sb_reader_abort(&reader);
    sb_reader_abort(&reader);
    assert(sb_reader_finish(&reader) == DK_FILE_E_STATE);
    assert(!stream() && !memcmp(raw + 64, pcm, AUDIO));
    /* Odd frame count, strict size/header agreement and no padding sample. */
    physical = FRAMES * 2 + 80;
    assert(sb_reader_open(&reader, &file) == DK_LIVE_E_FORMAT);
    raw[1] = 0;
    raw[6] = (FRAMES * 2) >> 8;
    raw[7] = (FRAMES * 2) & 255;
    memset(raw + 64 + FRAMES * 2, 0, 16);
    stored_hash = file.hash = feed(2166136261u, raw, physical) | 1u;
    assert(!sb_reader_open(&reader, &file) && reader.mono);
    assert(!sb_reader_read(&reader, pcm, FRAMES * 2));
    assert(!sb_reader_finish(&reader) && !memcmp(raw + 64, pcm, FRAMES * 2));
    assert(!sb_reader_open(&reader, &file));
    assert(sb_reader_read(&reader, pcm, 1) == DK_FILE_E_LENGTH);
    physical = BYTES;
    assert(sb_reader_open(&reader, &file) == DK_LIVE_E_FORMAT);
    assert(!opened && opens == closes);
}
