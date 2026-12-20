/* Module policy only. The provider retains backing; this remembers which
 * completed FREEZE the user selected. No reader lifetime is inferred here. */
#ifndef SKETCHBOOK_WORKFLOW_H
#define SKETCHBOOK_WORKFLOW_H
#include <dk/platform/live_samples.h>

typedef struct sketchbook_workflow {
  uint32_t epoch, frozen, pending_freeze;
} sketchbook_workflow;

static inline void sketchbook_observe(sketchbook_workflow *w,
                                      const dk_live_status_info *s) {
  if (w->epoch != s->epoch) {
    w->epoch = s->epoch;
    w->frozen = w->pending_freeze = 0;
  }
  if (w->pending_freeze && s->operation == w->pending_freeze &&
      s->phase == DK_LIVE_IDLE) {
    if (s->result == DK_LIVE_DONE && (s->completed_ref & DK_LIVE_FROZEN))
      w->frozen = s->completed_ref;
    w->pending_freeze = 0;
  } else if (w->pending_freeze && s->operation > w->pending_freeze) {
    /* A newer admission superseded the observed result; never select an
     * unrelated completion as the requested FREEZE. */
    w->pending_freeze = 0;
  }
}
#endif
