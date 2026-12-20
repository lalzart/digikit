#include "workflow.h"
#include <assert.h>

int main(void) {
  sketchbook_workflow w = {0};
  dk_live_status_info s = {.epoch = 3};
  sketchbook_observe(&w, &s);
  w.pending_freeze = 11;
  s.operation = 11;
  s.phase = DK_LIVE_FINISHING;
  sketchbook_observe(&w, &s);
  assert(w.pending_freeze == 11 && !w.frozen);
  s.phase = DK_LIVE_IDLE;
  s.result = DK_LIVE_DONE;
  s.completed_ref = DK_LIVE_FROZEN | 7;
  sketchbook_observe(&w, &s);
  assert(!w.pending_freeze && w.frozen == (DK_LIVE_FROZEN | 7));
  w.pending_freeze = 12;
  s.operation = 12;
  s.result = DK_LIVE_E_LOAD;
  s.completed_ref = 0;
  sketchbook_observe(&w, &s);
  assert(!w.pending_freeze && w.frozen == (DK_LIVE_FROZEN | 7));
  w.pending_freeze = 13;
  s.operation = 14;
  s.result = DK_LIVE_DONE;
  s.completed_ref = DK_LIVE_FROZEN | 9;
  sketchbook_observe(&w, &s);
  assert(!w.pending_freeze && w.frozen == (DK_LIVE_FROZEN | 7));
  w.pending_freeze = 15;
  s.epoch = 4;
  s.operation = 15;
  s.completed_ref = DK_LIVE_FROZEN | 10;
  sketchbook_observe(&w, &s);
  assert(w.epoch == 4 && !w.frozen && !w.pending_freeze);
  return 0;
}
