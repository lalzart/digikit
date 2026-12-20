#ifndef LIVE_FROZEN_READER_H
#define LIVE_FROZEN_READER_H
#include "freeze-save.h"
#include <dk/platform/hash32.h>

/* Zero-initialize once and access from the I/O worker only. A reader owns
 * one open +Drive file. No ordinary sample slot or loader reference exists. */
struct sb_reader {
    uint32_t handle[4];
    dk_hash32 hash;
    uint32_t opened, remaining, expected, mono;
};

/* Success is zero. A failed read closes the handle. A second open returns
 * BUSY and leaves the current stream intact. Abort is idempotent. */
int32_t sb_reader_open(struct sb_reader *r, const struct sb_save_file *file);
void sb_reader_abort(struct sb_reader *r);

/* Read up to 4096 bytes of complete mono or interleaved stereo frames as big-endian PCM into a
 * word-aligned buffer. Keep the private destination unpublished until finish
 * verifies the hash of the header, PCM and actual on-disk trailer. */
int32_t sb_reader_read(struct sb_reader *r, uint8_t *dst, uint32_t n);
int32_t sb_reader_finish(struct sb_reader *r);
#endif
