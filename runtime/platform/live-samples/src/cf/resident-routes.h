#ifndef SKETCHBOOK_RESIDENT_ROUTES_H
#define SKETCHBOOK_RESIDENT_ROUTES_H

#include "live.h"
struct sb_project_view;

/* The UI snapshots defaults before scanning and recalls each kit on
 * its first coherent selection after all recordings are verified. */
void sb_routes_snapshot(uint32_t epoch, uint32_t kit0);
void sb_routes_recall(uint32_t epoch, uint32_t kit);

/* Publish all patterns together, starting from the one in expected->cursor.
 * Both base addresses refer to A01. The map holds one-based resident IDs
 * or zero for an untouched track. */
int sb_routes_publish(uint32_t epoch, uint32_t kit0, uintptr_t pattern0,
                      const uint16_t sources[SB_PROJECT_PATTERNS][16],
                      const struct sb_project_view *expected);
/* UI edits require the current kit and pattern to agree, unlike playback
 * which can finish the outgoing step during native lookahead. */
int sb_routes_editable(uint32_t kit);
int sb_routes_adopt(uint32_t epoch, const struct sb_project_view *view);
int sb_routes_paste(uint32_t epoch, uint32_t pattern, const uint16_t rows[16]);
/* Writing may finish after the selected track leaves the foreground. */
uint32_t sb_routes_bound(uint32_t kit, uint32_t track);
void sb_routes_promote(uint32_t pattern, uint32_t track, uint32_t pin, uint32_t row);
/* Zero-based restore descriptor after F16. A closed or unpublished map
 * cannot authorize retirement. Call under the normal edit fence. */
int sb_routes_resident_busy(uint32_t index);
void sb_routes_clear(void);
/* Reopen publication only after all old project jobs and readers drain. */
void sb_routes_reset(void);
extern volatile uint32_t sb_route_probe[8];

#endif
