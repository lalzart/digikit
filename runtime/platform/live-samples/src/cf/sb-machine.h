#ifndef SKETCHBOOK_MACHINE_H
#define SKETCHBOOK_MACHINE_H

#include "native-layout.h"

/* DT2 1.17 cf.machine.data.pertype.table. SLICE requires a separate marker
 * table and MIDI has no SAMP parameter. Fail closed for other types. */
#ifndef SB_ENABLE_GRID
#define SB_ENABLE_GRID 1
#endif
#ifndef SB_ENABLE_REPITCH
#define SB_ENABLE_REPITCH 1
#endif
#ifndef SB_ENABLE_WERP
#define SB_ENABLE_WERP 1
#endif
#ifndef SB_ENABLE_STRETCH
#define SB_ENABLE_STRETCH 1
#endif

static inline uint32_t sb_sample_code(uint32_t type)
{
    if (type == 0u) return 0xcdu;
    if (SB_ENABLE_GRID && type == 4u) return 0xf1u;
    if (SB_ENABLE_REPITCH && type == 3u) return 0xe8u;
    if (SB_ENABLE_WERP && type == 1u) return 0xd6u;
    if (SB_ENABLE_STRETCH && type == 2u) return 0xdfu;
    return 0u;
}

#endif
