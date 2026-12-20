#include "frozen-reader.h"
#include "runtime-bridge.h"
#include "dk_fw_storage.h"
#include <dk/core/status.h>
#include <dk/platform/files.h>

static int32_t release(struct sb_reader *r, int32_t result)
{
    if (r->opened && dk_fw_storage_path_close(r->handle) && !result)
        result = DK_E_READ;
    r->opened = r->remaining = 0;
    return result;
}

void sb_reader_abort(struct sb_reader *r)
{
    if (r)
        release(r, 0);
}

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

/* Accept only the two native sample formats emitted by export.c. */
static int matches(const uint8_t *h, uint32_t bytes, uint32_t mono)
{
    if (be32(h) != (mono ? 0u : 0x00010000u) || be32(h + 4) != bytes || be32(h + 8) != 48000u)
        return 0;
    for (uint32_t i = 12; i < 64; ++i)
        if (h[i] != (i == 20 ? 127u : 0u))
            return 0;
    return 1;
}

int32_t sb_reader_open(struct sb_reader *r, const struct sb_save_file *file)
{
    if (!r || !file)
        return DK_LIVE_E_ARGUMENT;
    if (r->opened)
        return DK_FILE_E_BUSY;

    /* The SDK writer accepts a relative path. Native path.open expects '/'. */
    char path[65];
    path[0] = '/';
    if (!sb_save_path(file, path + 1))
        return DK_FILE_E_PATH;
    if (!(file->hash & 1u))
        return DK_FILE_E_HASH;
    r->remaining = 0;
    r->expected = file->hash;
    for (uint32_t i = 0; i < 4; ++i)
        ((volatile uint32_t *)r->handle)[i] = 0;
    if (dk_fw_storage_path_open((const uint8_t *)path, (const uint8_t *)"r", r->handle))
        return DK_FILE_E_NOFILE;
    r->opened = 1;
    uint32_t key[4];
    if (dk_fw_storage_directory_metadata(r->handle[0], key) || key[0] != r->handle[0])
        return release(r, DK_E_READ);
    /* Existing maps store frame counts and hashes. Infer channel count only
     * from an exact size and then require the header to agree. */
    r->mono = key[2] == sb_take_bytes(file->frames, 0);
    r->remaining = sb_take_bytes(file->frames, !r->mono) - 80u;
    if (key[2] != r->remaining + 80u)
        return release(r, DK_FILE_E_LENGTH);
    if (key[1] != r->expected)
        return release(r, DK_FILE_E_HASH);

    uint8_t header[64];
    if (dk_fw_storage_path_read(header, sizeof header, r->handle) != 64)
        return release(r, DK_E_READ);
    if (!matches(header, r->remaining, r->mono))
        return release(r, DK_LIVE_E_FORMAT);
    dkrt_hash32_init((uint8_t *)&r->hash);
    dkrt_hash32_update((uint8_t *)&r->hash, header, sizeof header);
    return 0;
}

int32_t sb_reader_read(struct sb_reader *r, uint8_t *dst, uint32_t n)
{
    if (!r || !r->opened)
        return DK_FILE_E_STATE;
    if (!dst || ((uintptr_t)dst & 3u))
        return release(r, DK_LIVE_E_ARGUMENT);
    if (!n || (n & (r->mono ? 1u : 3u)) || n > 4096u || n > r->remaining)
        return release(r, DK_FILE_E_LENGTH);
    if (dk_fw_storage_path_read(dst, n, r->handle) != (int32_t)n)
        return release(r, DK_E_READ);
    dkrt_hash32_update((uint8_t *)&r->hash, dst, n);
    r->remaining -= n;
    return 0;
}

int32_t sb_reader_finish(struct sb_reader *r)
{
    if (!r || !r->opened)
        return DK_FILE_E_STATE;
    if (r->remaining)
        return release(r, DK_FILE_E_LENGTH);
    uint8_t trailer[16];
    if (dk_fw_storage_path_read(trailer, sizeof trailer, r->handle) != 16)
        return release(r, DK_E_READ);
    for (uint32_t i = 0; i < sizeof trailer; ++i)
        if (trailer[i])
            return release(r, DK_LIVE_E_FORMAT);
    dkrt_hash32_update((uint8_t *)&r->hash, trailer, sizeof trailer);
    uint32_t hash = dkrt_hash32_finish((uint8_t *)&r->hash);
    return release(r, hash == r->expected ? 0 : DK_FILE_E_HASH);
}
