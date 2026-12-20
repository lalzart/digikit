#ifndef SKETCHBOOK_PANEL_H
#define SKETCHBOOK_PANEL_H
#ifndef SKETCHBOOK_RESTORE_TRIAL
#define SKETCHBOOK_RESTORE_TRIAL 0
#endif
#include <dk/platform/live_samples.h>
#include <dk/platform/ui.h>
/* Bindings are one-based, with the live rows ahead of the frozen rows.
 * Leave space for an in-flight replacement even at full occupancy. */
enum {
  SKETCHBOOK_LIVE = 4,
  SKETCHBOOK_FROZEN = 16,
  SKETCHBOOK_ROWS = SKETCHBOOK_LIVE + SKETCHBOOK_FROZEN
};
_Static_assert(SKETCHBOOK_ROWS <= 32, "RAM row mask");
static inline int sketchbook_capacity(const dk_live_capabilities_info *caps) {
  return caps->live_capacity == SKETCHBOOK_LIVE &&
         caps->snapshot_capacity == SKETCHBOOK_FROZEN &&
         caps->admission_capacity > SKETCHBOOK_ROWS;
}
/* The OS 1.17 recorder source menu starts with MAIN. */
enum { SKETCHBOOK_SOURCE_MAIN = 0 };
int32_t sketch_panel_init(dk_module_ctx *ctx, dk_ui *ui, dk_live_samples *live,
                          const uint32_t *buffers, uint32_t capabilities);
void sketch_panel_tick(const dk_live_status_info *status);
void sketch_panel_show(void);
#endif
