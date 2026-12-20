#ifndef SKETCH_ARENA_H
#define SKETCH_ARENA_H
#include "live.h"
/* Diagnostic indices retain the simulator's wire layout. */
#define EX_Q live_state.probe
int ex_busy(void);
int32_t ex_grab(struct lv_take *, uint32_t);
int32_t sb_load(const uint32_t *, uint32_t);
void retire_tick(void);
#if SB_PROJECT_RESIDENCY
/* Only actual contention may yield. Descriptor, chain and epoch errors
 * retain their permanent status even when no bytes have been assigned. */
enum { EX_RESTORE_BUSY = 1 };
int32_t ex_grab_restore(struct lv_take *take, uint32_t size);
/* Byte counts at the last completed allocation scan. On success these
 * exclude the new reservation. On a no-fit refusal they describe the
 * unchanged pool. Read after ex_grab returns. A zero request invalidates
 * the sample. Later releases, native edits or a project switch can make it
 * stale. A busy or identity refusal does not start a new scan. */
enum { EX_FREE_BYTES = 19, EX_LARGEST_GAP = 20, EX_REQUEST_BYTES = 21 };
/* Under the edit fence, after the last saved link and route are gone. */
void ex_unlink_resident(uint32_t index, uint32_t epoch, uint32_t token);
void ex_relink_resident(uint32_t index);
/* After invalidation and writer shutdown, poll until all old extents
 * have fresh DSP retirement proofs. Only then may lv_release_session run. */
int ex_project_drain(void);
#endif
#endif
