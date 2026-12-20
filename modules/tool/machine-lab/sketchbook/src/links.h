/* A view of the current kit's default assignments. A track follows a row,
 * even when two rows currently point to the same audio. */
#ifndef SKETCHBOOK_LINKS_H
#define SKETCHBOOK_LINKS_H
#include <dk/core/text.h>
#include "panel.h"

struct sketch_links {
    uint32_t epoch;
    uint8_t row[16];
};

/* An unavailable map must never turn into sixteen unassigned tracks. Older
 * providers reject this size and keep their ordinary take labels. */
static int sketch_links_read(struct sketch_links *links, dk_live_samples *live, uint32_t epoch)
{
    dk_live_kit_context kit;
    if (!epoch || dk_live_v1_context(live, &kit, sizeof kit) != 0 ||
        kit.track.pattern.context.epoch != epoch) {
        int changed = links->epoch != 0;
        links->epoch = 0;
        return changed;
    }
    int changed = links->epoch != epoch;
    for (uint32_t t = 0; t < 16; ++t) {
        if (kit.bindings[t] > SKETCHBOOK_ROWS) {
            int was_known = links->epoch != 0;
            links->epoch = 0;
            return was_known;
        }
        if (links->row[t] != kit.bindings[t]) {
            links->row[t] = (uint8_t)kit.bindings[t];
            changed = 1;
        }
    }
    links->epoch = epoch;
    return changed;
}

/* Fit the longest row, including two double-digit tracks, on the OLED. */
static void sketch_links_append(const struct sketch_links *links, uint32_t row, uint32_t has_audio,
                                char *out, uint32_t cap)
{
    uint32_t first = 0, second = 0, count = 0;
    for (uint32_t t = 0; t < 16; ++t) {
        if (links->row[t] != row + 1)
            continue;
        if (!count)
            first = t + 1;
        else if (count == 1)
            second = t + 1;
        ++count;
    }
    uint32_t n = dk_text_len(out);
    if (!count) {
        if (has_audio)
            dk_text_append(out, cap, n, " NO TRACK");
        return;
    }
    char number[12];
    n = dk_text_append(out, cap, n, " T");
    dk_text_utoa(number, first);
    n = dk_text_append(out, cap, n, number);
    if (count > 1) {
        n = dk_text_append(out, cap, n, count == 2 ? " T" : " +");
        dk_text_utoa(number, count == 2 ? second : count - 1);
        dk_text_append(out, cap, n, number);
    }
}
#endif
