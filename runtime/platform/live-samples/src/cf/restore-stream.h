#ifndef SB_RESTORE_STREAM_H
#define SB_RESTORE_STREAM_H
#include "freeze-save.h"

/* One reader owns the page and reservation from prepare until completion.
 * The I/O worker stages data. Only the UI can publish a confirmed pin. */
#if SB_PROJECT_RESIDENCY
void sb_restore_resume(void);
int32_t sb_restore_resident(const struct sb_save_file *file, uint32_t pin);
#else
int32_t sb_restore_prepare(const struct sb_save_file *file);
#endif
int32_t sb_restore_step(int32_t job, uint32_t *frames);
int32_t sb_restore_complete(int32_t result, struct sb_frozen *take);
void sb_restore_reply(uint32_t serial, uint32_t identity);
void sb_restore_stop(void);
int sb_restore_running(void);
#endif
