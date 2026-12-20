#ifndef LIVE_SELECTOR_BANK_H
#define LIVE_SELECTOR_BANK_H
#include "live.h"

/* Standalone model of the BUF page left of bank A. IDs match the track
 * context. Only the native slot ever belongs in the stock sample field. */
enum { LV_SRC_BUFFERS = 4, LV_SRC_FROZEN = 16, LV_SRC_LABEL = 18 };
enum { LV_SRC_PUBLIC = LV_SRC_BUFFERS + LV_SRC_FROZEN };
#if SB_PROJECT_RESIDENCY
enum { LV_SRC_ROWS = LV_SRC_PUBLIC + SB_RESIDENT_TAKES };
#else
enum { LV_SRC_ROWS = LV_SRC_PUBLIC };
#endif
_Static_assert(LV_SRC_ROWS <= UINT8_MAX, "SRC row and binding must fit the picker");
struct lv_src_choice {
    uint16_t slot;   /* Native 0..1023. A00 OFF has all fields zero. */
    uint8_t binding; /* 1..4 live, 5..20 frozen, then project rows. Native slot stays zero. */
    uint32_t token;  /* Immutable take token for frozen and saved bindings. */
};

struct lv_src_context {
    uint32_t epoch, kit, track, revision;
    struct lv_src_choice current;   /* Committed default, excluding provisional native edits. */
    uint8_t eligible;               /* Project open, editing a default without held steps. */
    uint8_t machine;                /* Native machine type of the destination. */
    uint32_t frozen[LV_SRC_FROZEN]; /* Take tokens by F index, zero when unavailable. */
#if SB_PROJECT_RESIDENCY
    /* Only opening the BUF page enumerates the directory. OFF redraws
     * and confirmation can query one identity without a table on the stack. */
    uint32_t (*resident_token)(uint32_t index);
#endif
};

struct lv_src_picker {
    struct lv_src_context opened;
    uint16_t native_cursor;
    uint8_t row, count, in_buffers; /* Zero-based visible row, independent of the binding ID. */
    uint8_t bindings[LV_SRC_ROWS];
#if SB_PROJECT_RESIDENCY
    uint16_t resident[SB_RESIDENT_TAKES];
#endif
};

/* A native cursor update changes only the highlight. On BUF even a zero
 * callback from the hidden native view must leave the highlight intact. */
int lv_src_open(struct lv_src_picker *p, const struct lv_src_context *context);
int lv_src_cursor(struct lv_src_picker *p, uint32_t slot);

/* Return 1 if the side page consumes the input. Otherwise forward it to
 * native bank/row navigation, then call lv_src_cursor with the new slot. */
int lv_src_bank(struct lv_src_picker *p, int32_t direction);
int lv_src_rows(struct lv_src_picker *p, int32_t delta);
uint32_t lv_src_count(const struct lv_src_picker *p);
/* Write a one- or two-digit F number followed by a fixed label. The
 * longest suffix is " FROZEN *", including the active marker. */
void lv_src_frozen_name(char *out, uint32_t number, const char *suffix);
/* Four glyphs inside the stock SAMP tile. Zero leaves the tile native. */
int lv_src_tile_name(uint32_t id, char out[5]);
#if SB_PROJECT_RESIDENCY
void lv_src_saved_name(char *out, uint32_t number, const char *suffix);
#endif
int lv_src_label(const struct lv_src_picker *p, uint32_t row, uint32_t ready_mask,
                 char out[LV_SRC_LABEL]);

/* Call with a fresh context from the same view on confirmed release.
 * The caller validates and installs the choice as one transaction or keeps
 * the old source. A frozen choice carries the original token across the call. */
int lv_src_confirm(struct lv_src_picker *p, const struct lv_src_context *now,
                   struct lv_src_choice *replacement);
void lv_src_cancel(struct lv_src_picker *p);

/* A fresh active-kit context also checks the immutable row identity.
 * Zero delegates to the native frame, including a known explicit OFF lock. */
uint32_t lv_src_play_binding(const struct lv_src_context *c, uint32_t frame_slot,
                             int sample_locked);
#endif
