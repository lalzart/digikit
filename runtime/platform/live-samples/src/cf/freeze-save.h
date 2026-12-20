/* Freeze save policy. No I/O or audio ownership here. The project owner
 * serializes calls and keeps each pin alive until the writer drains. */
#ifndef SKETCHBOOK_FREEZE_SAVE_H
#define SKETCHBOOK_FREEZE_SAVE_H
#include "live.h"

enum sb_save_action { SB_ASSIGN, SB_PIN_ONLY, SB_FREEZE_TO_TRACK, SB_QUICK_FREEZE };
enum sb_save_state { SB_SKIP, SB_QUEUED, SB_WRITING, SB_VERIFIED, SB_RETRY };

/* All indexes are zero based. Project and kit must be stable nonzero keys
 * supplied by the owner. The pattern and track identify the link. */
struct sb_destination {
    uint32_t project, kit, pattern, track;
};
struct sb_frozen {
    uint32_t epoch, token, pin, origin, frames, mono;
};
struct sb_placement {
    struct sb_destination to;
    uint32_t revision;
    struct sb_frozen take;
};

/* Logical persistent data. Serialize explicitly, never dump a C struct.
 * A name describes the first freeze. The file ID survives a new session. */
struct sb_save_file {
    uint32_t id, frames, hash, pattern, origin;
    char prefix[13];
};
struct sb_saved_link {
    struct sb_destination to;
    struct sb_save_file file;
};

struct sb_save_entry {
    struct sb_frozen take;
    struct sb_save_file file;
    enum sb_save_state state;
    int32_t error;
};
struct sb_save_queue {
    uint32_t epoch, project, last_id, active, count;
    uint8_t pending[LV_SNAPSHOTS];
    struct sb_save_entry entries[LV_SNAPSHOTS];
};
struct sb_save_job {
    struct sb_frozen take;
    uint32_t id;
    char path[64];
};

/* Start once per project epoch after any prior writer has quiesced. */
void sb_save_init(struct sb_save_queue *q, uint32_t epoch);

/* Only a successful freeze placement yields a receipt. Keep that receipt
 * with each destination until publishing its link, even when sharing a file.
 * Returns SB_SKIP for unrelated gestures or a nonzero assignment result,
 * otherwise the file state or a negative error. */
int32_t sb_save_place(struct sb_save_queue *q, enum sb_save_action action, int32_t result,
                      const struct sb_placement *placed, const char *project,
                      struct sb_placement *receipt);
/* Forget queued writes that have no remaining destination. Never cancel an
 * in-flight writer or discard a verified file. Bits refer to pin indices. */
void sb_save_prune(struct sb_save_queue *q, uint32_t keep);
int32_t sb_save_retry(struct sb_save_queue *q, const struct sb_frozen *take);

/* One active job. Supply a fresh, monotonically increasing persistent ID.
 * Use exclusive create and never replace. An existing path requeues the
 * job for another ID. Finish only after DSP CLOSE and I/O completion, even
 * on cancellation. Both hashes include the 16 zeros added by the adapter. */
int32_t sb_save_next(struct sb_save_queue *q, uint32_t id, struct sb_save_job *job);
int32_t sb_save_finish(struct sb_save_queue *q, const struct sb_save_job *job, int32_t result,
                       uint32_t physical_bytes, uint32_t stream_hash, uint32_t close_hash);

/* Check and commit under the same project edit lock. Retry a failed link
 * commit using the same receipt, without rewriting the verified file. */
int sb_save_link(const struct sb_save_queue *q, const struct sb_placement *receipt,
                 const struct sb_placement *current, struct sb_saved_link *out);

/* Rebuild a safe path from stored fields, then verify the reopened file's
 * physical length and recomputed content hash before restoring this link. */
int sb_save_path(const struct sb_save_file *file, char out[64]);
int sb_save_restore(const struct sb_saved_link *link, const struct sb_destination *to,
                    uint32_t physical_bytes, uint32_t hash);
#endif
